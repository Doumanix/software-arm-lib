/*
 *  digital_pin.cpp - Functions for digital I/O, RP2350 implementation.
 *
 *  The PinMode values of the LPC11xx (see digital_pin.h) are mapped to the RP2350 GPIO:
 *    INPUT, OUTPUT          SIO input / output
 *    PULL_UP, PULL_DOWN     pull-up / pull-down resistor
 *    REPEATER_MODE          pull-up and pull-down = bus keeper (RP2350 datasheet 9.6.1)
 *    HYSTERESIS             ignored: the Schmitt trigger (pad register bit SCHMITT, RP2350 datasheet 9.6
 *                           and 9.11.3) is enabled after reset and never disabled here
 *    INPUT_ANALOG           digital input buffer disabled, no pulls (ADC input)
 *    PinModeFunc(PF_RXD...) UART, SPI, I2C function of the pin
 *    INPUT_CAPTURE,         SIO input / output. Capture and match of the LPC11xx timers are
 *    OUTPUT_MATCH           emulated by the Timer class. PIN_EIB_TX gets the function PIO0:
 *                           a state machine of the timer emulation switches it.
 *    OPEN_DRAIN             emulated, the GPIO has no open-drain mode: the output latch stays 0 and
 *                           the logical value switches the output enable (1 = released, 0 = low).
 *                           The logical value and the direction of such a GPIO are kept here, so
 *                           digitalWrite(), portWriteMask(), pinDirection() and portDirection() work
 *                           as on the LPC11xx (an input stays an input, the value survives a change
 *                           of the direction). A pinMode() without OPEN_DRAIN ends the emulation and
 *                           writes the logical value back to the output latch.
 *
 *  Pins that do not exist on the chip (e.g. GPIO_NC) are ignored.
 *
 *  pinEdgePause() waits at least 1 us between two edges of a line driven by software (SHT1x),
 *  where the LPC11xx needs one NOP.
 *
 *  GPIO interrupts: all GPIOs share IO_IRQ_BANK0. pinInterruptMode() configures the events
 *  of a pin, pinEnableInterrupt()/pinDisableInterrupt() switch them. The interrupt handler
 *  is registered with the Pico SDK (gpio_add_raw_irq_handler) by the module using it and
 *  the interrupt is enabled with enableInterrupt(IO_IRQ_BANK0).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/digital_pin.h"
#include "sblib/platform.h"
#include "sblib/io_pin_names.h"
#include "sblib/utils.h"
#include "timer_emulation.h"

#include <hardware/structs/io_bank0.h>
#include <hardware/structs/pads_bank0.h>
#include <hardware/timer.h>

uint64_t openDrainGpios = 0;

namespace
{
    constexpr uint32_t PinModeTypeMask = 0xf000;
    constexpr uint32_t OpenDrainBit = OPEN_DRAIN;

    // busy_wait_us_32(n) waits until n ticks of the 1 MHz timer passed: more than n - 1 us
    constexpr uint32_t PinEdgePauseUs = 2;

    // GPIO interrupt events (GPIO_IRQ_xxx) per pin, set by pinInterruptMode()
    uint8_t interruptEvents[NUM_BANK0_GPIOS];

    // GPIO interrupt switched on per pin, for pinInterruptEnabled(). One byte per pin, so that a switch in an
    // interrupt changes no other pin. It is written before the register: an interrupt in between that saves and
    // restores the state of the pin then sees the new state and cannot undo a switch off.
    bool interruptEnabled[NUM_BANK0_GPIOS];

    // Open-drain GPIOs (openDrainGpios): logical value 1 and direction output, bit n = GPIOn
    uint64_t openDrainHigh = 0;
    uint64_t openDrainOutputs = 0;

    bool isValidGpio(const uint32_t gpio)
    {
        return gpio < NUM_BANK0_GPIOS;
    }

    uint64_t gpioBit(const uint32_t gpio)
    {
        return static_cast<uint64_t>(1) << gpio;
    }

    void assignBits(uint64_t& bits, const uint64_t mask, const bool value)
    {
        if (value)
        {
            bits |= mask;
        }
        else
        {
            bits &= ~mask;
        }
    }

    // Output enable of the open-drain GPIOs in gpioMask: on for an output with the logical value 0.
    // Called with interrupts disabled, as digitalWrite() may change the logical value in an interrupt.
    void updateOpenDrainOutputEnable(const uint64_t gpioMask)
    {
        uint64_t pullLow = openDrainOutputs & ~openDrainHigh;
        uint64_t mask = gpioMask;
        for (uint32_t gpio = 0; mask != 0; ++gpio, mask >>= 1, pullLow >>= 1)
        {
            if (mask & 1)
            {
                gpio_set_dir(gpio, (pullLow & 1) != 0);
            }
        }
    }

    // Start or end the open-drain emulation of a GPIO (pinMode()), the logical value is kept
    void setOpenDrain(const uint32_t gpio, const bool openDrain)
    {
        const uint64_t bit = gpioBit(gpio);
        const bool isOpenDrain = (openDrainGpios & bit) != 0;
        if (openDrain == isOpenDrain)
        {
            return;
        }

        const uint32_t interruptStatus = save_and_disable_interrupts();
        if (openDrain)
        {
            // The logical value comes from the output latch, which stays 0 from now on. A pin driving a 1
            // is released before the latch changes, so it never drives a 0 in between.
            const bool high = gpio_get_out_level(gpio);
            assignBits(openDrainHigh, bit, high);
            assignBits(openDrainOutputs, bit, false);
            if (high)
            {
                gpio_set_dir(gpio, false);
                gpio_put(gpio, false);
            }
            openDrainGpios |= bit;
        }
        else
        {
            openDrainGpios &= ~bit;
            gpio_put(gpio, (openDrainHigh & bit) != 0);
        }
        restore_interrupts(interruptStatus);
    }

    // Direction of a GPIO; for an open-drain GPIO the output enable also depends on the logical value
    void setDirection(const uint32_t gpio, const bool output)
    {
        const uint64_t bit = gpioBit(gpio);
        if ((openDrainGpios & bit) == 0)
        {
            gpio_set_dir(gpio, output);
            return;
        }

        const uint32_t interruptStatus = save_and_disable_interrupts();
        assignBits(openDrainOutputs, bit, output);
        updateOpenDrainOutputEnable(bit);
        restore_interrupts(interruptStatus);
    }

    gpio_function_t gpioFunction(const PinFunc func)
    {
        switch (func)
        {
            case PF_NONE:
            case PF_PIO:
            case PF_MAT: // emulated by the Timer class
            case PF_CAP: // emulated by the Timer class
                return GPIO_FUNC_SIO;

            case PF_RXD:
            case PF_TXD:
            case PF_RTS:
            case PF_CTS:
                return GPIO_FUNC_UART;

            case PF_SCK:
            case PF_MISO:
            case PF_MOSI:
            case PF_SSEL:
                return GPIO_FUNC_SPI;

            case PF_SDA:
            case PF_SCL:
                return GPIO_FUNC_I2C;

            default:
                fatalError(); // the function is not available on the RP2350
                return GPIO_FUNC_NULL;
        }
    }

    // Same evaluation as the LPC11xx GPIO registers IS (level), IBE (both edges) and IEV (high/rising)
    uint32_t gpioInterruptEvents(const uint16_t interruptMode)
    {
        const bool highOrRising = interruptMode & 0x0001;
        if (interruptMode & 0x0100)
        {
            uint32_t events = GPIO_IRQ_LEVEL_LOW;
            if (highOrRising)
            {
                events = GPIO_IRQ_LEVEL_HIGH;
            }
            return events;
        }
        if (interruptMode & 0x0010)
        {
            return GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE;
        }
        uint32_t events = GPIO_IRQ_EDGE_FALL;
        if (highOrRising)
        {
            events = GPIO_IRQ_EDGE_RISE;
        }
        return events;
    }

    constexpr uint32_t AllInterruptEvents =
            GPIO_IRQ_LEVEL_LOW | GPIO_IRQ_LEVEL_HIGH | GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE;

    /**
     * gpio_set_function() with the input inverted, same pad settings (hardware_gpio/gpio.c of the Pico SDK):
     * FUNCSEL and INOVER in one write of GPIOx_CTRL, so a running RX state machine never sees the input without the
     * inversion
     */
    void setFunctionInputInverted(const uint32_t gpio, const gpio_function_t function)
    {
        hw_write_masked(&pads_bank0_hw->io[gpio], PADS_BANK0_GPIO0_IE_BITS,
                        PADS_BANK0_GPIO0_IE_BITS | PADS_BANK0_GPIO0_OD_BITS);
        io_bank0_hw->io[gpio].ctrl = (static_cast<uint32_t>(function) << IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB) |
                                     (GPIO_OVERRIDE_INVERT << IO_BANK0_GPIO0_CTRL_INOVER_LSB);
        hw_clear_bits(&pads_bank0_hw->io[gpio], PADS_BANK0_GPIO0_ISO_BITS);
    }

} // namespace

