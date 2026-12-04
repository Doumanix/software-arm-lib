/*
 *  test_timer_pio.cpp - Host unit tests of the KNX bus by PIO of the RP2350 timer emulation: TX pulses by a
 *                       state machine (sblib/src/rp2350/timer_pio_tx.cpp), RX edges by a state machine and DMA
 *                       (timer_pio_rx.cpp), and the two PIO programs cycle by cycle (pio_cycle_model.h).
 *
 *  The emulation is linked as it is; fresh() (timer_test_support.h) starts every test with a fresh emulation
 *  and simulation. The internal header timer_emulation.h gives the state machines, DMA channels and the program
 *  instructions of the emulation.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_test_support.h"
#include "sblib/timer.h"
#include "sblib/interrupt.h"
#include "sblib/io_pin_names.h"
#include "rp2350/timer_emulation.h"
#include "pico_sim.h"
#include "pio_cycle_model.h"

#include <algorithm>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace timertest;

// ---------------------------------------------------------------------------------------------
// TX pulses by the state machine
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer PIO: a planned pulse start moved at least 3 us before it is replaced",
          "[rp2350][timer][bus][pio]")
{
    // The bus moves the pulse start to 200 while the interrupts are disabled, 10 us before the planned start
    fresh();
    const auto t0 = startBusPulse(104);
    sim::advance(90);
    noInterrupts();
    sim::advance(4);
    timer16_1.match(TIMER_MATCH_MAT0, 200);
    timer16_1.match(TIMER_MATCH_MAT2, 200 + BitPulseTime - 1);
    interrupts();
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 200);
    CHECK(low[0] - high[0] == BitPulseTime);
    CHECK(txStateMachineStarts() == 1);
}

TEST_CASE("RP2350 timer PIO: a pulse start less than 3 us ahead is fixed, the stray pulse ends at once",
          "[rp2350][timer][bus][pio]")
{
    // LPC11xx: a new MR0 applies at once. The state machine reads its FIFO once per microsecond, so an edge
    // less than PioTargetLeadUs ahead stays; the emulation then ends the stray pulse as soon as possible.
    fresh();
    const auto t0 = startBusPulse(104);
    sim::advance(102);
    timer16_1.match(TIMER_MATCH_MAT0, 200);
    timer16_1.match(TIMER_MATCH_MAT2, 200 + BitPulseTime - 1);
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 2);
    REQUIRE(low.size() == 2);
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] - high[0] <= static_cast<uint64_t>(timer_emulation::PioTargetLeadUs) + 2);
    CHECK(high[1] == t0 + 200);
    CHECK(low[1] - high[1] == BitPulseTime);
    CHECK(txStateMachineStarts() == 1);
}

TEST_CASE("RP2350 timer PIO: a TX state machine that takes no edge times stops with fatalError()",
          "[rp2350][timer][bus][pio]")
{
    // Two new pulse starts in the same microsecond after startBusPulse(): with its pair the TX FIFO (two pairs) is
    // full, the pair of the second one has to wait for room
    fresh();
    const auto t0 = startBusPulse(104);
    SECTION("running: the state machine takes a pair, the new one follows")
    {
        timer16_1.match(TIMER_MATCH_MAT0, 150);
        CHECK_NOTHROW(timer16_1.match(TIMER_MATCH_MAT0, 200));
        timer16_1.match(TIMER_MATCH_MAT2, 200 + BitPulseTime - 1);
        sim::advance(300);
        const auto high = txEdges(true);
        const auto low = txEdges(false);
        REQUIRE(high.size() == 1);
        REQUIRE(low.size() == 1);
        CHECK(high[0] == t0 + 200);
        CHECK(low[0] - high[0] == BitPulseTime);
    }
    SECTION("halted: no room within PioSendWaitUs")
    {
        sim::pioSmHalt(static_cast<uint>(timer_emulation::pioTx.sm));
        timer16_1.match(TIMER_MATCH_MAT0, 150);
        const auto sendUs = sim::now();
        // the exception of fatalError() (src/main.cpp), not one of the simulation (e.g. a write to a full TX FIFO)
        CHECK_THROWS_WITH(timer16_1.match(TIMER_MATCH_MAT0, 200), "fatalError() called");
        // not before PioSendWaitUs (the simulated time advances while the code polls it)
        CHECK(sim::now() - sendUs >= static_cast<uint64_t>(timer_emulation::PioSendWaitUs));
        CHECK(sim::now() - sendUs <= static_cast<uint64_t>(timer_emulation::PioSendWaitUs) + 1);
    }
}

TEST_CASE("RP2350 timer PIO: a pulse start due at once keeps its lead also after a wait for room in the TX FIFO",
          "[rp2350][timer][bus][pio]")
{
    // With the pair of startBusPulse() and the one of match(MAT0, 150) the TX FIFO is full (two pairs). The next
    // pulse start is due at once (match value passed): its pair waits for room, written when the state machine took
    // the first pair, so one pair is still ahead of it. The state machine takes one pair per microsecond and compares
    // an edge time from the microsecond after it took the pair on (RP2350 PIO TX program: 2 us lead in an empty FIFO
    // are enough, 1 us is not): the start must be at least 1 + 2 us after the write, not after the start of the wait.
    constexpr uint32_t MinLeadUs = 1 + 2;
    fresh();
    const auto t0 = startBusPulse(104);
    timer16_1.match(TIMER_MATCH_MAT0, 150);
    CHECK_NOTHROW(timer16_1.match(TIMER_MATCH_MAT0, 0));

    // The last pair written to the TX FIFO: the pulse start (encoded -t) and its end
    const auto& puts = sim::pioPutLog(static_cast<uint>(timer_emulation::pioTx.sm));
    REQUIRE(puts.size() >= 2);
    const auto& first = puts[puts.size() - 2];
    const uint32_t startUs = 0u - first.word;
    const uint32_t writeUs = static_cast<uint32_t>(first.timeUs);
    REQUIRE(static_cast<int32_t>(startUs - writeUs) >= static_cast<int32_t>(MinLeadUs));
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(static_cast<uint32_t>(high[0]) == startUs);
    CHECK(low[0] == t0 + 104 + BitPulseTime); // the reset by MAT2 (unchanged) ends the pulse
    CHECK(txStateMachineStarts() == 1);
}

TEST_CASE("RP2350 timer PIO: a lost synchronisation sets TX LOW, the bus timer goes on, the next pulse is exact",
          "[rp2350][timer][bus][pio]")
{
    // pioTxTakeOver(): the state machine confirms each edge with its time. A missing or wrong confirmation (not
    // expected) synchronises it again: TX LOW, no edge planned. MAT0 is consumed without a pulse: the match output
    // stays LOW. The match processing goes on and the next pulse is switched at its time.
    fresh();
    const auto t0 = startBusPulse(104);
    const uint sm = static_cast<uint>(timer_emulation::pioTx.sm);
    SECTION("confirmation missing: the state machine switches no edge")
    {
        sim::pioSmHalt(sm);
        sim::advance(110); // taken over at t0 + 105
        CHECK_FALSE(timer16_1.getMatchChannelLevel(TIMER_MATCH_MAT0));
        sim::advance(90);
        CHECK(txEdges(true).empty());
    }
    SECTION("confirmation wrong: TX LOW at the take over, 1 us after the edge")
    {
        sim::pioSmWrongConfirmation(sm);
        sim::advance(110); // taken over at t0 + 105
        CHECK_FALSE(timer16_1.getMatchChannelLevel(TIMER_MATCH_MAT0));
        sim::advance(90);
        const auto high = txEdges(true);
        const auto low = txEdges(false);
        REQUIRE(high.size() == 1);
        REQUIRE(low.size() == 1);
        CHECK(high[0] == t0 + 104);
        CHECK(low[0] == t0 + 105);
    }
    CHECK_FALSE(sim::pinLevel(PIN_EIB_TX));
    CHECK(sim::pioSmStarts(sm) == 2); // synchronised again once
    // MAT2 (RESET, INTERRUPT) calls the handler at the MAT2 event: no pulse runs that it would end
    const auto mat2 = std::find_if(calls.begin(), calls.end(),
                                   [](const HandlerCall& c) { return c.flags & Timer::flagMask(TIMER_MATCH_MAT2); });
    REQUIRE(mat2 != calls.end());
    CHECK(mat2->timeUs == t0 + 104 + BitPulseTime - 1);

    // The next pulse
    timer16_1.restart();
    const auto t1 = sim::now();
    timer16_1.match(TIMER_MATCH_MAT0, 104);
    timer16_1.match(TIMER_MATCH_MAT2, 104 + BitPulseTime - 1);
    sim::advance(200);
    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE_FALSE(high.empty());
    REQUIRE(low.size() == high.size());
    CHECK(high.back() == t1 + 104);
    CHECK(low.back() - high.back() == BitPulseTime);
    CHECK(sim::pioSmStarts(sm) == 2);
}

// ---------------------------------------------------------------------------------------------
// Start and end of the state machines
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer PIO: the bus timer claims one alarm and the TX state machine, end() releases them",
          "[rp2350][timer][pio]")
{
    fresh();
    timer16_1.begin();
    REQUIRE(timer_emulation::timers[TIMER16_1].alarmNum >= 0);
    REQUIRE(timer_emulation::pioTx.sm >= 0);
    const uint sm = static_cast<uint>(timer_emulation::pioTx.sm);
    CHECK(sim::pioSmClaimed(sm));
    CHECK(sim::pioSmEnabled(sm));
    CHECK(static_cast<int>(sm) != timer_emulation::pioRx.sm);
    CHECK(sim::pioProgramWordsUsed() == timer_emulation::TxProgramLength + timer_emulation::RxProgramLength);
    CHECK(sim::pioSmStarts(sm) == 1); // synchronised to TIMERAWL at the first attempt
    CHECK_FALSE(sim::pinLevel(PIN_EIB_TX));

    timer16_1.end();
    CHECK(timer_emulation::pioTx.sm == -1);
    CHECK_FALSE(sim::pioSmClaimed(sm));
    CHECK(sim::pioProgramWordsUsed() == 0);
    // three alarms are free again
    CHECK(hardware_alarm_claim_unused(true) >= 0);
    CHECK(hardware_alarm_claim_unused(true) >= 0);
    CHECK(hardware_alarm_claim_unused(true) >= 0);
}

TEST_CASE("RP2350 timer PIO: begin() stops with fatalError() if clk_sys has no integer divider to 10 MHz",
          "[rp2350][timer][pio]")
{
    fresh();
    sim::setSysClockHz(133000000);
    CHECK_THROWS(timer16_1.begin());
    sim::setSysClockHz(SYS_CLK_HZ);
}

TEST_CASE("RP2350 timer PIO: the TX state machine starts at its first attempt also with a delay of the code",
          "[rp2350][timer][pio]")
{
    // The start time is PioSyncLeadUs ahead: three pioTxExec() take 6 ticks, so a delay of the code by 1 us after
    // the start time was set still reaches the wait for its tick (timer_pio_tx.cpp pioTxStartSynchronised())
    fresh();
    sim::stallNextPioPut(1); // the first pio_sm_put() of begin() writes the start time
    timer16_1.begin();
    CHECK(txStateMachineStarts() == 1);
}

// ---------------------------------------------------------------------------------------------
// KNX bus by PIO: RX edges by a state machine and DMA
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer PIO: begin() claims the RX state machine and two DMA channels, end() releases them",
          "[rp2350][timer][pio]")
{
    fresh();
    timer16_1.begin();
    REQUIRE(timer_emulation::pioRx.sm >= 0);
    const uint sm = static_cast<uint>(timer_emulation::pioRx.sm);
    const uint drain = static_cast<uint>(timer_emulation::pioRx.drainChannel);
    const uint stamp = static_cast<uint>(timer_emulation::pioRx.stampChannel);
    CHECK(sim::pioSmClaimed(sm));
    CHECK(sim::pioSmEnabled(sm));
    CHECK(sim::pioProgramWordsUsed() == timer_emulation::RxProgramLength + timer_emulation::TxProgramLength);
    CHECK(sim::dmaChannelClaimed(drain));
    CHECK(sim::dmaChannelClaimed(stamp));
    CHECK(drain != stamp);

    timer16_1.end();
    CHECK(timer_emulation::pioRx.sm == -1);
    CHECK_FALSE(sim::pioSmClaimed(sm));
    CHECK(sim::pioProgramWordsUsed() == 0);
    CHECK_FALSE(sim::dmaChannelClaimed(drain));
    CHECK_FALSE(sim::dmaChannelClaimed(stamp));
}

TEST_CASE("RP2350 timer PIO: the capture value is the timer value of the edge, also with a late interrupt",
          "[rp2350][timer][pio][capture]")
{
    // The timer interrupt handler runs 30 us (match MAT1); an edge 5 us into it is captured with its own time.
    // A capture by software in the interrupt would read the time after the handler.
    fresh();
    uint32_t captured = 0;
    uint64_t captureCallUs = 0;
    int captureCalls = 0;
    handlerHook = [&](uint8_t)
    {
        if (timer16_1.flag(TIMER_MATCH_MAT1))
        {
            const uint64_t endUs = sim::now() + 30;
            while (sim::now() < endUs)
            {
                (void)timer16_1.value(); // busy wait, the simulated time advances
            }
        }
        if (timer16_1.flag(CAP0))
        {
            captured = timer16_1.capture(CAP0);
            captureCallUs = sim::now();
            ++captureCalls;
        }
        timer16_1.resetFlags();
    };
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_1.match(TIMER_MATCH_MAT1, 100);
    timer16_1.interrupts();
    timer16_1.start();
    const auto t0 = sim::now(); // begin() takes some microseconds (start of the TX state machine)
    sim::atHardware(t0 + 105, [] { sim::fallingEdge(PIN_EIB_RX); });

    sim::advance(200);
    CHECK(captured == 105);
    CHECK(captureCallUs >= t0 + 130);
    CHECK(captureCalls == 1); // one capture interrupt for the edge, 25 us or more after it
}

TEST_CASE("RP2350 timer PIO: an edge before a RESET is captured with the value of the old cycle",
          "[rp2350][timer][pio][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT2, RESET);
    timer16_1.match(TIMER_MATCH_MAT2, 99);
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(95);
    noInterrupts();
    sim::fallingEdge(PIN_EIB_RX); // timer value 95
    sim::advance(10);             // RESET at 99, processed after the lock before the edge
    interrupts();
    REQUIRE_FALSE(calls.empty());
    CHECK(calls.back().flags == Timer::flagMask(CAP0));
    CHECK(timer16_1.capture(CAP0) == 95);
    CHECK(timer16_1.value() == 5);
}

TEST_CASE("RP2350 timer PIO: an edge before value() and restart() keeps the value of the old cycle",
          "[rp2350][timer][pio][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(50);
    noInterrupts();
    sim::fallingEdge(PIN_EIB_RX); // timer value 50
    sim::advance(3);
    timer16_1.value(1000);
    interrupts();
    CHECK(timer16_1.capture(CAP0) == 50);

    sim::advance(20);
    noInterrupts();
    sim::fallingEdge(PIN_EIB_RX); // timer value 1020
    sim::advance(2);
    timer16_1.restart();
    sim::advance(2);
    interrupts();
    CHECK(timer16_1.capture(CAP0) == 1020);

    sim::advance(10);
    sim::fallingEdge(PIN_EIB_RX); // new cycle: 12 us after restart()
    CHECK(timer16_1.capture(CAP0) == 12);
}

TEST_CASE("RP2350 timer PIO: several edges before the interrupt, the last one is captured with one handler call",
          "[rp2350][timer][pio][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.interrupts();
    timer16_1.start();

    noInterrupts();
    sim::advance(10);
    sim::fallingEdge(PIN_EIB_RX);
    sim::advance(10);
    sim::fallingEdge(PIN_EIB_RX);
    sim::advance(5);
    interrupts();
    REQUIRE(calls.size() == 1);
    CHECK(timer16_1.capture(CAP0) == 20);
}

TEST_CASE("RP2350 timer PIO: MAT0 re-armed during a running pulse does not start a second pulse",
          "[rp2350][timer][bus][pio]")
{
    // bus.cpp SEND_START_BIT syncs to a foreign edge captured 1 us before our pulse start, while our pulse runs
    // already: match(pwm, value + 1) and match(time, captureTime + 34). As on the LPC11xx the MAT0 match does not
    // change the HIGH output. A capture by software in the interrupt would read the edge after our pulse start, so
    // bus.cpp would not sync there.
    fresh();
    const auto t0 = startBusPulse(104);
    sim::advance(104 + 3);
    REQUIRE(sim::pinLevel(PIN_EIB_TX));
    timer16_1.match(TIMER_MATCH_MAT0, timer16_1.value() + 1);
    timer16_1.match(TIMER_MATCH_MAT2, 103 + BitPulseTime - 1);

    sim::advance(300);
    REQUIRE(txEdges(true).size() == 1);
    REQUIRE(txEdges(false).size() == 1);
    CHECK(txEdges(true)[0] == t0 + 104);
    // As on the LPC11xx the pulse ends with the reset by MAT2, 35 us after the foreign edge
    CHECK(txEdges(false)[0] == t0 + 103 + BitPulseTime);
}

TEST_CASE("RP2350 timer PIO: an alarm interrupt within match() that finds MAT2 due ends the running pulse",
          "[rp2350][timer][bus][pio]")
{
    // A timer call from the main context changes the state with interrupts enabled and plans the TX edges only
    // then (scheduleNextAlarm()). An alarm interrupt in between finds MAT2 due while the state machine still has
    // the old pulse end: the match processing notes the end, the state machine switches it PioTargetLeadUs later.
    // Interrupts after the MAT2 event read the match output LOW, as on the LPC11xx after the reset.
    fresh();
    const auto t0 = startBusPulse(104); // pulse t0 + 104 to t0 + 139
    timer16_1.match(TIMER_MATCH_MAT1, 120);
    timer16_1.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_1.match(TIMER_MATCH_MAT3, 8); // after the reset by MAT2 (t0 + 113): before the state machine ends the pulse
    timer16_1.matchMode(TIMER_MATCH_MAT3, INTERRUPT);
    uint64_t windowUs = 0;
    uint64_t levelReadUs = 0;
    bool levelAfterEnd = true;
    handlerHook = [&](uint8_t)
    {
        if (timer16_1.flag(TIMER_MATCH_MAT1) && windowUs == 0)
        {
            windowUs = sim::now();
        }
        if (timer16_1.flag(TIMER_MATCH_MAT3) && windowUs != 0 && levelReadUs == 0)
        {
            levelReadUs = sim::now();
            levelAfterEnd = timer16_1.getMatchChannelLevel(TIMER_MATCH_MAT0);
        }
        timer16_1.resetFlags();
    };
    sim::runUntil(t0 + 115);
    REQUIRE(sim::pinLevel(PIN_EIB_TX));

    bool injected = false;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (!injected && boundary == sim::InterruptBoundary::BeforeSaveAndDisable)
                {
                    injected = true;
                    sim::runUntil(t0 + 120); // the MAT1 interrupt runs within match()
                }
            });
    timer16_1.match(TIMER_MATCH_MAT2, 112); // passed: due at once
    sim::setInterruptBoundaryHook({});
    REQUIRE(injected);
    REQUIRE(windowUs == t0 + 120);
    sim::advance(300);

    REQUIRE(txEdges(true).size() == 1);
    REQUIRE(txEdges(false).size() == 1);
    CHECK(txEdges(false)[0] == windowUs + timer_emulation::PioTargetLeadUs);
    // read between the MAT2 event and the pulse end switched by the state machine
    REQUIRE(levelReadUs > windowUs);
    REQUIRE(levelReadUs < txEdges(false)[0]);
    CHECK_FALSE(levelAfterEnd);
}

// ---------------------------------------------------------------------------------------------
// The PIO programs themselves, cycle by cycle (pio_cycle_model.h, RP2350 datasheet chapter PIO)
// ---------------------------------------------------------------------------------------------

namespace
{

    using timer_emulation::RxProgramLength;
    using timer_emulation::TxCyclesPerUs;
    using timer_emulation::TxProgramLength;
    using timer_emulation::TxProgramStart;
    using timer_emulation::TxProgramWrap;

    constexpr uint32_t CycleT0 = 1000000; // TIMERAWL in the first microsecond of the TX state machine

    // begin() of the bus timer loads the TX and RX programs into PIO0
    void loadPioPrograms()
    {
        fresh();
        timer16_1.begin();
    }

    // The TX program as loaded by begin() of the bus timer
    const uint16_t* txProgram()
    {
        loadPioPrograms();
        return timer_emulation::txProgramInstructions;
    }

    /**
     * The TX program, started as by pioTxStartSynchronised(): X = -CycleT0, TX LOW, nothing planned. The
     * microsecond n of the state machine (cycles 10n .. 10n + 9) starts lagCycles after the tick of TIMERAWL.
     */
    struct TxProgramRun
    {
        explicit TxProgramRun(const uint32_t lagCycles) :
            sm(txProgram(), TxProgramLength, TxProgramStart, TxProgramWrap, TxProgramStart),
            lag(lagCycles)
        {
            sm.statusTxLessThan(2);
            sm.inputIsOutput = true; // IN base = OUT base = PIN_EIB_TX (pioTxBegin())
            sm.x = 0u - CycleT0;
        }

        // TIMERAWL as the CPU reads it now
        [[nodiscard]] uint32_t timerawl() const
        {
            return CycleT0 + static_cast<uint32_t>((sm.cycle() + lag) / TxCyclesPerUs);
        }

        void runToCycle(const uint64_t cycle)
        {
            while (sm.cycle() < cycle)
            {
                sm.step();
                // X follows TIMERAWL: at the start of the microsecond n it is -(CycleT0 + n)
                if (sm.cycle() % TxCyclesPerUs == 0)
                {
                    const uint32_t n = static_cast<uint32_t>(sm.cycle() / TxCyclesPerUs);
                    REQUIRE(sm.x == 0u - (CycleT0 + n));
                }
            }
        }

        // The CPU writes a pair of edge times (0 = none), like pioTxSend()
        void send(const uint32_t firstUs, const uint32_t secondUs)
        {
            REQUIRE(sm.txFifo.size() <= 2);
            sm.txFifo.push_back(0u - firstUs);
            sm.txFifo.push_back(0u - secondUs);
        }

        // Cycle (counted from 1) in which TX changes when the edge is at the microsecond edgeUs: the 4th one
        static uint64_t edgeCycle(const uint32_t edgeUs)
        {
            return static_cast<uint64_t>(edgeUs - CycleT0) * TxCyclesPerUs + 4;
        }

        piomodel::StateMachine sm;
        uint32_t lag;
    };

    // Encoded "none" for TxProgramRun::send()
    constexpr uint32_t NoEdge = 0;

} // namespace

