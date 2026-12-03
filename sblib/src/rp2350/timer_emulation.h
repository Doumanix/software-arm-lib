/*
 *  timer_emulation.h - Internal interface of the RP2350 emulation of the LPC11xx timers (Timer class):
 *                      the state of the timers and the functions shared by the timer emulation (timer.cpp)
 *                      and the KNX bus by PIO (timer_pio_tx.cpp: TX pulses, timer_pio_rx.cpp: RX edges).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_SRC_RP2350_TIMER_EMULATION_H_
#define SBLIB_SRC_RP2350_TIMER_EMULATION_H_

#include "sblib/timer.h"

#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/timer.h>

// Time critical interrupt code runs from RAM (no flash cache misses); host simulation: normal code
#if defined(__not_in_flash_func)
#   define TIMER_RAM_FUNC(name) __not_in_flash_func(name)
#else
#   define TIMER_RAM_FUNC(name) name
#endif

namespace timer_emulation
{
    constexpr int TimerCount = 4;
    constexpr int MatchChannels = 4;
    constexpr int CaptureChannels = 2;
    constexpr int PwmStartChannel = TIMER_MATCH_MAT0; // bus PWM: pulse start (TX HIGH)
    constexpr int PwmEndChannel = TIMER_MATCH_MAT2;   // bus PWM: pulse end (TX LOW)
    constexpr int MatchActions = INTERRUPT | RESET | STOP | CLEAR | SET | TOGGLE;

    // Match deadline: register value (compared with the timer value) or absolute time
    enum class DeadlineState : uint8_t
    {
        Register,
        Pending,
        Fired
    };

    struct TimerState
    {
        bool initialized = false;
        bool running = false;
        bool irqEnabled = false;
        int alarmNum = -1;
        InterruptPriority priority = InterruptPriority::medium;

        uint32_t prescaler = 0;
        uint32_t startUs = 0;      // system time at timer value 0
        uint32_t stoppedValue = 0; // timer value while stopped
        uint32_t stoppedCycle = 0; // counter cycle (16 bit wraps) when stopped
        bool holdActive = false;   // after a RESET: the microsecond before startUs reads holdValue
        uint32_t holdValue = 0;    // match value of the RESET (the LPC11xx holds it for one tick)

        uint32_t matchValue[MatchChannels] = {0xffff, 0xffff, 0xffff, 0xffff};
        int matchModeValue[MatchChannels] = {};
        uint32_t deadlineUs[MatchChannels] = {};
        DeadlineState deadlineState[MatchChannels] = {};
        bool matchFired[MatchChannels] = {}; // register match fired in counter cycle firedCycle
        uint32_t firedCycle[MatchChannels] = {};
        bool pwmEnabled[MatchChannels] = {};
        bool matchLevel[MatchChannels] = {};
        bool pulseEndPending = false; // bus PWM: pulse ends at the counter reset after the MAT2 event
        uint32_t pulseEndUs = 0;
        uint32_t pulseStartUs = 0; // bus PWM: actual start of the pulse (TX HIGH)
        uint32_t pulseWidthUs = 0; // bus PWM: nominal width MAT2 + 1 - MAT0

        uint32_t captureValue[CaptureChannels] = {};
        int captureModeValue[CaptureChannels] = {};
        // Last restart of the counter (RESET, value(), restart()): capture of an edge before it
        uint32_t cycleChangeUs = 0; // system time from which startUs is valid
        uint32_t prevStartUs = 0;   // startUs before
        uint32_t pwmArmedUs = 0;    // system time of the last match(MAT0, value)

        volatile uint32_t flags = 0;
    };

    // The timers, index TIMER16_0 ... TIMER32_1
    extern TimerState timers[TimerCount];

    // KNX bus by PIO: PIO0, because digital_pin.cpp gives PIN_EIB_TX the function of PIO0
    PIO const BusPio = pio0;
    constexpr uint RxDmaIrq = DMA_IRQ_0;

    inline uint32_t nowUs()
    {
        return timer_hw->timerawl;
    }

    inline uint32_t timerMask(const uint8_t timerNum)
    {
        uint32_t mask = 0xffffu;
        if (timerNum >= TIMER32_0)
        {
            mask = 0xffffffffu;
        }
        return mask;
    }

    /**
     * Position of the counter: the timer value, or -1 in the microsecond after a RESET event
     * (the timer still reads the match value, the next tick is 0).
     */
    inline int64_t counterPos(const uint8_t timerNum, const uint32_t now)
    {
        const TimerState& st = timers[timerNum];
        if (!st.running)
        {
            return st.stoppedValue;
        }
        const uint32_t elapsed = now - st.startUs;
        if (st.holdActive && elapsed == 0xffffffffu)
        {
            return -1;
        }
        return elapsed & timerMask(timerNum);
    }

    inline uint32_t currentValue(const uint8_t timerNum, const uint32_t now)
    {
        const int64_t pos = counterPos(timerNum, now);
        if (pos >= 0)
        {
            return static_cast<uint32_t>(pos);
        }
        return timers[timerNum].holdValue;
    }

    inline bool hasBusPins(const uint8_t timerNum)
    {
        return timerNum == TIMER16_1;
    }

    // Timer emulation (timer.cpp)
    void callIrqHandler(uint8_t timerNum);
    bool matchActive(uint8_t timerNum, int ch);
    uint32_t matchEventUs(uint8_t timerNum, int ch, int64_t pos, uint32_t now);
    uint32_t pioBusPulseEnd(uint32_t riseUs, uint32_t nominalEndUs);
    bool nextPwmEdge(uint8_t timerNum, uint32_t now, uint32_t& edgeUs, uint32_t& alarmUs, bool& rising);

    // TX pulses of the bus timer by PIO (timer_pio_tx.cpp)
    void pioTxBegin();
    void pioTxEnd();
    bool pioTxRunning();
    uint32_t pioPlanTxEdge(uint8_t timerNum, uint32_t now);
    bool pioTxTakeOver(bool& rising, uint32_t& edgeUs);
    bool pioTxEndPlanned();
    uint32_t pioTxFirstPlannedUs();

    // RX edges (capture CAP0 of the bus timer) by PIO and DMA (timer_pio_rx.cpp)
    void pioRxBegin();
    void pioRxEnd();
    void pioRxDiscardEdges();

} // namespace timer_emulation

#endif /* SBLIB_SRC_RP2350_TIMER_EMULATION_H_ */