void pinMode(const uint32_t pin, const uint32_t mode)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return;
    }

    setOpenDrain(gpio, (mode & OpenDrainBit) != 0);

    const uint32_t type = mode & PinModeTypeMask;

    if (type == INPUT_ANALOG)
    {
        // same as adc_gpio_init(), without the dependency on hardware_adc
        // On the RX pin of a bus with an inverting bus coupler this ends the inversion of its input (input off then)
        gpio_set_function(gpio, GPIO_FUNC_NULL);
        gpio_disable_pulls(gpio);
        gpio_set_input_enabled(gpio, false);
        return;
    }

    // Pull resistors: PULL_UP and PULL_DOWN together (REPEATER_MODE) is the bus keeper (RP2350 datasheet 9.6.1)
    gpio_set_pulls(gpio, (mode & PULL_UP) == PULL_UP, (mode & PULL_DOWN) == PULL_DOWN);

    // Function. gpio_set_function() also enables the input buffer and removes the pad isolation.
    // The output latch of the pin is not changed, as with the LPC11xx.
    // The TX pin of a bus: the TX state machine of the timer emulation in the PIO block of the bus drives it
    gpio_function_t function = gpioFunction(getPinFunction(mode));
    if (type == OUTPUT_MATCH)
    {
        timer_emulation::busTxPinFunction(gpio, function);
    }
    // gpio_set_function() would end an inversion of the input: the RX pin of a bus with an inverting coupler gets its
    // function and the inversion in one write
    if (timer_emulation::busRxPinInverted(gpio))
    {
        setFunctionInputInverted(gpio, function);
    }
    else
    {
        gpio_set_function(gpio, function);
    }

    // As last step, set pin direction after the function is configured
    const bool isOutput = (type == OUTPUT) || (type == OUTPUT_MATCH);
    setDirection(gpio, isOutput);
}

