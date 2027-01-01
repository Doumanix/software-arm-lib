/*
 *  bus_extra.cpp - RP2350 emulation of the LPC11xx timers: the further KNX buses of a device (CMake option
 *                  SBLIB_BUS_COUNT, bus 1 ... SBLIB_BUS_COUNT - 1), each on a line of its own.
 *
 *  Bus 0 is the bus of the BCU: timer16_1 with PIN_EIB_TX and PIN_EIB_RX in PIO0. A further bus has the timer
 *  TIMER_BUS1 or TIMER_BUS2 (sblib/extra_bus.h) with the pins and the PIO block that the application gives its
 *  ExtraBusTimer. All buses share the TX and RX code (timer_pio_tx.cpp, timer_pio_rx.cpp) with their BusLine as
 *  parameter:
 *  - TX: a state machine with its own copy of the system time switches the TX pin at the planned edge times of the
 *    bus PWM, independent of the interrupts; the alarm interrupt of the timer takes the edge over (timer.cpp).
 *  - RX: a state machine pushes one word per falling edge of the RX pin, two DMA channels take it and copy the system
 *    time of the edge (TIMERAWL); the DMA interrupt then latches the capture CAP0 of the timer.
 *  The state machines of the buses in one PIO block run the programs that the first bus there loaded.
 *  The DMA interrupt of the RX edges of all buses is DMA_IRQ_0 (RxDmaIrq): one handler finds the bus by the
 *  interrupt status bit (INTS0) of its stamp channel.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/extra_bus.h"
#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "sblib/utils.h"
#include "timer_emulation.h"

#include <hardware/gpio.h>
#include <hardware/pio.h>

using namespace timer_emulation;

namespace
{
    // The GPIO is a pin of bus 0 or of a further bus with an ExtraBusTimer
    bool pinOfABus(const uint32_t gpio)
    {
        if (gpio == digitalPinToGpio(PIN_EIB_RX) || gpio == digitalPinToGpio(PIN_EIB_TX))
        {
            return true;
        }
        for (int index = 1; index < BUS_COUNT; ++index)
        {
            const BusLine& bus = busLines[index];
            if (bus.pio != nullptr && (bus.rxGpio == gpio || bus.txGpio == gpio))
            {
                return true;
            }
        }
        return false;
    }

} // namespace

ExtraBusTimer::ExtraBusTimer(const uint8_t aTimerNum, const PIO pio, const uint32_t rxPin, const uint32_t txPin,
                             const RxPolarity rxPolarity) :
    Timer(aTimerNum)
{
    if (aTimerNum < FIRST_EXTRA_BUS_TIMER || aTimerNum >= TimerCount)
    {
        fatalError(); // no further bus has this timer
    }
    BusLine& bus = busOf(aTimerNum);
    const uint32_t rxGpio = digitalPinToGpio(rxPin);
    const uint32_t txGpio = digitalPinToGpio(txPin);
    if (bus.pio != nullptr || pinOfABus(rxGpio) || pinOfABus(txGpio))
    {
        fatalError(); // the timer or a pin belongs to another bus already
    }
    bus.pio = pio;
    bus.rxGpio = rxGpio;
    bus.txGpio = txGpio;
    bus.rxInverted = (rxPolarity == RxPolarity::Inverted);
}

namespace timer_emulation
{
    void extraBusTxPinFunction(const uint32_t gpio, gpio_function_t& function)
    {
        for (int index = 1; index < BUS_COUNT; ++index)
        {
            const BusLine& bus = busLines[index];
            if (bus.pio != nullptr && bus.txGpio == gpio)
            {
                function = static_cast<gpio_function_t>(pio_get_funcsel(bus.pio));
                return;
            }
        }
    }

    void extraBusRxPinInversion(const uint32_t gpio)
    {
        for (int index = 1; index < BUS_COUNT; ++index)
        {
            const BusLine& bus = busLines[index];
            if (bus.pio != nullptr && bus.rxInverted && bus.rxGpio == gpio)
            {
                gpio_set_inover(gpio, GPIO_OVERRIDE_INVERT);
                return;
            }
        }
    }

} // namespace timer_emulation
