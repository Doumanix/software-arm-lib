/*
 *  timer_pio_tx.cpp - RP2350 emulation of the LPC11xx timers: the PWM output of a bus timer (the TX pin of its bus,
 *                     MAT0 starts the pulse, the cycle reset by MAT2 ends it) by a PIO state machine.
 *
 *  The state machine has its own copy of the system time and switches the TX pin at the planned edge times,
 *  independent of the interrupts, like the PWM hardware of the LPC11xx. The timer emulation (timer.cpp) plans
 *  the edges with pioPlanTxEdge() and takes a switched edge over in its alarm interrupt (pioTxTakeOver()).
 *  The functions take the bus (BusLine) as parameter: bus 0 (timer16_1, PIN_EIB_TX in PIO0) and the further buses
 *  (bus_extra.cpp) share them.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_emulation.h"
#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "sblib/utils.h"

#include <hardware/clocks.h>
#include <hardware/gpio.h>
#include <hardware/pio.h>
#include <hardware/pio_instructions.h>
#include <hardware/sync.h>

using namespace timer_emulation;

namespace timer_emulation
{
    BusLine busLines[BUS_COUNT];
    uint16_t txProgramInstructions[TxProgramLength];
}

namespace
{
    constexpr uint32_t TxSmHz = 1000000 * TxCyclesPerUs;
    constexpr uint32_t MAX_SM_DIVIDER = 0xffffu; // integer part of the clock divider of a state machine
    constexpr uint TX_FIFO_DEPTH = 4;            // words of the TX FIFO of a state machine (not joined)
    constexpr uint PAIR_WORDS = 2;               // a pair of edge times
    // The highest TX FIFO level with room for a pair
    constexpr uint ROOM_FOR_PAIR = TX_FIFO_DEPTH - PAIR_WORDS;
    // The state machine switches an edge about 0.5 us into its microsecond: wait this long for the confirmation
    constexpr int32_t PioConfirmWaitUs = 3;
    constexpr int PioSyncAttempts = 5;
    // pioTxExec(): the instruction takes one cycle of the state machine (0.1 us at TxSmHz); waitTicks(2) returns
    // right after the second tick of TIMERAWL, 1 to 2 us later
    constexpr uint32_t PioExecTicks = 2;
    // Start time of the state machine, ahead of TIMERAWL when it is set (pioTxStartSynchronised()): after it the
    // code does three pioTxExec() and returns at the latest right after the 3 * PioExecTicks = 6th tick (the first
    // waitTicks() starts within a microsecond, the other ones right after a tick). With 2 ticks more the loop
    // waits at least 1 us for the tick of the start time, a delay of the code by up to 1 us keeps the start valid.
    constexpr uint32_t PioSyncLeadUs = 3 * PioExecTicks + 2;
    // A pulse end planned with its start: at most this long after it (longer: planned after the start)
    constexpr uint32_t PioMaxPlannedPulseUs = 200;

    pio_program_t txProgram = {};

    /**
     * TX program. Every path through the loop takes TxCyclesPerUs = 10 cycles, so X counts microseconds:
     *    0 command: pull noblock          ; first edge time (the TX FIFO holds two words)
     *    1        mov isr, osr
     *    2        pull noblock            ; second edge time stays in OSR
     *    3        jmp x--, loop      [1]  ; one microsecond (x = 0 continues at loop as well)
     *    4 loop:  mov y, isr              ; Y = time of the next edge (-t)
     *    5        jmp !y, idle            ; no edge planned
     *    6        jmp x!=y, wait          ; not yet
     *    7        mov pins, ~pins         ; edge: TX toggles in the 4th cycle of the microsecond
     *    8        mov isr, x
     *    9        push noblock            ; confirmation -t
     *   10        mov isr, osr            ; the edge after it (pulse end), if any
     *   11        mov osr, null
     *   12 tick:  jmp x--, loop      [1]  ; one microsecond (end of the wrap)
     *   13 idle:  nop                     ; the same cycles as wait
     *   14 wait:  mov y, status           ; Y = 0 if two words (a pair of edge times) wait in the TX FIFO
     *   15        jmp !y, command
     *   16        jmp tick           [2]
     * A pair replaces the planned edges, (0, 0) cancels them. Jump addresses are relative to the start,
     * pio_add_program() relocates them.
     */
    void buildTxProgram()
    {
        constexpr uint Command = 0;
        constexpr uint Loop = TxProgramStart;
        constexpr uint Tick = TxProgramWrap;
        constexpr uint Idle = 13;
        constexpr uint Wait = 14;
        const uint program[TxProgramLength] = {
                pio_encode_pull(false, false),
                pio_encode_mov(pio_isr, pio_osr),
                pio_encode_pull(false, false),
                pio_encode_jmp_x_dec(Loop) | pio_encode_delay(1),
                pio_encode_mov(pio_y, pio_isr),
                pio_encode_jmp_not_y(Idle),
                pio_encode_jmp_x_ne_y(Wait),
                pio_encode_mov_not(pio_pins, pio_pins),
                pio_encode_mov(pio_isr, pio_x),
                pio_encode_push(false, false),
                pio_encode_mov(pio_isr, pio_osr),
                pio_encode_mov(pio_osr, pio_null),
                pio_encode_jmp_x_dec(Loop) | pio_encode_delay(1),
                pio_encode_nop(),
                pio_encode_mov(pio_y, pio_status),
                pio_encode_jmp_not_y(Command),
                pio_encode_jmp(Tick) | pio_encode_delay(2),
        };
        for (uint i = 0; i < TxProgramLength; ++i)
        {
            txProgramInstructions[i] = static_cast<uint16_t>(program[i]);
        }
        txProgram.instructions = txProgramInstructions;
        txProgram.length = TxProgramLength;
        txProgram.origin = -1;
    }

    // Wait until TIMERAWL changed count times (at least count - 1 microseconds)
    void TIMER_RAM_FUNC(waitTicks)(const uint32_t count)
    {
        uint32_t last = nowUs();
        uint32_t seen = 0;
        while (seen < count)
        {
            const uint32_t t = nowUs();
            if (t != last)
            {
                last = t;
                ++seen;
            }
        }
    }

    // Execute an instruction on the stopped TX state machine
    void TIMER_RAM_FUNC(pioTxExec)(const BusLine& bus, const uint instr)
    {
        pio_sm_exec(bus.pio, static_cast<uint>(bus.tx.sm), instr);
        waitTicks(PioExecTicks);
    }

    /**
     * Start the TX state machine with X = -TIMERAWL: X is preloaded with -startUs, the state machine starts
     * right after TIMERAWL reached startUs (and its clock divider restarts with it), so its microseconds follow
     * the ticks of TIMERAWL with a fixed delay of the start (clk_sys and the timer tick come from the same crystal).
     * TX is LOW, no edge planned. Called with disabled interrupts.
     * @return true if the start was within the microsecond startUs
     */
    bool TIMER_RAM_FUNC(pioTxStartSynchronised)(BusLine& bus)
    {
        const uint sm = static_cast<uint>(bus.tx.sm);
        pio_sm_set_enabled(bus.pio, sm, false);
        pio_sm_clear_fifos(bus.pio, sm);
        pio_sm_restart(bus.pio, sm);
        pioTxExec(bus, pio_encode_set(pio_pins, 0));
        pioTxExec(bus, pio_encode_mov(pio_isr, pio_null));
        pioTxExec(bus, pio_encode_jmp(static_cast<uint>(bus.tx.programOffset) + TxProgramStart));
        const uint32_t startUs = nowUs() + PioSyncLeadUs;
        pio_sm_put(bus.pio, sm, 0u - startUs);
        pioTxExec(bus, pio_encode_pull(false, true));
        pioTxExec(bus, pio_encode_mov(pio_x, pio_osr));
        pioTxExec(bus, pio_encode_mov(pio_osr, pio_null));
        while (static_cast<int32_t>(startUs - nowUs()) > 0)
        {
            // wait for the tick of startUs
        }
        pio_enable_sm_mask_in_sync(bus.pio, 1u << sm);
        const bool inTime = (nowUs() == startUs);
        bus.tx.plannedCount = 0;
        bus.tx.high = false;
        return inTime;
    }

    // Start the TX state machine synchronised to TIMERAWL, several attempts. Called with disabled interrupts.
    void TIMER_RAM_FUNC(pioTxSynchronise)(BusLine& bus)
    {
        for (int attempt = 0; attempt < PioSyncAttempts; ++attempt)
        {
            if (pioTxStartSynchronised(bus))
            {
                return;
            }
        }
        fatalError(); // TIMERAWL and the state machine cannot be synchronised
    }

    // Wait for room for a pair of edge times in the TX FIFO of the state machine
    void TIMER_RAM_FUNC(pioTxWaitForRoom)(const BusLine& bus)
    {
        const uint sm = static_cast<uint>(bus.tx.sm);
        const uint32_t startUs = nowUs();
        while (pio_sm_get_tx_fifo_level(bus.pio, sm) > ROOM_FOR_PAIR &&
               static_cast<int32_t>(nowUs() - startUs) < PioSendWaitUs)
        {
            // the state machine takes one pair per microsecond without an edge
        }
        if (pio_sm_get_tx_fifo_level(bus.pio, sm) > ROOM_FOR_PAIR)
        {
            fatalError(); // the state machine takes no edge times (not expected)
        }
    }

    // Give the TX state machine a pair of edge times (encoded -t, 0 = none)
    void TIMER_RAM_FUNC(pioTxSend)(const BusLine& bus, const uint32_t first, const uint32_t second)
    {
        pioTxWaitForRoom(bus);
        const uint sm = static_cast<uint>(bus.tx.sm);
        pio_sm_put(bus.pio, sm, first);
        pio_sm_put(bus.pio, sm, second);
    }

    // Delay of the alarm that takes over a planned edge: one microsecond after it
    uint32_t TIMER_RAM_FUNC(takeOverDelay)(const uint32_t edgeUs, const uint32_t now)
    {
        const int32_t delay = static_cast<int32_t>(edgeUs - now) + 1;
        uint32_t result = 1;
        if (delay > 1)
        {
            result = static_cast<uint32_t>(delay);
        }
        return result;
    }

    /**
     * End of a pulse that starts at riseUs, as alarmCallback() and nextPwmEdge() will take it: one microsecond
     * after the MAT2 event with RESET (pioBusPulseEnd()).
     * @return false if MAT2 does not end the pulse (not set yet) or the pulse would last longer than
     *         PioMaxPlannedPulseUs; the end is then planned after the start
     */
    bool TIMER_RAM_FUNC(pioPulseEnd)(const uint8_t timerNum, const uint32_t now, const uint32_t riseUs, uint32_t& endUs)
    {
        const TimerState& st = timers[timerNum];
        if (!st.running || !(st.matchModeValue[PwmEndChannel] & MatchActions) || !matchActive(timerNum, PwmEndChannel))
        {
            return false;
        }
        uint32_t endOffset = 1u;
        if (!(st.matchModeValue[PwmEndChannel] & RESET))
        {
            endOffset = 0u;
        }
        const uint32_t nominalUs = matchEventUs(timerNum, PwmEndChannel, counterPos(timerNum, now), now) + endOffset;
        const uint32_t end = pioBusPulseEnd(riseUs, nominalUs);
        if (end - riseUs > PioMaxPlannedPulseUs)
        {
            return false;
        }
        endUs = end;
        return true;
    }

} // namespace

