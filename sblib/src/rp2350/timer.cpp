/*
 *  timer.cpp - Emulation of the LPC11xx timers (Timer class), RP2350 implementation.
 *
 *  The timer value is derived from the 1 MHz system timer (TIMER0): value = now - start,
 *  masked to 16 or 32 bit. Match and capture behave like the LPC11xx timers as far as the
 *  KNX bus (src/eib/bus.cpp) uses them:
 *
 *  - Match channels with INTERRUPT, RESET, STOP: one dedicated hardware alarm per timer is
 *    programmed to the next due match. The alarm interrupt applies RESET/STOP; as on the LPC11xx
 *    only a channel with INTERRUPT sets its match flag and calls the interrupt handler of the
 *    timer (e.g. TIMER16_1_IRQHandler).
 *    No SDK alarm pool and no SDK alarm callback is used: the alarm interrupts come directly
 *    from the vector table to the code in RAM, the alarms are programmed by register.
 *  - A match event happens when the timer value reaches the match value. A match value that
 *    is already passed fires as soon as possible (the LPC11xx would wait for the counter wrap).
 *    After the event the channel matches again only when the counter reaches the match value
 *    the next time: after a RESET, after the 16 bit wrap (65536 us later), or after match(),
 *    value(), restart(). 32 bit timers: no wrap emulated (71 minutes).
 *  - RESET as on the LPC11xx: the timer holds the match value for one microsecond and is 0
 *    in the next one, so a RESET cycle lasts match value + 1 microseconds.
 *  - PWM of the bus timer (timer16_1): MAT0 starts the pulse (PIN_EIB_TX HIGH), the cycle
 *    reset by MAT2 ends it (PIN_EIB_TX LOW one microsecond after the MAT2 event, so the pulse
 *    lasts MAT2 + 1 - MAT0). MAT0 is one-shot: after it fired, the next match(MAT0, value)
 *    re-arms it; the match value stays readable as on the LPC11xx.
 *    The TX edges are switched like by the PWM hardware of the LPC11xx: a PIO state machine with
 *    its own copy of the system time switches PIN_EIB_TX at the planned edge times, independent of
 *    the interrupts (timer_pio_tx.cpp). The match processing takes the edge over in the alarm
 *    interrupt of the timer.
 *    Sentinels as used by the bus: MAT0 >= 0xffff and MAT2 >= 0xfffe are disabled. They apply
 *    to the bus timer only, the other timers match every value as on the LPC11xx.
 *  - Capture CAP0 of timer16_1: a PIO state machine detects the falling edges of PIN_EIB_RX and
 *    DMA copies the system time (TIMERAWL) of each edge. The capture value is the timer value at
 *    that time, as latched by the LPC11xx capture hardware, independent of the interrupt latency.
 *    The DMA interrupt then sets the capture flag and calls the interrupt handler of the timer
 *    (timer_pio_rx.cpp).
 *    As with the LPC11xx the capture value is latched with FALLING_EDGE also without INTERRUPT;
 *    the capture flag and the interrupt handler need INTERRUPT. Every edge is captured as on the
 *    LPC11xx, there is no spike filter (bus.cpp checks short pulses itself).
 *  - A flag set while the timer interrupt is disabled calls the handler as soon as
 *    interrupts() enables it again, like a pending NVIC interrupt.
 *
 *  Not emulated: prescaler (always 1 MHz), counterMode(), match pin actions CLEAR/SET/TOGGLE,
 *  PWM except the bus PWM, capture except falling edges on CAP0 of the bus timer. These calls
 *  stop with fatalError():
 *  - prescaler() with a value other than 1 MHz,
 *  - counterMode() and matchModePinConfig() with a value other than DISABLE,
 *  - matchMode() with CLEAR, SET or TOGGLE (passed to matchModePinConfig() as on the LPC11xx),
 *  - pwmEnable() on a channel other than MAT0 of the bus timer,
 *  - captureMode() with RISING_EDGE, or with FALLING_EDGE on a channel other than CAP0 of the
 *    bus timer. DISABLE and INTERRUPT without an edge are accepted on every channel; without an
 *    edge the LPC11xx captures nothing and raises no capture interrupt either.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/timer.h"
#include "sblib/interrupt.h"
#include "sblib/io_pin_names.h"
#include "sblib/utils.h"
#include "timer_emulation.h"

#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/sync.h>
#include <hardware/timer.h>

using namespace timer_emulation;

// BUS_TIMER_INTERRUPT_HANDLER(TIMER16_1_IRQHandler, ...). Weak, not every timer has one.
extern "C" void TIMER16_0_IRQHandler() __attribute__((weak));
extern "C" void TIMER16_1_IRQHandler() __attribute__((weak));
extern "C" void TIMER32_0_IRQHandler() __attribute__((weak));
extern "C" void TIMER32_1_IRQHandler() __attribute__((weak));
#if SBLIB_BUS_COUNT > 1
// The handlers of the further buses (sblib/extra_bus.h): BUS_TIMER_INTERRUPT_HANDLER(TIMER_BUS1_IRQHandler, ...)
extern "C" void TIMER_BUS1_IRQHandler() __attribute__((weak));
#endif
#if SBLIB_BUS_COUNT > 2
extern "C" void TIMER_BUS2_IRQHandler() __attribute__((weak));
#endif

Timer timer16_0(TIMER16_0);
Timer timer16_1(TIMER16_1);
Timer timer32_0(TIMER32_0);
Timer timer32_1(TIMER32_1);

namespace timer_emulation
{
    TimerState timers[TimerCount];
}

namespace
{
    // Timer of each hardware alarm (index: alarm number), -1 if none. Only TIMER0 gives alarms
    // (hardware_alarm_claim_unused() with PICO_DEFAULT_TIMER 0).
    int8_t timerOfAlarm[NUM_ALARMS] = {-1, -1, -1, -1};

    // Hardware alarms by register (TIMER0): no SDK functions in flash and no spin lock in the interrupt path

    // Program an alarm to targetUs. A time already reached raises its interrupt at once.
    // Returns true in this case.
    bool TIMER_RAM_FUNC(armAlarm)(const int alarmNum, const uint32_t targetUs)
    {
        const uint32_t mask = 1u << alarmNum;
        timer_hw->intr = mask;                // clear an old alarm event
        timer_hw->alarm[alarmNum] = targetUs; // writing arms the alarm
        if (static_cast<int32_t>(targetUs - nowUs()) > 0 || !(timer_hw->armed & mask))
        {
            return false;
        }
        // The time passed while programming: the alarm would fire only after the 32 bit wrap
        timer_hw->armed = mask;
        hw_set_bits(&timer_hw->intf, mask);
        return true;
    }

    void TIMER_RAM_FUNC(cancelAlarm)(const int alarmNum)
    {
        const uint32_t mask = 1u << alarmNum;
        timer_hw->armed = mask;
        hw_clear_bits(&timer_hw->intf, mask);
        timer_hw->intr = mask;
    }

    // Raise the interrupt of an alarm now (the interrupt handlers check what is due)
    void TIMER_RAM_FUNC(forceAlarm)(const int alarmNum)
    {
        hw_set_bits(&timer_hw->intf, 1u << alarmNum);
    }

    void TIMER_RAM_FUNC(acknowledgeAlarm)(const int alarmNum)
    {
        const uint32_t mask = 1u << alarmNum;
        hw_clear_bits(&timer_hw->intf, mask);
        timer_hw->intr = mask;
    }

    // Counter cycle of a running 16 bit timer (number of wraps since startUs)
    inline uint32_t counterCycle(const TimerState& st, const uint32_t now)
    {
        return (now - st.startUs) >> 16;
    }

    // Timer value at the time atUs (not before startUs)
    inline uint32_t valueAt(const uint8_t timerNum, const uint32_t atUs)
    {
        return (atUs - timers[timerNum].startUs) & timerMask(timerNum);
    }

    // The counter starts a new cycle (RESET, value(), restart()): all match channels match again.
    void rearmMatches(TimerState& st)
    {
        for (int ch = 0; ch < MatchChannels; ++ch)
        {
            st.matchFired[ch] = false;
            if (st.deadlineState[ch] == DeadlineState::Fired)
            {
                st.deadlineState[ch] = DeadlineState::Register;
            }
        }
    }

    // The counter starts a new cycle at changeUs (RESET, value(), restart()): keep the old start for the
    // capture of an edge before (captureValueAt())
    void TIMER_RAM_FUNC(noteCycleChange)(TimerState& st, const uint32_t changeUs)
    {
        st.prevStartUs = st.startUs;
        st.cycleChangeUs = changeUs;
    }

} // namespace

namespace timer_emulation
{
    void TIMER_RAM_FUNC(callIrqHandler)(const uint8_t timerNum)
    {
        void (*handler)() = nullptr;
        switch (timerNum)
        {
            case TIMER16_0:
                handler = TIMER16_0_IRQHandler;
                break;
            case TIMER16_1:
                handler = TIMER16_1_IRQHandler;
                break;
            case TIMER32_0:
                handler = TIMER32_0_IRQHandler;
                break;
            case TIMER32_1:
                handler = TIMER32_1_IRQHandler;
                break;
#if SBLIB_BUS_COUNT > 1
            case FIRST_EXTRA_BUS_TIMER:
                handler = TIMER_BUS1_IRQHandler;
                break;
#endif
#if SBLIB_BUS_COUNT > 2
            case FIRST_EXTRA_BUS_TIMER + 1:
                handler = TIMER_BUS2_IRQHandler;
                break;
#endif
            default:
                break;
        }
        if (handler)
        {
            handler();
        }
    }

    bool TIMER_RAM_FUNC(matchActive)(const uint8_t timerNum, const int ch)
    {
        const TimerState& st = timers[timerNum];
        if (st.deadlineState[ch] != DeadlineState::Register)
        {
            return st.deadlineState[ch] == DeadlineState::Pending;
        }
        // Sentinels of the bus (bus.cpp), only on the bus timer: MAT0 >= 0xffff and MAT2 >= 0xfffe are off
        if (hasBusPins(timerNum) && ((ch == PwmEndChannel && st.matchValue[ch] >= 0xfffeu) ||
                                     (ch == PwmStartChannel && st.matchValue[ch] >= 0xffffu)))
        {
            return false;
        }
        // A fired match of a 32 bit timer waits for match(), value(), restart() or a RESET
        return !(st.matchFired[ch] && timerNum >= TIMER32_0);
    }

} // namespace timer_emulation

namespace
{
    // Register match armed: not fired in the current counter cycle
    bool TIMER_RAM_FUNC(matchArmed)(const uint8_t timerNum, const int ch, const uint32_t now)
    {
        const TimerState& st = timers[timerNum];
        return !st.matchFired[ch] || (timerNum < TIMER32_0 && counterCycle(st, now) != st.firedCycle[ch]);
    }

    bool TIMER_RAM_FUNC(matchDue)(const uint8_t timerNum, const int ch, const int64_t pos, const uint32_t now)
    {
        const TimerState& st = timers[timerNum];
        if (st.deadlineState[ch] == DeadlineState::Pending)
        {
            return static_cast<int32_t>(now - st.deadlineUs[ch]) >= 0;
        }
        return matchArmed(timerNum, ch, now) && pos >= static_cast<int64_t>(st.matchValue[ch]);
    }

    uint32_t TIMER_RAM_FUNC(matchDelay)(const uint8_t timerNum, const int ch, const int64_t pos, const uint32_t now)
    {
        const TimerState& st = timers[timerNum];
        if (st.deadlineState[ch] == DeadlineState::Pending)
        {
            const int32_t remaining = static_cast<int32_t>(st.deadlineUs[ch] - now);
            uint32_t delay = 1u;
            if (remaining > 0)
            {
                delay = static_cast<uint32_t>(remaining);
            }
            return delay;
        }
        const int64_t mv = st.matchValue[ch];
        if (matchArmed(timerNum, ch, now))
        {
            uint32_t delay = 1u;
            if (mv > pos)
            {
                delay = static_cast<uint32_t>(mv - pos);
            }
            return delay;
        }
        // Fired in this cycle (16 bit): next match when the counter reaches the value after the wrap
        return static_cast<uint32_t>(static_cast<int64_t>(timerMask(timerNum)) + 1 - pos + mv);
    }

    void TIMER_RAM_FUNC(endPulse)(const uint8_t timerNum)
    {
        TimerState& st = timers[timerNum];
        st.pulseEndPending = false;
        st.matchLevel[PwmStartChannel] = false;
    }

} // namespace

namespace timer_emulation
{
    // Time of the next match event of a channel: due (passed) or in the future
    uint32_t TIMER_RAM_FUNC(matchEventUs)(const uint8_t timerNum, const int ch, const int64_t pos, const uint32_t now)
    {
        const TimerState& st = timers[timerNum];
        if (st.deadlineState[ch] == DeadlineState::Pending)
        {
            return st.deadlineUs[ch];
        }
        if (matchArmed(timerNum, ch, now) && pos >= static_cast<int64_t>(st.matchValue[ch]))
        {
            return now - static_cast<uint32_t>(pos - static_cast<int64_t>(st.matchValue[ch]));
        }
        return now + matchDelay(timerNum, ch, pos, now);
    }

    /**
     * Bus PWM by PIO: end of a pulse that starts at riseUs, from the end given by MAT2 (event + 1 with RESET).
     * As on the LPC11xx the output falls with the counter reset by MAT2, also if the pulse is then shorter
     * than its nominal width: bus.cpp syncs its start bit to a foreign edge captured just before it
     * (match(time, captureTime + 34)), the pulse ends 35 us after the foreign edge. No minimum width: the
     * state machine starts a pulse at its planned time, not late by interrupt latency.
     * An end at or before the start ends the pulse one microsecond after it, as MR2 = MR0 on the LPC11xx
     * (HIGH at MR0, LOW with the reset one tick later).
     */
    uint32_t TIMER_RAM_FUNC(pioBusPulseEnd)(const uint32_t riseUs, const uint32_t nominalEndUs)
    {
        uint32_t end = nominalEndUs;
        if (static_cast<int32_t>(nominalEndUs - riseUs) <= 0)
        {
            end = riseUs + 1;
        }
        return end;
    }

    /**
     * Next edge of the bus PWM output (PIN_EIB_TX): the end of the running pulse, or the start of
     * the next one (MAT0). Same rules as alarmCallback(): the pulse ends one microsecond after the
     * MAT2 event with RESET (pioBusPulseEnd()).
     * @param edgeUs  time of the edge
     * @param alarmUs nominal time of the edge: the pulse end without pioBusPulseEnd() (MAT2 event + 1)
     * @return false if no edge is scheduled
     */
    bool TIMER_RAM_FUNC(nextPwmEdge)(const uint8_t timerNum, const uint32_t now, uint32_t& edgeUs, uint32_t& alarmUs,
                                     bool& rising)
    {
        const TimerState& st = timers[timerNum];
        if (!hasBusPins(timerNum))
        {
            return false;
        }

        if (st.matchLevel[PwmStartChannel])
        {
            rising = false;
            if (st.pulseEndPending)
            {
                edgeUs = alarmUs = st.pulseEndUs;
                return true;
            }
            if (!st.running || !(st.matchModeValue[PwmEndChannel] & MatchActions) ||
                !matchActive(timerNum, PwmEndChannel))
            {
                return false;
            }
            const int64_t pos = counterPos(timerNum, now);
            const bool withReset = (st.matchModeValue[PwmEndChannel] & RESET) != 0;
            // with RESET the pulse ends one microsecond after the MAT2 event
            const uint32_t nominalEndUs =
                    matchEventUs(timerNum, PwmEndChannel, pos, now) + static_cast<uint32_t>(withReset);
            alarmUs = nominalEndUs;
            edgeUs = pioBusPulseEnd(st.pulseStartUs, nominalEndUs);
            return true;
        }

        if (st.running && st.pwmEnabled[PwmStartChannel] && matchActive(timerNum, PwmStartChannel))
        {
            rising = true;
            edgeUs = alarmUs = matchEventUs(timerNum, PwmStartChannel, counterPos(timerNum, now), now);
            return true;
        }
        return false;
    }

} // namespace timer_emulation