TEST_CASE("RP2350 PIO TX program: 10 cycles per microsecond on every path, X follows TIMERAWL", "[rp2350][pio]")
{
    // A pair written in every cycle position of the microsecond, edges 3 us ahead: every path of the loop
    // (idle, wait, command, edge) runs, X must stay -TIMERAWL (checked in runToCycle())
    for (uint32_t offset = 0; offset < TxCyclesPerUs; ++offset)
    {
        TxProgramRun run(1);
        run.runToCycle(50 * TxCyclesPerUs + offset);
        const uint32_t w = run.timerawl();
        run.send(w + 3, w + 3 + BitPulseTime);
        run.runToCycle(200 * TxCyclesPerUs);
        CHECK(run.sm.outputChanges.size() == 2);
    }
}

TEST_CASE("RP2350 PIO TX program: the edges come in the 4th cycle of their microsecond, confirmation -t",
          "[rp2350][pio]")
{
    for (const uint32_t lag: {0u, 1u, 2u})
    {
        for (uint32_t offset = 0; offset < TxCyclesPerUs; ++offset)
        {
            INFO("lag " << lag << " cycles, written in cycle " << offset << " of the microsecond");
            TxProgramRun run(lag);
            run.runToCycle(20 * TxCyclesPerUs + offset);
            const uint32_t riseUs = run.timerawl() + timer_emulation::PioTargetLeadUs;
            const uint32_t fallUs = riseUs + BitPulseTime;
            run.send(riseUs, fallUs);
            run.runToCycle(100 * TxCyclesPerUs);

            REQUIRE(run.sm.outputChanges.size() == 2);
            CHECK(run.sm.outputChanges[0] == TxProgramRun::edgeCycle(riseUs));
            CHECK(run.sm.outputChanges[1] == TxProgramRun::edgeCycle(fallUs));
            CHECK(run.sm.outputChanges[1] - run.sm.outputChanges[0] == BitPulseTime * TxCyclesPerUs);
            CHECK_FALSE(run.sm.outputPin);
            REQUIRE(run.sm.rxFifo.size() == 2);
            CHECK(run.sm.rxFifo[0] == 0u - riseUs);
            CHECK(run.sm.rxFifo[1] == 0u - fallUs);
        }
    }
}