namespace timer_emulation
{
    // A pulse end is planned in the TX state machine
    bool TIMER_RAM_FUNC(pioTxEndPlanned)(const BusLine& bus)
    {
        for (uint8_t i = 0; i < bus.tx.plannedCount; ++i)
        {
            if (!bus.tx.planned[i].rising)
            {
                return true;
            }
        }
        return false;
    }

    /**
     * TX by PIO: give the state machine the next edges of the bus PWM, a pulse start together with its end.
     * Called with disabled interrupts (scheduleNextAlarm()).
     * - The first planned edge is fixed less than PioTargetLeadUs before it, and the one after it with it.
     * - Planned edges are replaced by a new pair; a planned pulse start can be cancelled, a running pulse ends.
     * - TX HIGH without a pulse of the emulation (not expected) ends as soon as possible.
     * @return microseconds until the match processing takes over the first planned edge, 0 if none is planned
     */
    uint32_t TIMER_RAM_FUNC(pioPlanTxEdge)(BusLine& bus, const uint8_t timerNum, const uint32_t now)
    {
        const TimerState& st = timers[timerNum];
        if (bus.tx.plannedCount > 0 && static_cast<int32_t>(bus.tx.planned[0].edgeUs - now) < PioTargetLeadUs)
        {
            return takeOverDelay(bus.tx.planned[0].edgeUs, now);
        }

        bool wanted = false;
        uint32_t wantedUs = 0;
        bool rising = false;
        uint32_t alarmUs = 0;
        if (bus.tx.high && !st.matchLevel[PwmStartChannel])
        {
            wanted = true;
            wantedUs = now;
        }
        else if (nextPwmEdge(timerNum, now, wantedUs, alarmUs, rising) && rising != bus.tx.high)
        {
            wanted = true; // (an edge to the level TX has already, after a resync, is not needed)
        }

        if (!wanted)
        {
            if (bus.tx.plannedCount > 0 && bus.tx.planned[0].rising)
            {
                pioTxSend(bus, 0, 0);
                bus.tx.plannedCount = 0;
            }
            if (bus.tx.plannedCount == 0)
            {
                return 0;
            }
            return takeOverDelay(bus.tx.planned[0].edgeUs, now);
        }

        uint32_t firstUs = wantedUs;
        // The lead counts from the write of the pair: wait for room in the TX FIFO first (pioTxSend() then writes at
        // once, interrupts are disabled). Also if no pair follows: the decisions below need the time after the wait,
        // and a FIFO still full after PioSendWaitUs means a state machine that takes nothing (not expected).
        pioTxWaitForRoom(bus);
        const uint32_t sendUs = nowUs();
        // The planned edge became fixed meanwhile (the time advanced while computing): keep it
        if (bus.tx.plannedCount > 0 && static_cast<int32_t>(bus.tx.planned[0].edgeUs - sendUs) < PioTargetLeadUs)
        {
            return takeOverDelay(bus.tx.planned[0].edgeUs, now);
        }
        if (static_cast<int32_t>(firstUs - sendUs) < PioTargetLeadUs)
        {
            firstUs = sendUs + PioTargetLeadUs;
        }
        if (firstUs == 0)
        {
            firstUs = 1; // the encoded time 0 means "no edge"
        }
        uint32_t secondUs = 0;
        const bool withEnd = rising && pioPulseEnd(timerNum, now, firstUs, secondUs);
        if (withEnd && secondUs == 0)
        {
            secondUs = 1;
        }

        const PioTxEdge& planned = bus.tx.planned[0];
        const bool sameFirst = bus.tx.plannedCount > 0 && planned.rising == rising && planned.wantedUs == wantedUs;
        bool sameSecond = (bus.tx.plannedCount == 1 && !withEnd);
        if (bus.tx.plannedCount == 2 && withEnd)
        {
            sameSecond = (bus.tx.planned[1].edgeUs == secondUs);
        }
        if (sameFirst && sameSecond)
        {
            return takeOverDelay(planned.edgeUs, now);
        }

        uint32_t encodedSecond = 0;
        if (withEnd)
        {
            encodedSecond = 0u - secondUs;
        }
        pioTxSend(bus, 0u - firstUs, encodedSecond);
        bus.tx.planned[0].edgeUs = firstUs;
        bus.tx.planned[0].wantedUs = wantedUs;
        bus.tx.planned[0].rising = rising;
        bus.tx.plannedCount = 1;
        if (withEnd)
        {
            bus.tx.planned[1].edgeUs = secondUs;
            bus.tx.planned[1].wantedUs = secondUs;
            bus.tx.planned[1].rising = false;
            bus.tx.plannedCount = 2;
        }
        return takeOverDelay(firstUs, now);
    }