void pinDirection(const uint32_t pin, const uint32_t dir)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return;
    }

    setDirection(gpio, dir == OUTPUT);
}

void openDrainWrite(const uint64_t gpioMask, const bool value)
{
    const uint32_t interruptStatus = save_and_disable_interrupts();
    assignBits(openDrainHigh, gpioMask, value);
    updateOpenDrainOutputEnable(gpioMask);
    restore_interrupts(interruptStatus);
}

void pinEdgePause()
{
    // At least 1 us, assumed: the SHT1x allows a clock of up to 1 MHz at 3.3 V (SHT1x datasheet, not checked here).
    // The single NOP of the LPC11xx would take about 7 ns at the 150 MHz of the RP2350.
    busy_wait_us_32(PinEdgePauseUs);
}

void pinInterruptMode(const uint32_t pin, const uint16_t interruptMode, const uint32_t pinModeConfig)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return;
    }

    // Ensure that the pin is at least configured as INPUT, otherwise the interrupt configuration will not work.
    pinMode(pin, pinModeConfig | INPUT);

    interruptEnabled[gpio] = false;
    gpio_set_irq_enabled(gpio, AllInterruptEvents, false);
    interruptEvents[gpio] = static_cast<uint8_t>(gpioInterruptEvents(interruptMode));
    gpio_acknowledge_irq(gpio, AllInterruptEvents); // discard edges detected before

    if (interruptMode & INTERRUPT_ENABLED)
    {
        interruptEnabled[gpio] = true;
        gpio_set_irq_enabled(gpio, interruptEvents[gpio], true);
    }
}

void pinEnableInterrupt(const uint32_t pin)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return;
    }

    interruptEnabled[gpio] = true;
    gpio_set_irq_enabled(gpio, interruptEvents[gpio], true);
}

void pinDisableInterrupt(const uint32_t pin)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return;
    }

    interruptEnabled[gpio] = false;
    gpio_set_irq_enabled(gpio, AllInterruptEvents, false);
}

bool pinInterruptEnabled(const uint32_t pin)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return false;
    }

    return interruptEnabled[gpio];
}

void portMode(const uint8_t portNum, uint32_t pinMask, const uint32_t mode)
{
    // Only the PinMode values without a pin function are used, as with the LPC11xx
    const uint32_t modeWithoutFunction = mode & ~PinModeFunc(static_cast<PinFunc>(31));
    for (uint32_t pinNum = 0; pinMask != 0; ++pinNum, pinMask >>= 1)
    {
        if (pinMask & 1)
        {
            pinMode(portNum * 32 + pinNum, modeWithoutFunction);
        }
    }
}

void portDirection(const uint8_t portNum, uint32_t pinMask, const uint32_t dir)
{
    for (uint32_t pinNum = 0; pinMask != 0; ++pinNum, pinMask >>= 1)
    {
        if (pinMask & 1)
        {
            pinDirection(portNum * 32 + pinNum, dir);
        }
    }
}

uint32_t pulseIn(const uint32_t pin, const bool state, const uint32_t timeout)
{
    const uint32_t gpio = digitalPinToGpio(pin);
    if (!isValidGpio(gpio))
    {
        return 0;
    }

    const uint32_t start = time_us_32();
    auto timedOut = [start, timeout]() { return (time_us_32() - start) >= timeout; };

    // Wait for any previous pulse to end
    while (gpio_get(gpio) == state)
    {
        if (timedOut())
        {
            return 0;
        }
    }

    // Wait for the pulse to start
    while (gpio_get(gpio) != state)
    {
        if (timedOut())
        {
            return 0;
        }
    }

    // Wait for the pulse to stop
    const uint32_t pulseStart = time_us_32();
    while (gpio_get(gpio) == state)
    {
        if (timedOut())
        {
            return 0;
        }
    }

    return time_us_32() - pulseStart;
}