TEST_CASE("RP2350 PIO TX program: 2 us lead are enough, 1 us is not (PioTargetLeadUs = 3 keeps 1 us margin)",
          "[rp2350][pio]")
{
    uint32_t missedWithOneUs = 0;
    for (const uint32_t lag: {0u, 1u, 2u})
    {
        for (uint32_t offset = 0; offset < TxCyclesPerUs; ++offset)
        {
            for (const uint32_t leadUs: {1u, 2u})
            {
                TxProgramRun run(lag);
                run.runToCycle(20 * TxCyclesPerUs + offset);
                const uint32_t riseUs = run.timerawl() + leadUs;
                run.send(riseUs, riseUs + BitPulseTime);
                run.runToCycle(100 * TxCyclesPerUs);
                const bool exact =
                        run.sm.outputChanges.size() == 2 && run.sm.outputChanges[0] == TxProgramRun::edgeCycle(riseUs);
                if (leadUs == 2)
                {
                    INFO("lag " << lag << ", cycle " << offset);
                    CHECK(exact);
                }
                else if (!exact)
                {
                    ++missedWithOneUs; // X passed the edge time: the state machine would wait 71 minutes
                }
            }
        }
    }
    CHECK(missedWithOneUs > 0);
}

TEST_CASE("RP2350 PIO TX program: a new pair replaces the planned edges, (0, 0) cancels them", "[rp2350][pio]")
{
    SECTION("replace")
    {
        TxProgramRun run(1);
        run.runToCycle(20 * TxCyclesPerUs);
        const uint32_t w = run.timerawl();
        run.send(w + 10, w + 45);
        run.runToCycle(25 * TxCyclesPerUs + 7);
        run.send(w + 20, w + 55);
        run.runToCycle(120 * TxCyclesPerUs);
        REQUIRE(run.sm.outputChanges.size() == 2);
        CHECK(run.sm.outputChanges[0] == TxProgramRun::edgeCycle(w + 20));
        CHECK(run.sm.outputChanges[1] == TxProgramRun::edgeCycle(w + 55));
    }
    SECTION("cancel")
    {
        TxProgramRun run(1);
        run.runToCycle(20 * TxCyclesPerUs);
        const uint32_t w = run.timerawl();
        run.send(w + 10, w + 45);
        run.runToCycle(25 * TxCyclesPerUs + 3);
        run.send(NoEdge, NoEdge);
        run.runToCycle(120 * TxCyclesPerUs);
        CHECK(run.sm.outputChanges.empty());
        CHECK(run.sm.rxFifo.empty());
    }
    SECTION("the pulse end replaced while the pulse runs")
    {
        TxProgramRun run(2);
        run.runToCycle(20 * TxCyclesPerUs);
        const uint32_t w = run.timerawl();
        run.send(w + 10, w + 45);
        run.runToCycle(40 * TxCyclesPerUs + 5); // TX HIGH since w + 10
        REQUIRE(run.sm.outputPin);
        run.send(w + 30, NoEdge);
        run.runToCycle(120 * TxCyclesPerUs);
        REQUIRE(run.sm.outputChanges.size() == 2);
        CHECK(run.sm.outputChanges[1] == TxProgramRun::edgeCycle(w + 30));
        CHECK_FALSE(run.sm.outputPin);
    }
}

