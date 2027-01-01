/*
 * Host tests of the digital pin functions of the RP2350 (sblib/src/rp2350/digital_pin.cpp) against the GPIO
 * simulation (sim/pico_sim.cpp).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "pico_sim.h"

#include <iterator>
#include <stdexcept>
#include <vector>
#include <catch.hpp>

namespace
{
    // GPIOs of the RP2350A (Pico 2: GPIO 0 ... 29) without a function on the test board
    constexpr uint32_t TestPin = 7;
    constexpr uint32_t NeighbourPin = 8;
    constexpr uint32_t PortPinA = 9;
    constexpr uint32_t PortPinB = 10;
    constexpr uint32_t PortPinC = 11;
    constexpr uint32_t LastGpio = 29;

    // Pins without a GPIO: not connected, the first number after the GPIOs of the simulation, out of every range
    constexpr uint32_t NotConnectedPin = GPIO_NC;
    constexpr uint32_t FirstPinAfterGpios = NUM_BANK0_GPIOS;
    constexpr uint32_t PinOutOfRange = 255;

    constexpr PinFunc UnknownPinFunction = static_cast<PinFunc>(31); // the largest value of the PinModeFunc() field
    constexpr uint32_t PulseTimeoutUs = 10;

    // pulseIn() on a valid GPIO: the pulse starts PulseDelayUs after the call; timeout PulseWaitUs
    constexpr uint32_t PulseDelayUs = 20;
    constexpr uint32_t PulseLengthUs = 150;
    constexpr uint32_t PulseWaitUs = 1000;
    // The simulated time has whole microseconds and advances while pulseIn() polls it (busy wait model)
    constexpr uint32_t PulseResolutionUs = 1;

    // Input level of gpio over the simulated time: initialLevel, toggled at each of toggleUs (ascending)
    void inputLevels(const uint32_t gpio, const bool initialLevel, const std::vector<uint64_t> toggleUs)
    {
        sim::setInputModel(gpio,
                           [initialLevel, toggleUs]()
                           {
                               bool level = initialLevel;
                               for (const uint64_t t: toggleUs)
                               {
                                   if (sim::now() >= t)
                                   {
                                       level = !level;
                                   }
                               }
                               return level;
                           });
    }

    void checkLength(const uint32_t measuredUs, const uint32_t expectedUs)
    {
        CHECK(measuredUs + PulseResolutionUs >= expectedUs);
        CHECK(measuredUs <= expectedUs + PulseResolutionUs);
    }

    void checkPulseLength(const uint32_t measuredUs)
    {
        checkLength(measuredUs, PulseLengthUs);
    }

    // The simulated GPIOs as after reset. The events of a pin interrupt are set by pinInterruptMode() in each test
    // before pinEnableInterrupt() uses them. pinMode() without OPEN_DRAIN ends the open-drain emulation of an earlier
    // test before the reset of the simulation.
    struct PinFixture
    {
        PinFixture()
        {
            for (uint32_t gpio = 0; gpio < NUM_BANK0_GPIOS; ++gpio)
            {
                pinMode(gpio, INPUT);
            }
            sim::reset();
        }
    };

    uint32_t irqCalls = 0;

    void onPinIrq()
    {
        ++irqCalls;
        gpio_acknowledge_irq(TestPin, GPIO_IRQ_EDGE_FALL);
    }

} // namespace

TEST_CASE_METHOD(PinFixture, "Pin modes map direction pulls input and latch", "[pin]")
{
    for (const uint32_t mode: {INPUT, OUTPUT, INPUT_CAPTURE, OUTPUT_MATCH})
    {
        digitalWrite(TestPin, true);
        pinMode(TestPin, mode | REPEATER_MODE | HYSTERESIS);
        const auto& config = sim::pinConfig(TestPin);
        REQUIRE(config.function == GPIO_FUNC_SIO);
        REQUIRE(config.output == (mode == OUTPUT || mode == OUTPUT_MATCH));
        REQUIRE(config.pullUp);
        REQUIRE(config.pullDown);
        REQUIRE(config.inputEnabled);
        REQUIRE(digitalRead(TestPin));
    }
    pinMode(TestPin, INPUT | PULL_UP);
    REQUIRE(sim::pinConfig(TestPin).pullUp);
    REQUIRE_FALSE(sim::pinConfig(TestPin).pullDown);
    pinMode(TestPin, INPUT | PULL_DOWN);
    REQUIRE_FALSE(sim::pinConfig(TestPin).pullUp);
    REQUIRE(sim::pinConfig(TestPin).pullDown);
    pinMode(TestPin, INPUT);
    REQUIRE_FALSE(sim::pinConfig(TestPin).pullUp);
    REQUIRE_FALSE(sim::pinConfig(TestPin).pullDown);
    pinMode(TestPin, INPUT_ANALOG | REPEATER_MODE);
    REQUIRE(sim::pinConfig(TestPin).function == GPIO_FUNC_NULL);
    REQUIRE_FALSE(sim::pinConfig(TestPin).inputEnabled);
    REQUIRE_FALSE(sim::pinConfig(TestPin).pullUp);
    REQUIRE_FALSE(sim::pinConfig(TestPin).pullDown);
    pinMode(TestPin, INPUT);
    REQUIRE(sim::pinConfig(TestPin).inputEnabled);
}

// OPEN_DRAIN as on the LPC11xx (digital_pin.h, PinMode OPEN_DRAIN: "a 1 disables the high-drive transistor"):
// value 1 = released, 0 = low. On the RP2350 the latch (sim::pinLevel) stays 0, the output enable
// (pinConfig().output) carries the value.
TEST_CASE_METHOD(PinFixture, "Pin OPEN_DRAIN keeps the latch at 0 and switches the output enable", "[pin]")
{
    // A pin driving a 1 is released before its latch becomes 0, it never drives a 0 in between
    bool drivenLow = false;
    sim::onPinChange(TestPin,
                     [&drivenLow](const bool level) { drivenLow |= !level && sim::pinConfig(TestPin).output; });
    pinMode(TestPin, OUTPUT);
    digitalWrite(TestPin, true);
    pinMode(TestPin, OUTPUT | OPEN_DRAIN | PULL_UP);
    REQUIRE_FALSE(drivenLow);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    REQUIRE(sim::pinConfig(TestPin).pullUp);
    REQUIRE(sim::pinConfig(TestPin).function == GPIO_FUNC_SIO);
    digitalWrite(TestPin, false);
    REQUIRE(sim::pinConfig(TestPin).output);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
    digitalWrite(TestPin, true);
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
    // the value written before pinMode() is the logical value: 0 pulls low at once
    digitalWrite(NeighbourPin, false);
    pinMode(NeighbourPin, OUTPUT | OPEN_DRAIN);
    REQUIRE(sim::pinConfig(NeighbourPin).output);
}

TEST_CASE_METHOD(PinFixture, "Pin OPEN_DRAIN keeps the value when the direction changes", "[pin]")
{
    pinMode(TestPin, OUTPUT | OPEN_DRAIN);
    digitalWrite(TestPin, false);
    pinDirection(TestPin, INPUT);
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    pinDirection(TestPin, OUTPUT);
    REQUIRE(sim::pinConfig(TestPin).output);
    portDirection(0, 1u << TestPin, INPUT);
    digitalWrite(TestPin, true); // an input stays an input
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    digitalWrite(TestPin, false);
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    portDirection(0, 1u << TestPin, OUTPUT);
    REQUIRE(sim::pinConfig(TestPin).output);
    digitalWrite(TestPin, true);
    pinDirection(TestPin, INPUT);
    pinDirection(TestPin, OUTPUT);
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
}

TEST_CASE_METHOD(PinFixture, "Pin INPUT | OPEN_DRAIN stays an input until pinDirection(OUTPUT)", "[pin]")
{
    pinMode(TestPin, INPUT | OPEN_DRAIN | PULL_UP);
    digitalWrite(TestPin, false);
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    REQUIRE(sim::pinConfig(TestPin).pullUp);
    pinDirection(TestPin, OUTPUT);
    REQUIRE(sim::pinConfig(TestPin).output);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
    digitalWrite(TestPin, true);
    REQUIRE_FALSE(sim::pinConfig(TestPin).output);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
}

TEST_CASE_METHOD(PinFixture, "Pin mode without OPEN_DRAIN ends the emulation with the logical value", "[pin]")
{
    pinMode(TestPin, OUTPUT | OPEN_DRAIN);
    digitalWrite(TestPin, true);
    pinMode(TestPin, OUTPUT);
    REQUIRE(sim::pinConfig(TestPin).output);
    REQUIRE(sim::pinLevel(TestPin));
    digitalWrite(TestPin, false);
    REQUIRE(sim::pinConfig(TestPin).output);
    REQUIRE_FALSE(sim::pinLevel(TestPin));
    digitalWrite(TestPin, true);
    REQUIRE(sim::pinConfig(TestPin).output);
    REQUIRE(sim::pinLevel(TestPin));
}

TEST_CASE_METHOD(PinFixture, "Pin portWriteMask with open-drain and push-pull pins", "[pin]")
{
    portMode(0, 1u << PortPinA, OUTPUT | OPEN_DRAIN);
    pinMode(PortPinB, OUTPUT);
    const uint32_t mask = (1u << PortPinA) | (1u << PortPinB);
    portWriteMask(0, mask, false);
    REQUIRE(sim::pinConfig(PortPinA).output);
    REQUIRE_FALSE(sim::pinLevel(PortPinA));
    REQUIRE_FALSE(sim::pinLevel(PortPinB));
    portWriteMask(0, mask, true);
    REQUIRE_FALSE(sim::pinConfig(PortPinA).output);
    REQUIRE_FALSE(sim::pinLevel(PortPinA));
    REQUIRE(sim::pinConfig(PortPinB).output);
    REQUIRE(sim::pinLevel(PortPinB));
    REQUIRE(sim::pinConfig(PortPinC).calls == 0);
}

TEST_CASE_METHOD(PinFixture, "Pin peripheral function mappings", "[pin]")
{
    for (const PinFunc function: {PF_RXD, PF_TXD, PF_RTS, PF_CTS})
    {
        pinMode(TestPin, INPUT | PinModeFunc(function));
        REQUIRE(sim::pinConfig(TestPin).function == GPIO_FUNC_UART);
    }
    for (const PinFunc function: {PF_SCK, PF_MISO, PF_MOSI, PF_SSEL})
    {
        pinMode(TestPin, OUTPUT | PinModeFunc(function));
        REQUIRE(sim::pinConfig(TestPin).function == GPIO_FUNC_SPI);
    }
    for (const PinFunc function: {PF_SDA, PF_SCL})
    {
        pinMode(TestPin, INPUT | PinModeFunc(function));
        REQUIRE(sim::pinConfig(TestPin).function == GPIO_FUNC_I2C);
    }
    for (const PinFunc function: {PF_NONE, PF_PIO, PF_MAT, PF_CAP})
    {
        pinMode(TestPin, INPUT | PinModeFunc(function));
        REQUIRE(sim::pinConfig(TestPin).function == GPIO_FUNC_SIO);
    }
    REQUIRE_THROWS_AS(pinMode(TestPin, PinModeFunc(UnknownPinFunction)), std::runtime_error);
}

TEST_CASE_METHOD(PinFixture, "Pin OUTPUT_MATCH gives PIN_EIB_TX to the TX state machine (PIO0)", "[pin]")
{
    pinMode(PIN_EIB_TX, OUTPUT_MATCH);
    REQUIRE(sim::pinConfig(digitalPinToGpio(PIN_EIB_TX)).function == GPIO_FUNC_PIO0);
    REQUIRE(sim::pinConfig(digitalPinToGpio(PIN_EIB_TX)).output);
}

TEST_CASE_METHOD(PinFixture, "Pin PIN_EIB_RX keeps its input without PIN_EIB_RX_INVERTED", "[pin]")
{
    // The bus coupler of the test board gives PIN_EIB_RX with the polarity of the LPC11xx (board header)
    static_assert(PIN_EIB_RX_INVERTED == 0, "the test board does not invert PIN_EIB_RX");
    pinMode(PIN_EIB_RX, INPUT_CAPTURE | HYSTERESIS);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(PIN_EIB_RX)).inputInverted);
}

TEST_CASE_METHOD(PinFixture, "Pin invalid pins have no SDK effects", "[pin]")
{
    for (const uint32_t pin: {NotConnectedPin, FirstPinAfterGpios, PinOutOfRange})
    {
        pinMode(pin, OUTPUT | OPEN_DRAIN);
        pinDirection(pin, OUTPUT);
        pinInterruptMode(pin, INTERRUPT_ENABLED | INTERRUPT_EDGE_BOTH);
        pinEnableInterrupt(pin);
        pinDisableInterrupt(pin);
        digitalWrite(pin, true);
        REQUIRE_FALSE(digitalRead(pin));
        REQUIRE(pulseIn(pin, true, PulseTimeoutUs) == 0);
    }
    REQUIRE(sim::gpioCalls() == 0);
    for (uint gpio = 0; gpio < NUM_BANK0_GPIOS; ++gpio)
    {
        REQUIRE(sim::pinConfig(gpio).calls == 0);
        REQUIRE(sim::pinIrqEvents(gpio) == 0);
        REQUIRE_FALSE(sim::pinLevel(gpio));
    }
}

TEST_CASE_METHOD(PinFixture, "Pin digital IO and port masks preserve unrelated bits", "[pin]")
{
    digitalWrite(TestPin, true);
    REQUIRE(digitalRead(TestPin));
    digitalWrite(TestPin, false);
    REQUIRE_FALSE(digitalRead(TestPin));
    digitalWrite(NeighbourPin, true);
    portWriteMask(0, (1u << TestPin) | (1u << LastGpio), true);
    REQUIRE(digitalRead(TestPin));
    REQUIRE(digitalRead(NeighbourPin));
    REQUIRE(digitalRead(LastGpio));
    portWriteMask(0, 1u << TestPin, false);
    REQUIRE_FALSE(digitalRead(TestPin));
    REQUIRE(digitalRead(NeighbourPin));
    REQUIRE(digitalRead(LastGpio));
    // portMode() takes the mode without the pin function, as on the LPC11xx
    portMode(0, (1u << PortPinA) | (1u << PortPinB), OUTPUT | PULL_UP | PinModeFunc(PF_TXD));
    REQUIRE(sim::pinConfig(PortPinA).function == GPIO_FUNC_SIO);
    REQUIRE(sim::pinConfig(PortPinB).output);
    REQUIRE(sim::pinConfig(PortPinB).pullUp);
    REQUIRE(sim::pinConfig(PortPinC).calls == 0);
    portDirection(0, 1u << PortPinA, INPUT);
    REQUIRE_FALSE(sim::pinConfig(PortPinA).output);
    REQUIRE(sim::pinConfig(PortPinB).output);
    pinDirection(PortPinB, INPUT);
    REQUIRE_FALSE(sim::pinConfig(PortPinB).output);
}

TEST_CASE_METHOD(PinFixture, "Pin port 1 masks reach GPIO 32 to 47 and leave port 0 alone", "[pin]")
{
    // Port 1 is the second GPIO bank, GPIO32 ... GPIO47 of the QFN-80 packages (RP2350B, RP2354B; sblib/ioports.h);
    // the simulation has 48 GPIOs. Bit n of a port 1 mask is GPIO32 + n.
    constexpr uint8_t Port1 = 1;
    constexpr uint32_t Port1First = GPIO32;
    digitalWrite(GPIO33, true);
    portWriteMask(Port1, (1u << (GPIO32 - Port1First)) | (1u << (GPIO47 - Port1First)), true);
    REQUIRE(digitalRead(GPIO32));
    REQUIRE(digitalRead(GPIO33));
    REQUIRE(digitalRead(GPIO47));
    REQUIRE_FALSE(digitalRead(GPIO46));
    REQUIRE_FALSE(digitalRead(GPIO0));
    REQUIRE_FALSE(digitalRead(GPIO15));
    portWriteMask(Port1, 1u << (GPIO47 - Port1First), false);
    REQUIRE_FALSE(digitalRead(GPIO47));
    REQUIRE(digitalRead(GPIO32));
    portMode(Port1, (1u << (GPIO32 - Port1First)) | (1u << (GPIO33 - Port1First)),
             OUTPUT | PULL_UP | PinModeFunc(PF_TXD));
    REQUIRE(sim::pinConfig(GPIO32).function == GPIO_FUNC_SIO);
    REQUIRE(sim::pinConfig(GPIO33).output);
    REQUIRE(sim::pinConfig(GPIO33).pullUp);
    REQUIRE(sim::pinConfig(GPIO34).calls == 0);
    portDirection(Port1, 1u << (GPIO32 - Port1First), INPUT);
    REQUIRE_FALSE(sim::pinConfig(GPIO32).output);
    REQUIRE(sim::pinConfig(GPIO33).output);
    REQUIRE(sim::pinConfig(GPIO0).calls == 0);
    REQUIRE(sim::pinConfig(GPIO1).calls == 0);
}

TEST_CASE_METHOD(PinFixture, "Pin interrupt modes select and retain SDK events", "[pin]")
{
    const uint16_t modes[] = {INTERRUPT_LEVEL_LOW, INTERRUPT_LEVEL_HIGH, INTERRUPT_EDGE_FALLING, INTERRUPT_EDGE_RISING,
                              INTERRUPT_EDGE_BOTH};
    const uint32_t events[] = {GPIO_IRQ_LEVEL_LOW, GPIO_IRQ_LEVEL_HIGH, GPIO_IRQ_EDGE_FALL, GPIO_IRQ_EDGE_RISE,
                               GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE};
    static_assert(std::size(modes) == std::size(events), "one event mask per mode");
    for (size_t i = 0; i < std::size(modes); ++i)
    {
        sim::fallingEdge(TestPin);
        pinInterruptMode(TestPin, modes[i], PULL_UP);
        REQUIRE(sim::pinIrqEvents(TestPin) == 0);
        REQUIRE(sim::pinConfig(TestPin).pullUp);
        REQUIRE_FALSE(sim::pinConfig(TestPin).output);
        pinEnableInterrupt(TestPin);
        REQUIRE(sim::pinIrqEvents(TestPin) == events[i]);
        REQUIRE(gpio_get_irq_event_mask(TestPin) == 0);
        pinDisableInterrupt(TestPin);
        REQUIRE(sim::pinIrqEvents(TestPin) == 0);
        pinInterruptMode(TestPin, modes[i] | INTERRUPT_ENABLED);
        REQUIRE(sim::pinIrqEvents(TestPin) == events[i]);
    }
}

TEST_CASE_METHOD(PinFixture, "Pin interrupt state reported as the switches set it", "[pin]")
{
    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING);
    REQUIRE_FALSE(pinInterruptEnabled(TestPin));
    pinEnableInterrupt(TestPin);
    REQUIRE(pinInterruptEnabled(TestPin));
    REQUIRE(sim::pinIrqEvents(TestPin) == GPIO_IRQ_EDGE_FALL);
    pinDisableInterrupt(TestPin);
    REQUIRE_FALSE(pinInterruptEnabled(TestPin));
    REQUIRE(sim::pinIrqEvents(TestPin) == 0);
    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING | INTERRUPT_ENABLED);
    REQUIRE(pinInterruptEnabled(TestPin));
    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING);
    REQUIRE_FALSE(pinInterruptEnabled(TestPin));
    REQUIRE_FALSE(pinInterruptEnabled(NotConnectedPin));
}

TEST_CASE_METHOD(PinFixture, "Pin interrupt state set before the register switches", "[pin]")
{
    // pinInterruptMode() with INTERRUPT_ENABLED switches off and on, the three other calls switch once each
    constexpr uint32_t SWITCHES = 5;
    uint32_t switches = 0;
    uint32_t staleStates = 0;
    sim::setGpioIrqEnableHook(
            [&switches, &staleStates](const uint gpio, const bool enabled)
            {
                if (gpio != TestPin)
                {
                    return;
                }
                switches++;
                if (pinInterruptEnabled(TestPin) != enabled)
                {
                    staleStates++;
                }
            });

    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING | INTERRUPT_ENABLED);
    pinDisableInterrupt(TestPin);
    pinEnableInterrupt(TestPin);
    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING);
    sim::setGpioIrqEnableHook(nullptr);

    REQUIRE(switches == SWITCHES);
    REQUIRE(staleStates == 0);
}

TEST_CASE_METHOD(PinFixture, "Pin interrupt stays off after an interrupt that saves and restores its state", "[pin]")
{
    // An interrupt right after the register is switched off uses the pin like OneWire does: it switches the
    // interrupt off and restores the state it read before
    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING | INTERRUPT_ENABLED);
    sim::setGpioIrqEnableHook(
            [](const uint gpio, const bool enabled)
            {
                if ((gpio != TestPin) || enabled)
                {
                    return;
                }
                const bool wasEnabled = pinInterruptEnabled(TestPin);
                pinDisableInterrupt(TestPin);
                if (wasEnabled)
                {
                    pinEnableInterrupt(TestPin);
                }
            });

    pinDisableInterrupt(TestPin);
    sim::setGpioIrqEnableHook(nullptr);

    REQUIRE_FALSE(pinInterruptEnabled(TestPin));
    REQUIRE(sim::pinIrqEvents(TestPin) == 0);
}

TEST_CASE_METHOD(PinFixture, "Pin IRQ registration dispatch disable and reenable", "[pin]")
{
    irqCalls = 0;
    gpio_add_raw_irq_handler(TestPin, onPinIrq);
    irq_set_enabled(IO_IRQ_BANK0, true);
    pinInterruptMode(TestPin, INTERRUPT_EDGE_FALLING | INTERRUPT_ENABLED);
    sim::fallingEdge(TestPin);
    REQUIRE(irqCalls == 1);
    pinDisableInterrupt(TestPin);
    sim::fallingEdge(TestPin);
    REQUIRE(irqCalls == 1);
    pinEnableInterrupt(TestPin);
    REQUIRE(irqCalls == 2);
    gpio_remove_raw_irq_handler(TestPin, onPinIrq);
    pinDisableInterrupt(TestPin);
    sim::fallingEdge(TestPin);
    REQUIRE(irqCalls == 2);
}

TEST_CASE_METHOD(PinFixture, "Pin pulseIn() measures a pulse from its start to its end", "[pin]")
{
    sim::setBusyWaitAdvance(true);
    pinMode(TestPin, INPUT);
    const uint64_t callUs = sim::now();
    SECTION("HIGH pulse")
    {
        inputLevels(TestPin, false, {callUs + PulseDelayUs, callUs + PulseDelayUs + PulseLengthUs});
        checkPulseLength(pulseIn(TestPin, true, PulseWaitUs));
    }
    SECTION("LOW pulse")
    {
        inputLevels(TestPin, true, {callUs + PulseDelayUs, callUs + PulseDelayUs + PulseLengthUs});
        checkPulseLength(pulseIn(TestPin, false, PulseWaitUs));
    }
}

TEST_CASE_METHOD(PinFixture, "Pin pulseIn() skips a pulse already running and measures the next one", "[pin]")
{
    sim::setBusyWaitAdvance(true);
    pinMode(TestPin, INPUT);
    const uint64_t callUs = sim::now();
    // HIGH at the call until callUs + PulseDelayUs, then the pulse to measure
    const uint64_t startUs = callUs + 2 * PulseDelayUs;
    inputLevels(TestPin, true, {callUs + PulseDelayUs, startUs, startUs + PulseLengthUs});
    checkPulseLength(pulseIn(TestPin, true, PulseWaitUs));
}

TEST_CASE_METHOD(PinFixture, "Pin pulseIn() returns 0 if no complete pulse comes within the timeout", "[pin]")
{
    sim::setBusyWaitAdvance(true);
    pinMode(TestPin, INPUT);
    const uint64_t callUs = sim::now();
    const uint64_t startUs = callUs + PulseDelayUs;
    SECTION("no pulse: returns after the timeout")
    {
        inputLevels(TestPin, false, {});
        CHECK(pulseIn(TestPin, true, PulseWaitUs) == 0);
        CHECK(sim::now() - callUs >= PulseWaitUs);
        CHECK(sim::now() - callUs <= PulseWaitUs + 1);
    }
    SECTION("the pulse ends 1 us before the timeout: measured")
    {
        inputLevels(TestPin, false, {startUs, callUs + PulseWaitUs - 1});
        checkLength(pulseIn(TestPin, true, PulseWaitUs), PulseWaitUs - 1 - PulseDelayUs);
    }
    SECTION("the pulse ends at the timeout: 0")
    {
        inputLevels(TestPin, false, {startUs, callUs + PulseWaitUs});
        CHECK(pulseIn(TestPin, true, PulseWaitUs) == 0);
    }
}