    /**
     * TX by PIO: take over the first planned edge once its time has come (the state machine switched it then)
     * and check the confirmation of the state machine. A missing or wrong confirmation (synchronisation lost,
     * not expected): TX LOW and the state machine is synchronised again. Called in the alarm interrupt.
     * @param confirmed false if the synchronisation was lost: TX is LOW now, also after a pulse start
     * @return true if an edge was taken over (rising, edgeUs, confirmed)
     */
    bool TIMER_RAM_FUNC(pioTxTakeOver)(BusLine& bus, bool& rising, uint32_t& edgeUs, bool& confirmed)
    {
        const uint32_t entryUs = nowUs();
        if (bus.tx.plannedCount == 0 || static_cast<int32_t>(entryUs - bus.tx.planned[0].edgeUs) < 0)
        {
            return false;
        }
        const uint sm = static_cast<uint>(bus.tx.sm);
        rising = bus.tx.planned[0].rising;
        edgeUs = bus.tx.planned[0].edgeUs;
        bus.tx.planned[0] = bus.tx.planned[1];
        --bus.tx.plannedCount;

        while (pio_sm_is_rx_fifo_empty(bus.pio, sm) && static_cast<int32_t>(nowUs() - edgeUs) < PioConfirmWaitUs)
        {
            // wait for the confirmation of the edge
        }
        confirmed = false;
        if (!pio_sm_is_rx_fifo_empty(bus.pio, sm))
        {
            confirmed = (pio_sm_get(bus.pio, sm) == 0u - edgeUs);
        }
        if (confirmed)
        {
            bus.tx.high = rising;
        }
        else
        {
            const uint32_t irqState = save_and_disable_interrupts();
            pioTxSynchronise(bus); // TX LOW, nothing planned
            restore_interrupts(irqState);
        }
        return true;
    }

