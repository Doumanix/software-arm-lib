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

#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "sblib/timer.h"

#include <hardware/gpio.h>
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
    // Bus 0 and the further buses (CMake option SBLIB_BUS_COUNT, the define comes only with more than one bus)
#if SBLIB_BUS_COUNT > 1
    constexpr int BUS_COUNT = SBLIB_BUS_COUNT;
#else
    constexpr int BUS_COUNT = 1;
#endif
    // The timers of the further buses follow TIMER32_1 (TIMER_BUS1 ... in sblib/extra_bus.h, bus_extra.cpp)
    constexpr int FIRST_EXTRA_BUS_TIMER = TIMER32_1 + 1;
    constexpr int TimerCount = FIRST_EXTRA_BUS_TIMER + BUS_COUNT - 1;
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

        uint32_t captureValue[CaptureChannels] = {};
#ifdef SBLIB_BUS_MONITOR
        uint32_t captureTimeUs[CaptureChannels] = {}; // system time of the edge of the last capture
#endif
        int captureModeValue[CaptureChannels] = {};
        // Last restart of the counter (RESET, value(), restart()): capture of an edge before it
        uint32_t cycleChangeUs = 0; // system time from which startUs is valid
        uint32_t prevStartUs = 0;   // startUs before
        uint32_t pwmArmedUs = 0;    // system time of the last match(MAT0, value)

        volatile uint32_t flags = 0;
    };

    // The timers, index TIMER16_0 ... TIMER32_1
    extern TimerState timers[TimerCount];

    // Bus 0 by PIO: PIO0, because digital_pin.cpp gives PIN_EIB_TX the function of PIO0. The DMA interrupt of the
    // RX edges of all buses (timer_pio_rx.cpp): DMA_IRQ_1 stays free for the application.
    PIO const BusPio = pio0;
    constexpr uint RxDmaIrq = DMA_IRQ_0;

    // The bus coupler of bus 0 gives PIN_EIB_RX inverted (PIN_EIB_RX_INVERTED of the board header; not defined or 0:
    // the polarity of the LPC11xx)
#if defined(PIN_EIB_RX_INVERTED) && PIN_EIB_RX_INVERTED
    constexpr bool BUS0_RX_INVERTED = true;
#else
    constexpr bool BUS0_RX_INVERTED = false;