TEST_CASE("RP2350 PIO TX program: one word alone is no command, the pair is taken when complete", "[rp2350][pio]")
{
    TxProgramRun run(1);
    run.runToCycle(20 * TxCyclesPerUs);
    const uint32_t w = run.timerawl();
    run.sm.txFifo.push_back(0u - (w + 10));
    run.runToCycle(40 * TxCyclesPerUs); // the edge time passed: still nothing, the word waits
    CHECK(run.sm.outputChanges.empty());
    CHECK(run.sm.txFifo.size() == 1);
    run.sm.txFifo.clear();
    const uint32_t w2 = run.timerawl();
    run.send(w2 + 5, w2 + 40);
    run.runToCycle(120 * TxCyclesPerUs);
    REQUIRE(run.sm.outputChanges.size() == 2);
    CHECK(run.sm.outputChanges[0] == TxProgramRun::edgeCycle(w2 + 5));
}

TEST_CASE("RP2350 PIO TX program: a pulse start and end in the next two microseconds, the pair waits until the third",
          "[rp2350][pio]")
{
    // The CPU writes two pairs in the microsecond u, the TX FIFO is full (4 words). The state machine takes a pair
    // only in a microsecond without an edge (wait: mov y, status). Worst case: the pulse start planned before is in
    // u + 1, its end in u + 2, so the first of the new pairs is taken in the microsecond u + 3 of the state machine.
    uint32_t latestTakeUs = 0;    // microsecond of the state machine with the take, after u
    uint32_t latestCpuReadUs = 0; // TIMERAWL as the CPU reads it at the take, after u
    for (const uint32_t lag: {0u, 1u, 2u})
    {
        for (uint32_t offset = 0; offset < TxCyclesPerUs; ++offset)
        {
            INFO("lag " << lag << " cycles, written in cycle " << offset << " of the microsecond");
            TxProgramRun run(lag);
            run.runToCycle(20 * TxCyclesPerUs);
            const uint32_t w = run.timerawl();
            run.send(w + 4, w + 5);
            run.runToCycle(23 * TxCyclesPerUs - lag + offset); // the CPU reads w + 3
            const uint32_t u = run.timerawl();
            REQUIRE(u == w + 3);
            REQUIRE(run.sm.txFifo.empty()); // the pair of the pulse is planned in the state machine
            run.send(u + 20, u + 20 + BitPulseTime);
            run.send(u + 30, u + 30 + BitPulseTime);
            while (run.sm.txFifo.size() > 2)
            {
                run.runToCycle(run.sm.cycle() + 1);
            }
            // taken in u: the new pair replaces the pulse; later: after the pulse start and its end
            const uint32_t takeUs = CycleT0 + static_cast<uint32_t>((run.sm.cycle() - 1) / TxCyclesPerUs);
            latestTakeUs = std::max(latestTakeUs, takeUs - u);
            latestCpuReadUs = std::max(latestCpuReadUs, run.timerawl() - u);
        }
    }
    CHECK(latestTakeUs == 3);
    // The take comes late in the microsecond of the state machine, which starts lagCycles after the tick of TIMERAWL:
    // the CPU may read the 4th tick after u then. pioTxSend() waits for room until PioSendWaitUs ticks after u.
    CHECK(latestCpuReadUs <= latestTakeUs + 1);
    CHECK(latestCpuReadUs < static_cast<uint32_t>(timer_emulation::PioSendWaitUs));
}