    BusLine* otherBusIn(const BusLine& bus)
    {
        for (BusLine& other: busLines)
        {
            if (&other != &bus && other.pio == bus.pio && other.tx.sm >= 0)
            {
                return &other;
            }
        }
        return nullptr;
    }

    // Start the TX state machine of the bus (Timer::begin() of the bus timer)
    void pioTxBegin(BusLine& bus)
    {
        const uint32_t sysHz = clock_get_hz(clk_sys);
        if (sysHz % TxSmHz != 0 || sysHz / TxSmHz > MAX_SM_DIVIDER)
        {
            fatalError(); // the state machine needs an integer divider to 10 MHz
        }
        bus.tx = PioTx{};
        bus.tx.sm = pio_claim_unused_sm(bus.pio, true);
        // The program of another bus in the same PIO block, or a copy loaded now
        const BusLine* other = otherBusIn(bus);
        if (other != nullptr)
        {
            bus.tx.programOffset = other->tx.programOffset;
        }
        else
        {
            buildTxProgram();
            bus.tx.programOffset = pio_add_program(bus.pio, &txProgram);
            bus.tx.ownProgram = true;
        }
        const uint sm = static_cast<uint>(bus.tx.sm);
        const uint offset = static_cast<uint>(bus.tx.programOffset);

        pio_sm_config smConfig = pio_get_default_sm_config();
        sm_config_set_wrap(&smConfig, offset + TxProgramStart, offset + TxProgramWrap);
        sm_config_set_out_pins(&smConfig, bus.txGpio, 1);
        sm_config_set_set_pins(&smConfig, bus.txGpio, 1);
        sm_config_set_in_pins(&smConfig, bus.txGpio);
        sm_config_set_mov_status(&smConfig, STATUS_TX_LESSTHAN, PAIR_WORDS);
        sm_config_set_clkdiv_int_frac(&smConfig, static_cast<uint16_t>(sysHz / TxSmHz), 0);
        pio_sm_init(bus.pio, sm, offset + TxProgramStart, &smConfig);
        pio_sm_set_consecutive_pindirs(bus.pio, sm, bus.txGpio, 1, true);
        pio_gpio_init(bus.pio, bus.txGpio);

        const uint32_t irqState = save_and_disable_interrupts();
        pioTxSynchronise(bus);
        restore_interrupts(irqState);
    }

