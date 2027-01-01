/*
 *  extra_bus.h - The further KNX buses of an RP2350 device (CMake option SBLIB_BUS_COUNT): the timer of a further bus
 *                with the pins and the PIO block of its line.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_EXTRA_BUS_H_
#define SBLIB_EXTRA_BUS_H_

#include "sblib/platform_detect.h"
#include "sblib/timer.h"
#include "sblib/types.h"

#include <hardware/pio.h>

#include <cstdint>

#if !defined(SBLIB_PLATFORM_RP2350) || !defined(SBLIB_BUS_COUNT)
#   error "sblib/extra_bus.h needs the RP2350 and the CMake option SBLIB_BUS_COUNT greater than 1"
#endif

constexpr uint8_t BUS_COUNT_MAX = 3; //!< The timer of each bus needs one of the three free alarms of TIMER0
static_assert(SBLIB_BUS_COUNT >= 2 && SBLIB_BUS_COUNT <= BUS_COUNT_MAX, "SBLIB_BUS_COUNT must be a number from 2 to 3");

constexpr uint8_t TIMER_BUS1 = TIMER32_1 + 1; //!< Number of the timer of bus 1, the first further bus
constexpr uint8_t TIMER_BUS2 = TIMER32_1 + 2; //!< Number of the timer of bus 2 (SBLIB_BUS_COUNT 3)

/**
 * @brief The level of the RX pin of a further bus as its bus coupler gives it.
 */
enum class RxPolarity : uint8_t
{
    Normal,  //!< LOW during a 0 bit, HIGH when idle, as PIN_EIB_RX with the LPC11xx
    Inverted //!< HIGH during a 0 bit, LOW when idle; the library inverts the input of the pin back in its pad
};

/**
 * @brief The timer of a further bus of the device (bus 1 ... SBLIB_BUS_COUNT - 1) with the pins and the PIO block of
 *        its line.
 *
 * @details Bus 0 is the bus of the BCU with timer16_1, PIN_EIB_RX and PIN_EIB_TX. A further bus works like it: a state
 *          machine of @p pio switches the TX pin at the times of the bus PWM, a second one and two DMA channels take
 *          the time of each falling edge of the RX pin as the capture CAP0. All buses share the code and the programs
 *          of the state machines (loaded once per PIO block by the first bus there), and one DMA interrupt
 *          (DMA_IRQ_0) for the RX edges; bus 0 may also end before a further bus. That interrupt has the priority of
 *          the bus timer begun or changed last: Bus::begin() gives every bus timer the highest one, so a lower
 *          priority of one bus timer would lower the capture of all buses. Create the timer as a static
 *          object, give it to the Bus of the line with the same pins and add the interrupt handler of the bus. The
 *          handler runs in the bus interrupt and belongs in RAM like the handler of bus 0 (the RAM check after linking
 *          fails otherwise), so it is written out with SBLIB_RAM_FUNCTION (sblib/ram_function.h) instead of
 *          BUS_TIMER_INTERRUPT_HANDLER:
 *          @code
 *          ExtraBusTimer lineTimer(TIMER_BUS1, pio0, GPIO1, GPIO0);
 *          Bus lineBus(&tables, lineTimer, GPIO1, GPIO0, CAP0, TIMER_MATCH_MAT0, &lineCallback);
 *          extern "C" SBLIB_RAM_FUNCTION void TIMER_BUS1_IRQHandler()
 *          {
 *              lineBus.timerInterruptHandler();
 *          }
 *          @endcode
 *          The handler of the timer TIMER_BUS2 is TIMER_BUS2_IRQHandler. A further bus takes two state machines of
 *          @p pio (PIO0 has two free next to bus 0) and two DMA channels, its timer takes an alarm of TIMER0.
 *          The pins have the polarity of bus 0: TX HIGH during a pulse, RX LOW during a 0 bit. A bus coupler that
 *          gives RX inverted needs RxPolarity::Inverted, e.g.
 *          ExtraBusTimer lineTimer(TIMER_BUS1, pio0, GPIO1, GPIO0, RxPolarity::Inverted).
 */
class ExtraBusTimer : public Timer
{
public:
    /**
     * @brief The timer @p aTimerNum of a further bus on the line at @p rxPin and @p txPin.
     * @details A timer of another ExtraBusTimer, or a pin of bus 0 (PIN_EIB_RX, PIN_EIB_TX) or of another further bus
     *          stops with fatalError().
     * @param aTimerNum - TIMER_BUS1, or TIMER_BUS2 with SBLIB_BUS_COUNT 3; another number stops with fatalError().
     * @param pio       - The PIO block of the state machines of the bus: pio0, pio1 or pio2.
     * @param rxPin     - The pin for receiving from the line, e.g. GPIO1.
     * @param txPin     - The pin for sending to the line, e.g. GPIO0.
     * @param rxPolarity - The level of @p rxPin as the bus coupler gives it: RxPolarity::Normal (default) or
     *                     RxPolarity::Inverted.
     */
    ExtraBusTimer(uint8_t aTimerNum, PIO pio, uint32_t rxPin, uint32_t txPin,
                  RxPolarity rxPolarity = RxPolarity::Normal);
};

#endif /* SBLIB_EXTRA_BUS_H_ */
