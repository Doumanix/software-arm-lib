/*
 *  timer_test_support.cpp - Helpers of the host tests of the RP2350 timer emulation, see timer_test_support.h.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_test_support.h"
#include "sblib/timer.h"
#include "sblib/io_pin_names.h"
#include "rp2350/timer_emulation.h"
#include "pico_sim.h"

namespace timertest
{

    std::vector<HandlerCall> calls;
    std::function<void(uint8_t)> handlerHook;

} // namespace timertest

namespace
{

    // The four timers of the LPC11xx (the timers of further buses, SBLIB_BUS_COUNT, belong to their tests)
    const Timer* const timerObjects[] = {&timer16_0, &timer16_1, &timer32_0, &timer32_1};

    void onTimerIrq(const uint8_t timerNum)
    {
        const Timer& t = *timerObjects[timerNum];
        timertest::calls.push_back({timerNum, sim::now(), t.flags(), t.value()});
        if (timertest::handlerHook)
        {
            timertest::handlerHook(timerNum);
        }
        else
        {
            t.resetFlags(); // as an interrupt handler does it
        }
    }

} // namespace

namespace timertest
{

    uint64_t fresh(const uint64_t startUs)
    {
        // end() releases the alarm and, on the bus timer, the state machines and DMA channels of the last test
        for (const Timer* const timer: timerObjects)
        {
            timer->end();
        }
        sim::reset(startUs);
        sim::setBusyWaitAdvance(true); // the pulse end waits up to a few microseconds in the interrupt
        // end() keeps the match and capture configuration of a timer: start values for the next test
        for (auto& st: timer_emulation::timers)
        {
            st = timer_emulation::TimerState{};
        }
        calls.clear();
        handlerHook = nullptr;
        return startUs;
    }

    std::vector<uint64_t> txEdges(const bool level)
    {
        std::vector<uint64_t> result;
        for (const auto& e: sim::pinLog(PIN_EIB_TX))
        {
            if (e.level == level)
            {
                result.push_back(e.timeUs);
            }
        }
        return result;
    }

    uint32_t txStateMachineStarts()
    {
        return sim::pioSmStarts(static_cast<uint>(timer_emulation::busOf(TIMER16_1).tx.sm));
    }

    uint64_t startBusPulse(const uint32_t pulseStart)
    {
        timer16_1.setIRQPriority(InterruptPriority::highest);
        timer16_1.begin();
        timer16_1.pwmEnable(TIMER_MATCH_MAT0);
        timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
        timer16_1.interrupts();
        timer16_1.restart();
        const auto t0 = sim::now();
        timer16_1.match(TIMER_MATCH_MAT0, pulseStart);
        timer16_1.match(TIMER_MATCH_MAT2, pulseStart + BitPulseTime - 1);
        timer16_1.matchMode(TIMER_MATCH_MAT2, RESET | INTERRUPT);
        return t0;
    }

} // namespace timertest

extern "C" void TIMER16_0_IRQHandler()
{
    onTimerIrq(TIMER16_0);
}
extern "C" void TIMER16_1_IRQHandler()
{
    onTimerIrq(TIMER16_1);
}
extern "C" void TIMER32_0_IRQHandler()
{
    onTimerIrq(TIMER32_0);
}
extern "C" void TIMER32_1_IRQHandler()
{
    onTimerIrq(TIMER32_1);
}

uint32_t SystemCoreClock = SYS_CLK_HZ; // sblib/platform.h, defined like in the RP2350 platform (rp2350/platform.cpp)