    // Stop the TX state machine of the bus, TX LOW by SIO (Timer::end() of the bus timer)
    void pioTxEnd(BusLine& bus)
    {
        if (bus.tx.sm < 0)
        {
            return;
        }
        const uint sm = static_cast<uint>(bus.tx.sm);
        pio_sm_set_enabled(bus.pio, sm, false);
        pioTxExec(bus, pio_encode_set(pio_pins, 0));
        gpio_set_function(bus.txGpio, GPIO_FUNC_SIO);
        // The program stays for another bus in the same PIO block, which removes it then
        BusLine* other = otherBusIn(bus);
        if (other != nullptr && bus.tx.ownProgram)
        {
            other->tx.ownProgram = true;
        }
        else if (bus.tx.ownProgram)
        {
            pio_remove_program(bus.pio, &txProgram, static_cast<uint>(bus.tx.programOffset));
        }
        pio_sm_unclaim(bus.pio, sm);
        bus.tx = PioTx{};
    }

    // The TX state machine of the bus runs (between pioTxBegin() and pioTxEnd())
    bool TIMER_RAM_FUNC(pioTxRunning)(const BusLine& bus)
    {
        return bus.tx.sm >= 0;
    }

    // Time of the first edge planned in the TX state machine (pioTxTakeOver() takes it over), if any
    uint32_t TIMER_RAM_FUNC(pioTxFirstPlannedUs)(const BusLine& bus)
    {
        return bus.tx.planned[0].edgeUs;
    }

    void busPinsBegin(const uint8_t timerNum)
    {
        BusLine& bus = busOf(timerNum);
        if (timerNum == TIMER16_1)
        {
            bus.pio = BusPio;
            bus.rxGpio = digitalPinToGpio(PIN_EIB_RX);
            bus.txGpio = digitalPinToGpio(PIN_EIB_TX);
        }
        if (bus.pio == nullptr)
        {
            fatalError(); // the timer of a further bus is an ExtraBusTimer with the hardware of its line
        }
        // SIO output latch LOW (no pulse) for the time the pin is not driven by the state machine. The direction
        // is set by pinMode(<TX pin>, OUTPUT_MATCH).
        gpio_put(bus.txGpio, false);
        // The RX state machine sees the polarity of the LPC11xx from its start, also before pinMode() of the RX pin
        busRxPinInversion(bus.rxGpio);
        pioTxBegin(bus);
        pioRxBegin(bus);
    }

    void busPinsEnd(const uint8_t timerNum)
    {
        BusLine& bus = busOf(timerNum);
        pioTxEnd(bus);
        pioRxEnd(bus);
        gpio_put(bus.txGpio, false);
    }

} // namespace timer_emulation