namespace
{
    // Program the hardware alarm of the timer to the next due match (and the TX edges of the bus timer).
    void TIMER_RAM_FUNC(scheduleNextAlarm)(const uint8_t timerNum)
    {
        TimerState& st = timers[timerNum];
        if (st.alarmNum < 0)
        {
            return;
        }

        const uint32_t irqState = save_and_disable_interrupts();
        cancelAlarm(st.alarmNum);

        const uint32_t now = nowUs();
        uint32_t bestDelta = 0;
        bool found = false;

#if SBLIB_BUS_COUNT > 1
        if (hasBusPins(timerNum) && busTxRunning(timerNum))
        {
            // The match processing takes over the edge of the state machine one microsecond after it
            const uint32_t takeOverUs = busPlanTxEdge(timerNum, now);
#else
        if (hasBusPins(timerNum) && pioTxRunning())
        {
            // The match processing takes over the edge of the state machine one microsecond after it
            const uint32_t takeOverUs = pioPlanTxEdge(timerNum, now);
#endif
            if (takeOverUs > 0)
            {
                found = true;
                bestDelta = takeOverUs;
            }
        }

        if (st.running)
        {
            const int64_t pos = counterPos(timerNum, now);

            for (int ch = 0; ch < MatchChannels; ++ch)
            {
                if (!(st.matchModeValue[ch] & MatchActions) || !matchActive(timerNum, ch))
                {
                    continue;
                }

                const uint32_t delta = matchDelay(timerNum, ch, pos, now);
                if (!found || delta < bestDelta)
                {
                    found = true;
                    bestDelta = delta;
                }
            }
        }

        if (found)
        {
            if (bestDelta == 0)
            {
                bestDelta = 1;
            }
            // If the time already passed, run the interrupt handler as soon as possible
            armAlarm(st.alarmNum, now + bestDelta);
        }

        restore_interrupts(irqState);
    }

    // Bus PWM in one alarm interrupt: the TX edge taken over from the state machine
    struct TxEdgeTakenOver
    {
        bool pulseBefore = false; // a pulse was running when the interrupt started
        bool riseDone = false;    // the state machine switched the pulse start at riseUs
        bool riseLost = false;    // the synchronisation was lost at the pulse start: TX is LOW, no pulse runs
        uint32_t riseUs = 0;
        uint32_t pulseEndedUs = 0; // end of a pulse that ended in this interrupt (a MAT0 event before it falls into it)
    };

    // Result of the match processing of one alarm interrupt
    struct MatchEvents
    {
        bool hadReset = false; // a match with RESET was due
        uint32_t resetEventUs = 0;
        uint32_t resetHoldValue = 0;
        bool firedPulseEnd = false; // MAT2 was due
        uint32_t pulseEndUs = 0;    // end of the pulse by MAT2: the MAT2 event, with RESET one microsecond later
    };

    // Bus PWM: take over the TX edge switched by the state machine. The match processing then finds the match due
    // and only does the bookkeeping.
    void TIMER_RAM_FUNC(takeOverTxEdge)(const uint8_t timerNum, TxEdgeTakenOver& edge)
    {
        edge.pulseBefore = timers[timerNum].matchLevel[PwmStartChannel];
        bool rising = false;
        uint32_t edgeUs = 0;
        bool confirmed = false;
#if SBLIB_BUS_COUNT > 1
        if (!busTxTakeOver(timerNum, rising, edgeUs, confirmed))
        {
            return;
        }
#else
        if (!pioTxTakeOver(rising, edgeUs, confirmed))
        {
            return;
        }
#endif
        if (rising)
        {
            edge.riseDone = true;
            edge.riseLost = !confirmed;
            edge.riseUs = edgeUs;
        }
        else
        {
            edge.pulseEndedUs = edgeUs;
            endPulse(timerNum);
        }
    }

    // Bus PWM: the pulse ends with the counter reset one microsecond after the MAT2 event
    // (MAT2 found due before the edges were planned again, e.g. an alarm interrupt within match(): the state machine
    // switches the end later)
    void TIMER_RAM_FUNC(endPendingPulse)(const uint8_t timerNum, const uint32_t now, TxEdgeTakenOver& edge)
    {
        const TimerState& st = timers[timerNum];
        if (st.pulseEndPending && static_cast<int32_t>(now - st.pulseEndUs) >= 0)
        {
            edge.pulseEndedUs = st.pulseEndUs;
            endPulse(timerNum);
        }
    }

    /**
     * Bus PWM, pulse start: MAT0 is due and the state machine switched its edge.
     * @return true if the match processing takes the pulse start over now (startPulse())
     */
    bool TIMER_RAM_FUNC(pulseStartDue)(const uint8_t timerNum, const int64_t pos, const uint32_t now,
                                       const TxEdgeTakenOver& edge)
    {
        TimerState& st = timers[timerNum];
        bool pwmDue = st.pwmEnabled[PwmStartChannel] && matchActive(timerNum, PwmStartChannel) &&
                      matchDue(timerNum, PwmStartChannel, pos, now);
        // MAT0 re-armed during a running pulse (bus.cpp syncs to a foreign edge captured just before our
        // pulse start): the output is HIGH already, so as on the LPC11xx the match changes nothing. It is
        // consumed and must not start a second pulse at the pulse end.
        if (pwmDue && !edge.riseDone &&
            (st.matchLevel[PwmStartChannel] ||
             (edge.pulseBefore &&
              static_cast<int32_t>(matchEventUs(timerNum, PwmStartChannel, pos, now) - edge.pulseEndedUs) < 0)))
        {
            st.pwmEnabled[PwmStartChannel] = false;
            if (st.deadlineState[PwmStartChannel] == DeadlineState::Pending)
            {
                st.deadlineState[PwmStartChannel] = DeadlineState::Fired;
            }
            pwmDue = false;
        }
        // The state machine switched the pulse start, then bus.cpp re-armed MAT0 within this pulse before this
        // interrupt took the edge over (sync to a foreign edge captured just before our start): as on the
        // LPC11xx the output is HIGH already, the switched edge is the start of this pulse and the match is
        // consumed with it. A MAT0 after the planned pulse end is the next pulse.
#if SBLIB_BUS_COUNT > 1
        if (!pwmDue && edge.riseDone && st.pwmEnabled[PwmStartChannel] && matchActive(timerNum, PwmStartChannel) &&
            static_cast<int32_t>(st.pwmArmedUs - edge.riseUs) >= 0 && busTxEndPlanned(timerNum) &&
            static_cast<int32_t>(matchEventUs(timerNum, PwmStartChannel, pos, now) - busTxFirstPlannedUs(timerNum)) < 0)
        {
            pwmDue = true;
        }
#else
        if (!pwmDue && edge.riseDone && st.pwmEnabled[PwmStartChannel] && matchActive(timerNum, PwmStartChannel) &&
            static_cast<int32_t>(st.pwmArmedUs - edge.riseUs) >= 0 && pioTxEndPlanned() &&
            static_cast<int32_t>(matchEventUs(timerNum, PwmStartChannel, pos, now) - pioTxFirstPlannedUs()) < 0)
        {
            pwmDue = true;
        }
#endif
        if (pwmDue && !edge.riseDone)
        {
            // The state machine switches the pulse start at its planned time (PioTargetLeadUs later if MAT0 came
            // late), the match processing follows when it takes over the edge
            pwmDue = false;
        }
        return pwmDue;
    }

    // Match processing: flags, the time of each due match event, STOP at once; RESET is applied by applyReset()
    void TIMER_RAM_FUNC(processMatches)(const uint8_t timerNum, const int64_t pos, const uint32_t now,
                                        MatchEvents& events)
    {
        TimerState& st = timers[timerNum];
        // The pulse ends with the cycle reset one microsecond after the MAT2 event (with RESET)
        uint32_t endOffset = 1u;
        if (!(st.matchModeValue[PwmEndChannel] & RESET))
        {
            endOffset = 0u;
        }

        for (int ch = 0; ch < MatchChannels; ++ch)
        {
            if (!(st.matchModeValue[ch] & MatchActions) || !matchActive(timerNum, ch))
            {
                continue;
            }
            if (!matchDue(timerNum, ch, pos, now))
            {
                continue;
            }

            // As on the LPC11xx only INTERRUPT sets the flag and calls the handler, RESET and STOP act without it
            if (st.matchModeValue[ch] & INTERRUPT)
            {
                st.flags |= Timer::flagMask(static_cast<TimerMatch>(ch));
            }
            // Time of the match event: the deadline, or when the counter reached the match value
            uint32_t eventUs;
            if (st.deadlineState[ch] == DeadlineState::Pending)
            {
                st.deadlineState[ch] = DeadlineState::Fired;
                eventUs = st.deadlineUs[ch];
            }
            else
            {
                eventUs = now - static_cast<uint32_t>(pos - static_cast<int64_t>(st.matchValue[ch]));
                // No new event until the counter reaches the match value again
                st.matchFired[ch] = true;
                st.firedCycle[ch] = counterCycle(st, now);
            }

            if (ch == PwmEndChannel)
            {
                events.firedPulseEnd = true;
                events.pulseEndUs = eventUs + endOffset;
            }

            if (st.matchModeValue[ch] & RESET)
            {
                if (!events.hadReset || static_cast<int32_t>(eventUs - events.resetEventUs) < 0)
                {
                    events.resetEventUs = eventUs;
                    events.resetHoldValue = valueAt(timerNum, eventUs);
                }
                events.hadReset = true;
            }

            if (st.matchModeValue[ch] & STOP)
            {
                st.stoppedValue = valueAt(timerNum, eventUs);
                st.stoppedCycle = counterCycle(st, now);
                st.running = false;
            }
        }
    }

    // Bus PWM, pulse start: the state machine switched TX HIGH at riseUs. With highNow false the synchronisation was
    // lost at the pulse start (pioTxTakeOver()): TX is LOW, MAT0 is consumed, but no pulse runs.
    void TIMER_RAM_FUNC(startPulse)(TimerState& st, const uint32_t riseUs, const bool highNow)
    {
        // MAT0 is a one-shot pulse start, re-armed by the next match(MAT0, value).
        // The match value is kept as on the LPC11xx: bus.cpp compares the captured echo of
        // our own pulse with timer.match(pwmChannel) to detect collisions. Setting it to 0xffff
        // here would make every own echo look like a collision.
        st.pwmEnabled[PwmStartChannel] = false;
        if (st.deadlineState[PwmStartChannel] == DeadlineState::Pending)
        {
            st.deadlineState[PwmStartChannel] = DeadlineState::Fired;
        }
        st.matchLevel[PwmStartChannel] = highNow;
        st.pulseEndPending = false;
        st.pulseStartUs = riseUs;
    }

    // Bus PWM, pulse end: the MAT2 event ends the running pulse at nominalEndUs (with RESET one microsecond later).
    // The state machine switches the end, planned with the pulse start or after it (pioPlanTxEdge()).
    void TIMER_RAM_FUNC(endPulseAtMatch)(const uint8_t timerNum, const uint32_t nominalEndUs)
    {
        TimerState& st = timers[timerNum];
        // The state machine started the pulse in time: it ends at the MAT2 event as on the LPC11xx
        st.pulseEndPending = true;
        st.pulseEndUs = pioBusPulseEnd(st.pulseStartUs, nominalEndUs);
    }

    // RESET as on the LPC11xx: the timer holds the match value until the next microsecond,
    // then it is 0. A RESET cycle has match value + 1 microseconds.
    void TIMER_RAM_FUNC(applyReset)(TimerState& st, const MatchEvents& events)
    {
        if (st.running)
        {
            noteCycleChange(st, events.resetEventUs + 1);
            st.startUs = events.resetEventUs + 1;
            st.holdValue = events.resetHoldValue;
            st.holdActive = true;
        }
        else
        {
            st.stoppedValue = 0; // RESET and STOP: stopped at 0
        }
        rearmMatches(st);
    }

    // Hardware alarm interrupt: process the due matches of the timer. The bus PWM (MAT0 starts the pulse, MAT2
    // ends it) only on the bus timer.
    void TIMER_RAM_FUNC(alarmCallback)(const uint alarmNum)
    {
        const int8_t timerNumOfAlarm = timerOfAlarm[alarmNum];
        if (timerNumOfAlarm < 0)
        {
            return;
        }

        const uint8_t timerNum = static_cast<uint8_t>(timerNumOfAlarm);
        TimerState& st = timers[timerNum];
        const bool busPwm = hasBusPins(timerNum);

        TxEdgeTakenOver edge;
        if (busPwm)
        {
            takeOverTxEdge(timerNum, edge);
        }
        const uint32_t now = nowUs();
        if (busPwm)
        {
            endPendingPulse(timerNum, now, edge);
        }

        if (st.running)
        {
            const int64_t pos = counterPos(timerNum, now);
            bool pwmDue = false;
            if (busPwm)
            {
                pwmDue = pulseStartDue(timerNum, pos, now, edge);
            }

            MatchEvents events;
            processMatches(timerNum, pos, now, events);

            if (pwmDue)
            {
                startPulse(st, edge.riseUs, !edge.riseLost);
            }
            if (events.firedPulseEnd && st.matchLevel[PwmStartChannel])
            {
                endPulseAtMatch(timerNum, events.pulseEndUs);
            }
            if (events.hadReset)
            {
                applyReset(st, events);
            }
        }

        if (st.irqEnabled && st.flags)
        {
            callIrqHandler(timerNum);
        }

        scheduleNextAlarm(timerNum);
    }

    // Alarm interrupt of a timer, directly from the vector table (no SDK alarm handler in flash)
    void TIMER_RAM_FUNC(alarmIrq)()
    {
        const uint alarmNum = TIMER_ALARM_NUM_FROM_IRQ(__get_current_exception() - VTABLE_FIRST_IRQ);
        acknowledgeAlarm(static_cast<int>(alarmNum));
        alarmCallback(alarmNum);
    }

    // Claim a hardware alarm and route its interrupt to handler
    int claimAlarm(const irq_handler_t handler)
    {
        const int alarmNum = hardware_alarm_claim_unused(true);
        const uint irqNum = hardware_alarm_get_irq_num(static_cast<uint>(alarmNum));
        cancelAlarm(alarmNum);
        irq_set_exclusive_handler(irqNum, handler);
        hw_set_bits(&timer_hw->inte, 1u << alarmNum);
        irq_set_enabled(irqNum, true);
        return alarmNum;
    }

    void releaseAlarm(const int alarmNum, const irq_handler_t handler)
    {
        const uint irqNum = hardware_alarm_get_irq_num(static_cast<uint>(alarmNum));
        cancelAlarm(alarmNum);
        hw_clear_bits(&timer_hw->inte, 1u << alarmNum);
        irq_set_enabled(irqNum, false);
        irq_remove_handler(irqNum, handler);
        hardware_alarm_unclaim(static_cast<uint>(alarmNum));
    }

    // Capture CAP0 of the bus timer with FALLING_EDGE: the RX edges detected before are not captured
    void discardEdgesBeforeCapture(const uint8_t timerNum)
    {
        if (!hasBusPins(timerNum))
        {
            return;
        }

        const TimerState& st = timers[timerNum];
        const bool captureOn = st.initialized && (st.captureModeValue[CAP0] & FALLING_EDGE);
        if (captureOn)
        {
#if SBLIB_BUS_COUNT > 1
            busRxDiscardEdges(timerNum); // a pending DMA interrupt of an old edge finds no new edge time
#else
            pioRxDiscardEdges(); // a pending DMA interrupt of an old edge finds no new edge time
#endif
        }
    }

    void applyPriority(const uint8_t timerNum)
    {
        const TimerState& st = timers[timerNum];
        // Hardware priority as setInterruptPriority(): highest 0x00, high 0x40, medium 0x80, low 0xc0
        const uint8_t priority = static_cast<uint8_t>(static_cast<uint8_t>(st.priority) << 6);
        if (hasBusPins(timerNum))
        {
            // The state machine switches TX independent of the interrupts, like the PWM hardware of the LPC11xx.
            // Alarm and capture (DMA) interrupt with the priority of the timer: the capture interrupt must not
            // interrupt the match interrupt and vice versa.
#if SBLIB_BUS_COUNT > 1
            irq_set_priority(busRxDmaIrq(timerNum), priority);
#else
            irq_set_priority(RxDmaIrq, priority);
#endif
        }
        if (st.alarmNum >= 0)
        {
            irq_set_priority(hardware_alarm_get_irq_num(static_cast<uint>(st.alarmNum)), priority);
        }
    }

    // Atomic read-modify-write of the flags (also changed in interrupts)
    void modifyFlags(const uint8_t timerNum, const uint32_t clearMask)
    {
        const uint32_t irqState = save_and_disable_interrupts();
        timers[timerNum].flags &= ~clearMask;
        restore_interrupts(irqState);
    }

} // namespace

Timer::Timer(const uint8_t aTimerNum) :
    timerNum(aTimerNum)
{}

void Timer::begin() const
{
    TimerState& st = timers[timerNum];
    if (st.initialized)
    {
        return;
    }

    // No alarm is armed yet, applyPriority() below comes before the first alarm interrupt
    st.alarmNum = claimAlarm(alarmIrq);
    timerOfAlarm[st.alarmNum] = static_cast<int8_t>(timerNum);

    st.startUs = nowUs();
    st.stoppedValue = 0;
    st.initialized = true;

    if (hasBusPins(timerNum))
    {
#if SBLIB_BUS_COUNT > 1
        busPinsBegin(timerNum);
#else
        // SIO output latch LOW (no pulse) for the time the pin is not driven by the state machine. The direction
        // is set by pinMode(PIN_EIB_TX, OUTPUT_MATCH).
        gpio_put(PIN_EIB_TX, false);
        pioTxBegin();
        pioRxBegin();
#endif
    }

    applyPriority(timerNum);
}

void Timer::end() const
{
    TimerState& st = timers[timerNum];
    if (!st.initialized)
    {
        return;
    }

    st.running = false;
    st.irqEnabled = false;
    st.initialized = false;
    st.pulseEndPending = false;

    releaseAlarm(st.alarmNum, alarmIrq);
    timerOfAlarm[st.alarmNum] = -1;
    st.alarmNum = -1;

    if (hasBusPins(timerNum))
    {
#if SBLIB_BUS_COUNT > 1
        busPinsEnd(timerNum);
#else
        pioTxEnd();
        pioRxEnd();
        gpio_put(PIN_EIB_TX, false);
#endif
    }
}

void Timer::prescaler(const unsigned int factor) const
{
    // The timer always counts microseconds: only the prescaler for 1 MHz (TIMER_PRESCALER of the bus) is possible
    if (factor != SystemCoreClock / 1000000 - 1)
    {
        fatalError();
    }
    timers[timerNum].prescaler = factor;
}

unsigned int Timer::prescaler() const
{
    return timers[timerNum].prescaler;
}

void Timer::start() const
{
    TimerState& st = timers[timerNum];
    if (!st.running)
    {
        st.startUs = nowUs() - st.stoppedValue;
        st.holdActive = false;
        // keep "fired in this counter cycle" relative to the new start
        for (int ch = 0; ch < MatchChannels; ++ch)
        {
            st.firedCycle[ch] -= st.stoppedCycle;
        }
        st.running = true;
    }
    scheduleNextAlarm(timerNum);
}

void Timer::stop() const
{
    TimerState& st = timers[timerNum];
    if (st.running)
    {
        const uint32_t now = nowUs();
        st.stoppedValue = currentValue(timerNum, now);
        st.stoppedCycle = counterCycle(st, now);
        st.running = false;
    }
    scheduleNextAlarm(timerNum);
}

void Timer::restart() const
{
    TimerState& st = timers[timerNum];
    noteCycleChange(st, nowUs());
    st.stoppedValue = 0;
    st.startUs = nowUs();
    st.holdActive = false;
    st.running = true;
    rearmMatches(st);
    scheduleNextAlarm(timerNum);
}

void Timer::reset() const
{
    value(0);
}

unsigned int Timer::value() const
{
    return currentValue(timerNum, nowUs());
}

void Timer::value(const unsigned int val) const
{
    TimerState& st = timers[timerNum];
    noteCycleChange(st, nowUs());
    st.stoppedValue = val & timerMask(timerNum);
    st.startUs = nowUs() - st.stoppedValue;
    st.holdActive = false;
    st.stoppedCycle = 0;
    rearmMatches(st);
    scheduleNextAlarm(timerNum);
}

void Timer::interrupts() const
{
    TimerState& st = timers[timerNum];
    st.irqEnabled = true;
    scheduleNextAlarm(timerNum);

    // Flags set while the interrupt was disabled: interrupt now, like a pending NVIC interrupt
    if (st.flags && st.alarmNum >= 0)
    {
        forceAlarm(st.alarmNum);
    }
}

void Timer::noInterrupts() const
{
    timers[timerNum].irqEnabled = false;
}

void Timer::clearPendingInterrupt() const
{
    // The emulation has no interrupt pending of its own: interrupts() interrupts for the flags set meanwhile
    modifyFlags(timerNum, 0xffffffffu);
}

int Timer::flags() const
{
    return static_cast<int>(timers[timerNum].flags);
}

void Timer::resetFlags() const
{
    modifyFlags(timerNum, 0xffffffffu);
}

void Timer::resetFlag(const TimerMatch match) const
{
    modifyFlags(timerNum, flagMask(match));
}

void Timer::resetFlag(const TimerCapture capture) const
{
    modifyFlags(timerNum, flagMask(capture));
}

bool Timer::flag(const TimerMatch match) const
{
    return (timers[timerNum].flags & flagMask(match)) != 0;
}

bool Timer::flag(const TimerCapture capture) const
{
    return (timers[timerNum].flags & flagMask(capture)) != 0;
}

void Timer::matchMode(const int channel, const int mode) const
{
    // As on the LPC11xx the pin action goes to matchModePinConfig(), which accepts none (fatalError())
    constexpr int MatchPinActions = CLEAR | SET | TOGGLE;
    matchModePinConfig(channel, mode & MatchPinActions);

    timers[timerNum].matchModeValue[channel] = mode;
    scheduleNextAlarm(timerNum);
}

int Timer::matchMode(const int channel) const
{
    return timers[timerNum].matchModeValue[channel];
}

void Timer::match(const int channel, const unsigned int value) const
{
    TimerState& st = timers[timerNum];
    st.matchValue[channel] = value;
    st.deadlineState[channel] = DeadlineState::Register;
    st.matchFired[channel] = false;

    // Bus PWM: MAT0 (pulse start) is one-shot after a fire; every new match(MAT0, value) re-arms it,
    // 0xffff keeps it off. The other timers have no PWM.
    if (channel == PwmStartChannel && hasBusPins(timerNum))
    {
        st.pwmEnabled[channel] = value < 0xffffu;
        st.pwmArmedUs = nowUs();
    }

    scheduleNextAlarm(timerNum);
}

unsigned int Timer::match(const int channel) const
{
    return timers[timerNum].matchValue[channel];
}

void Timer::captureMode(const int channel, const int mode) const
{
    // Capture is emulated only for the bus: falling edges on CAP0 of the bus timer (PIN_EIB_RX). DISABLE and INTERRUPT
    // without an edge are accepted on every channel: without an edge the LPC11xx captures nothing and raises no
    // interrupt either.
    const bool busCapture = hasBusPins(timerNum) && channel == CAP0;
    if ((mode & RISING_EDGE) || ((mode & FALLING_EDGE) && !busCapture))
    {
        fatalError();
    }
    timers[timerNum].captureModeValue[channel] = mode;
    if (channel == CAP0)
    {
        discardEdgesBeforeCapture(timerNum);
    }
}

int Timer::captureMode(const int channel) const
{
    return timers[timerNum].captureModeValue[channel];
}

unsigned int Timer::capture(const int channel) const
{
    return timers[timerNum].captureValue[channel];
}

#ifdef SBLIB_BUS_MONITOR
uint32_t Timer::captureTimeUs(const int channel) const
{
    return timers[timerNum].captureTimeUs[channel];
}
#endif

void Timer::pwmEnable(const int channel) const
{
    // PWM is emulated only for the bus: MAT0 of the bus timer starts the pulse on PIN_EIB_TX
    if (!hasBusPins(timerNum) || channel != PwmStartChannel)
    {
        fatalError();
    }
    timers[timerNum].pwmEnabled[channel] = true;
    scheduleNextAlarm(timerNum);
}

void Timer::pwmDisable(const int channel) const
{
    timers[timerNum].pwmEnabled[channel] = false;
    scheduleNextAlarm(timerNum);
}

void Timer::counterMode(const int mode, const int clearMode) const
{
    // Counter mode (counting edges) and clearing by a capture input are not emulated, only the default DISABLE
    if (mode != DISABLE || clearMode != DISABLE)
    {
        fatalError();
    }
}

void Timer::matchModePinConfig([[maybe_unused]] const int channel, const int mode) const
{
    // Match pin actions are emulated only for the bus PWM (pwmEnable() of timer16_1), only the default DISABLE
    if (mode != DISABLE)
    {
        fatalError();
    }
}

bool Timer::getMatchChannelLevel(const int channel) const
{
    return timers[timerNum].matchLevel[channel];
}

void Timer::setIRQPriority(const InterruptPriority newPriority) const
{
    // Also called before begin() (bus.cpp); then the priority is applied in begin()
    timers[timerNum].priority = newPriority;
    applyPriority(timerNum);
}