TEST_CASE("RP2350 PIO RX program: one word per falling edge of the input pin", "[rp2350][pio]")
{
    loadPioPrograms();
    piomodel::StateMachine sm(timer_emulation::rxProgramInstructions, RxProgramLength, 0, RxProgramLength - 1, 0);
    sm.inputPin = false; // a low pin at the start is no edge
    for (int i = 0; i < 20; ++i)
    {
        sm.step();
    }
    CHECK(sm.rxFifo.empty());

    std::vector<uint64_t> fallCycles;
    uint32_t pushes = 0;
    // 0 bits of 35 us and a spike of one cycle, clk_sys (150 cycles per microsecond)
    const std::vector<std::pair<uint64_t, bool>> levels = {
            {100, true},    {200, false}, {200 + 35 * 150, true}, {200 + 104 * 150, false}, {200 + 139 * 150, true},
            {30000, false}, {30001, true}};
    size_t next = 0;
    while (sm.cycle() < 40000)
    {
        if (next < levels.size() && sm.cycle() == levels[next].first)
        {
            sm.inputPin = levels[next].second;
            if (!levels[next].second)
            {
                fallCycles.push_back(sm.cycle());
            }
            ++next;
        }
        const size_t before = sm.rxFifo.size();
        sm.step();
        if (sm.rxFifo.size() != before)
        {
            ++pushes;
            // pushed within 2 cycles after the edge (plus 2 cycles input synchronisation in the hardware)
            REQUIRE_FALSE(fallCycles.empty());
            CHECK(sm.cycle() - fallCycles.back() <= 2);
        }
        if (sm.rxFifo.size() > 2)
        {
            sm.rxFifo.pop_front(); // DMA drains the FIFO
        }
    }
    CHECK(fallCycles.size() == 3);
    CHECK(pushes == 3);
}

