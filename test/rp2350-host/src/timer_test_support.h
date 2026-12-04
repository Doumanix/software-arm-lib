/*
 *  timer_test_support.h - Helpers of the host tests of the RP2350 timer emulation (test_timer.cpp,
 *                         test_timer_pio.cpp): interrupt handlers of the four timers that log their
 *                         calls, a fresh emulation for every test, the TX edges and the bus PWM as
 *                         the bus uses it. Implemented in timer_test_support.cpp.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_TIMER_TEST_SUPPORT_H_
#define SBLIB_TEST_RP2350_TIMER_TEST_SUPPORT_H_

#include <cstdint>
#include <functional>
#include <vector>

namespace timertest
{

    constexpr uint32_t BitPulseTime = 35; // KNX 03_02_02 1.2.2.7, Figure 20, page 16: typically 35 us (34 to 36 us)

    // A call of a timer interrupt handler: timer, time, flags and timer value in the handler
    struct HandlerCall
    {
        uint8_t timerNum;
        uint64_t timeUs;
        int flags;
        uint32_t value;
    };

    // The calls of the timer interrupt handlers since fresh()
    extern std::vector<HandlerCall> calls;

    // Runs in the interrupt handler instead of resetFlags() (nullptr: the handler resets the flags)
    extern std::function<void(uint8_t)> handlerHook;

    /**
     * Fresh simulation and emulation for a test: end() of all timers releases the alarms and, on the bus timer,
     * the state machines and DMA channels; the simulation starts again at startUs.
     * @return startUs
     */
    uint64_t fresh(uint64_t startUs = 1000000);

    // Times of the output level changes of the TX pin to level
    std::vector<uint64_t> txEdges(bool level);

    // Starts of the TX state machine: 1 after begin(), one more for each synchronisation after a lost edge
    uint32_t txStateMachineStarts();

    /**
     * Configure timer16_1 like Bus::begin() and the first bit of a telegram (bus.cpp sendNextTelegram):
     * a pulse from pulseStart to pulseStart + BitPulseTime.
     * @return the time of the timer value 0
     */
    uint64_t startBusPulse(uint32_t pulseStart);

} // namespace timertest

#endif /* SBLIB_TEST_RP2350_TIMER_TEST_SUPPORT_H_ */