#endif

    /**
     * TX by a state machine with its own copy of the system time (timer_pio_tx.cpp): X = -TIMERAWL, decremented once
     * per microsecond (TxCyclesPerUs cycles at clk_sys / divider). ISR holds the time of the next edge, OSR the one
     * after it (encoded -t, 0 = none): a pulse start with its end. When X reaches ISR, the state machine toggles
     * the TX pin of its bus, pushes -t as confirmation and continues with OSR. The emulation gives it pairs of edge
     * times.
     */
    struct PioTxEdge
    {
        uint32_t edgeUs = 0;   // time of the edge
        uint32_t wantedUs = 0; // time the emulation wanted (edgeUs is later for a late target)
        bool rising = false;
    };

    struct PioTx
    {
        int sm = -1;
        int programOffset = -1;
        bool ownProgram = false; // the bus loaded the program into its PIO block
        PioTxEdge planned[2]; // edges given to the state machine, in time order
        uint8_t plannedCount = 0;
        bool high = false; // TX level of the state machine after the last edge taken over
    };

    constexpr uint32_t TxCyclesPerUs = 10;
    // An edge time must be this far ahead: the state machine reads its TX FIFO once per microsecond
    constexpr int32_t PioTargetLeadUs = 3;
    // Wait this long for room for a pair in the TX FIFO (4 words). The state machine takes a pair in every
    // microsecond without an edge (wait: mov y, status) and none in a microsecond with an edge; a pulse start and
    // its end can follow in the next two microseconds, so a pair is taken at the latest in the third microsecond
    // of the state machine after the current one, in its 8th cycle. The microseconds of the state machine start a
    // little after the ticks of TIMERAWL, so the CPU may read the 4th tick then. The wait ends with the 5th tick.
    constexpr int32_t PioSendWaitUs = 5;

    // TX program (buildTxProgram() in timer_pio_tx.cpp)
    constexpr uint TxProgramLength = 17;
    constexpr uint TxProgramStart = 4; // loop, the wrap target
    constexpr uint TxProgramWrap = 12; // tick, the end of the loop
    extern uint16_t txProgramInstructions[TxProgramLength];

    /**
     * RX by PIO and DMA (timer_pio_rx.cpp): the state machine pushes one word per falling edge of the RX pin of its
     * bus. DMA channel drainChannel takes it from the RX FIFO and triggers stampChannel, which copies TIMERAWL to
     * edgeUs and triggers drainChannel again. The end of stampChannel raises RxDmaIrq.
     */
    struct PioRx
    {
        int sm = -1;
        int programOffset = -1;
        bool ownProgram = false; // the bus loaded the program into its PIO block
        int drainChannel = -1;
        int stampChannel = -1;
        uint32_t drainSink = 0;       // the words of the RX FIFO (not used)
        volatile uint32_t edgeUs = 0; // system time of the last falling edge, written by DMA
        bool hasEdge = false;         // lastEdgeUs is valid
        uint32_t lastEdgeUs = 0;      // the last edge time processed
    };

    // RX program: one word into the RX FIFO per falling edge of the input pin (buildRxProgram() in timer_pio_rx.cpp)
    constexpr uint RxProgramLength = 3;
    extern uint16_t rxProgramInstructions[RxProgramLength];

    /**
     * A KNX bus of the device: bus 0 (timer16_1 with PIN_EIB_RX and PIN_EIB_TX in BusPio) or a further bus (the
     * ExtraBusTimer of sblib/extra_bus.h with the pins and the PIO block of its line). The TX and RX functions below
     * take it as parameter. The state machines of all buses run the same two programs, which are independent of the
     * pins (the pins come from the configuration of the state machine), loaded once per PIO block.
     */
    struct BusLine
    {
        PIO pio = nullptr; // nullptr: a further bus without ExtraBusTimer
        uint32_t rxGpio = 0;
        uint32_t txGpio = 0;
        PioTx tx;
        PioRx rx;
#if SBLIB_BUS_COUNT > 1
        bool rxInverted = false; // a further bus: its bus coupler gives the RX pin inverted (ExtraBusTimer)
#endif
    };

    // The buses: index 0 is bus 0, index n the further bus n
    extern BusLine busLines[BUS_COUNT];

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
        return timerNum == TIMER16_1 || (BUS_COUNT > 1 && timerNum >= FIRST_EXTRA_BUS_TIMER);
    }

    // The bus of a bus timer (hasBusPins())
    inline BusLine& busOf(const uint8_t timerNum)
    {
        if (BUS_COUNT > 1 && timerNum != TIMER16_1)
        {
            return busLines[timerNum - FIRST_EXTRA_BUS_TIMER + 1];
        }
        return busLines[0];
    }

    // The timer of the bus busLines[index] (the inverse of busOf()): a constant for bus 0 with one bus
    inline uint8_t timerOfBus(const int index)
    {
        if (BUS_COUNT > 1 && index > 0)
        {
            return static_cast<uint8_t>(FIRST_EXTRA_BUS_TIMER + index - 1);
        }
        return TIMER16_1;
    }

    // Timer emulation (timer.cpp)
    void callIrqHandler(uint8_t timerNum);
    bool matchActive(uint8_t timerNum, int ch);
    uint32_t matchEventUs(uint8_t timerNum, int ch, int64_t pos, uint32_t now);
    uint32_t pioBusPulseEnd(uint32_t riseUs, uint32_t nominalEndUs);
    bool nextPwmEdge(uint8_t timerNum, uint32_t now, uint32_t& edgeUs, uint32_t& alarmUs, bool& rising);

    // TX pulses of a bus timer by PIO (timer_pio_tx.cpp)
    void pioTxBegin(BusLine& bus);
    void pioTxEnd(BusLine& bus);
    bool pioTxRunning(const BusLine& bus);
    uint32_t pioPlanTxEdge(BusLine& bus, uint8_t timerNum, uint32_t now);
    bool pioTxTakeOver(BusLine& bus, bool& rising, uint32_t& edgeUs, bool& confirmed);
    bool pioTxEndPlanned(const BusLine& bus);
    uint32_t pioTxFirstPlannedUs(const BusLine& bus);
    // Another running bus with the programs in the PIO block of bus, nullptr if none
    BusLine* otherBusIn(const BusLine& bus);

    // RX edges (capture CAP0 of a bus timer) by PIO and DMA (timer_pio_rx.cpp)
    void pioRxBegin(BusLine& bus);
    void pioRxEnd(BusLine& bus);
    void pioRxDiscardEdges(BusLine& bus);

    // The pins of a bus timer (timer_pio_tx.cpp): TX and RX of its bus
    void busPinsBegin(uint8_t timerNum);
    void busPinsEnd(uint8_t timerNum);

    // Function of the TX pin of a further bus with OUTPUT_MATCH (bus_extra.cpp): its PIO block; unchanged for another
    // pin
    void extraBusTxPinFunction(uint32_t gpio, gpio_function_t& function);

    // A further bus has the RX pin gpio and an inverting bus coupler (bus_extra.cpp, see busRxPinInverted())
    [[nodiscard]] bool extraBusRxPinInverted(uint32_t gpio);

    /**
     * Function of a TX pin of a bus with OUTPUT_MATCH (pinMode() in digital_pin.cpp): its PIO block; unchanged for
     * another pin. Bus 0 needs no state of the timer emulation, so pinMode() also works without it.
     */
    inline void busTxPinFunction(const uint32_t gpio, gpio_function_t& function)
    {
        if (gpio == digitalPinToGpio(PIN_EIB_TX))
        {
            function = GPIO_FUNC_PIO0;
            return;
        }
        if constexpr (BUS_COUNT > 1)
        {
            extraBusTxPinFunction(gpio, function);
        }
    }

    /**
     * The RX pin of a bus whose bus coupler gives it inverted (HIGH during a 0 bit): the pad inverts its input back
     * (INOVER of GPIOx_CTRL, before the RX state machine and the SIO take it), so the library sees the polarity of the
     * LPC11xx. Bus 0: PIN_EIB_RX_INVERTED, a further bus: RxPolarity::Inverted of its ExtraBusTimer
     * (sblib/extra_bus.h). gpio_set_function() ends the inversion, so pinMode() (digital_pin.cpp) writes the function
     * and the inversion of such a pin in one write of GPIOx_CTRL instead.
     */
    [[nodiscard]] inline bool busRxPinInverted(const uint32_t gpio)
    {
        if (BUS0_RX_INVERTED && gpio == digitalPinToGpio(PIN_EIB_RX))
        {
            return true;
        }
        if constexpr (BUS_COUNT > 1)
        {
            return extraBusRxPinInverted(gpio);
        }
        return false;
    }

    // Inversion of the input of an inverted RX pin (busRxPinInverted()) before its RX state machine starts
    // (busPinsBegin()); nothing for another pin
    inline void busRxPinInversion(const uint32_t gpio)
    {
        if (busRxPinInverted(gpio))
        {
            gpio_set_inover(gpio, GPIO_OVERRIDE_INVERT);
        }
    }

} // namespace timer_emulation

#endif /* SBLIB_SRC_RP2350_TIMER_EMULATION_H_ */