TEST_CASE("pico_sim: PIO0 drives the TX pin only with the function PIO0 and the PIO output direction",
          "[rp2350][timer][bus][pio][pico_sim]")
{
    // RP2350 datasheet, GPIO function select and PIO pin directions: the pad follows PIO0 only with FUNCSEL PIO0
    // and the output enable of PIO0 (pindirs). The bus tests see TX pulses only through this pin.
    fresh();
    const auto t0 = startBusPulse(104);
    const uint sm = static_cast<uint>(timer_emulation::pioTx.sm);
    SECTION("function PIO0 and output direction (pioTxBegin()): the pulse is on the pin")
    {
        sim::advance(300);
        CHECK(txEdges(true) == std::vector<uint64_t>{t0 + 104});
    }
    SECTION("PIO input direction: the pin is not driven")
    {
        pio_sm_set_consecutive_pindirs(pio0, sm, PIN_EIB_TX, 1, false);
        sim::advance(300);
        CHECK(sim::pinLog(PIN_EIB_TX).empty());
    }
    SECTION("function SIO: the pin follows gpio_put(), not PIO0")
    {
        gpio_set_function(PIN_EIB_TX, GPIO_FUNC_SIO);
        sim::advance(300);
        CHECK(sim::pinLog(PIN_EIB_TX).empty());
        gpio_put(PIN_EIB_TX, true);
        CHECK(txEdges(true) == std::vector<uint64_t>{sim::now()});
    }
}
