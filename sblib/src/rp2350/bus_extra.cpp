/*
 *  bus_extra.cpp - RP2350 emulation of the LPC11xx timers: the further KNX buses of a device (CMake option
 *                  SBLIB_BUS_COUNT, bus 1 ... SBLIB_BUS_COUNT - 1), each on a line of its own.
 *
 *  Bus 0 is the bus of the BCU: timer16_1 with PIN_EIB_TX and PIN_EIB_RX in PIO0 (timer_pio_tx.cpp,
 *  timer_pio_rx.cpp), as with one bus. A further bus has the timer TIMER_BUS1 or TIMER_BUS2 (sblib/extra_bus.h) with
 *  the pins and the PIO block that the application gives its ExtraBusTimer. It works like bus 0:
 *  - TX: a state machine with its own copy of the system time switches the TX pin at the planned edge times of the
 *    bus PWM, independent of the interrupts; the alarm interrupt of the timer takes the edge over (timer.cpp).
 *  - RX: a state machine pushes one word per falling edge of the RX pin, two DMA channels take it and copy the system
 *    time of the edge (TIMERAWL); the DMA interrupt then latches the capture CAP0 of the timer.
 *  The state machines run the programs of bus 0, which are independent of the pins (the pins come from the
 *  configuration of the state machine): in PIO0 the programs that bus 0 loaded, in another PIO block a copy that the
 *  first further bus there loads. So bus 0 begins first and ends last.
 *  The DMA interrupts of the further buses come on EXTRA_RX_DMA_IRQ (DMA_IRQ_1), bus 0 keeps its handler on DMA_IRQ_0:
 *  one handler for all further buses finds the bus by the interrupt status bit (INTS1) of its stamp channel.
 *  The functions bus*() of timer_emulation.h lead the timer emulation to the pins of bus 0 or of a further bus.
 *
 *  The code follows the one of bus 0 in timer_pio_tx.cpp and timer_pio_rx.cpp, with the PIO block, the pins and the
 *  state of the bus as parameters; see there for the reasons of each step.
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

#include <hardware/clocks.h>
#include <hardware/dma.h>
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/pio_instructions.h>
#include <hardware/sync.h>

using namespace timer_emulation;

namespace
{
    constexpr int EXTRA_BUS_COUNT = SBLIB_BUS_COUNT - 1;

    // The values of the state machine of bus 0 (timer_pio_tx.cpp): the same program needs the same timing
    constexpr uint32_t TX_SM_HZ = 1000000 * TxCyclesPerUs;
    constexpr int32_t PIO_CONFIRM_WAIT_US = 3;
    constexpr int PIO_SYNC_ATTEMPTS = 5;
    constexpr uint32_t PIO_EXEC_TICKS = 2;
    constexpr uint32_t PIO_SYNC_LEAD_US = 3 * PIO_EXEC_TICKS + 2;
    constexpr uint32_t PIO_MAX_PLANNED_PULSE_US = 200;
    constexpr uint32_t MAX_SM_DIVIDER = 0xffffu; // integer part of the clock divider of a state machine
    constexpr uint TX_FIFO_DEPTH = 4;            // words of the TX FIFO of a state machine (not joined)
    constexpr uint PAIR_WORDS = 2;               // a pair of edge times
    // The highest TX FIFO level with room for a pair
    constexpr uint ROOM_FOR_PAIR = TX_FIFO_DEPTH - PAIR_WORDS;

    // A further bus: the hardware of its line and the state of its state machines and DMA channels
    struct ExtraBus
    {
        PIO pio = nullptr; // nullptr: no ExtraBusTimer for this timer
        uint32_t rxGpio = 0;
        uint32_t txGpio = 0;
        bool ownPrograms = false; // the bus loaded the programs into its PIO block (not PIO0)
        PioTx tx;
        PioRx rx;
    };

    ExtraBus extraBuses[EXTRA_BUS_COUNT];
    pio_program_t txProgram = {};
    pio_program_t rxProgram = {};

    ExtraBus& TIMER_RAM_FUNC(extraBusOf)(const uint8_t timerNum)
    {
        return extraBuses[timerNum - FIRST_EXTRA_BUS_TIMER];
    }

    // ---- TX (as timer_pio_tx.cpp) ----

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
    void TIMER_RAM_FUNC(txExec)(const ExtraBus& bus, const uint instr)
    {
        pio_sm_exec(bus.pio, static_cast<uint>(bus.tx.sm), instr);
        waitTicks(PIO_EXEC_TICKS);
    }

    // Start the TX state machine with X = -TIMERAWL. Called with disabled interrupts.
    // @return true if the start was within the microsecond of its start time
    bool TIMER_RAM_FUNC(txStartSynchronised)(ExtraBus& bus)
    {
        const uint sm = static_cast<uint>(bus.tx.sm);
        pio_sm_set_enabled(bus.pio, sm, false);
        pio_sm_clear_fifos(bus.pio, sm);
        pio_sm_restart(bus.pio, sm);
        txExec(bus, pio_encode_set(pio_pins, 0));
        txExec(bus, pio_encode_mov(pio_isr, pio_null));
        txExec(bus, pio_encode_jmp(static_cast<uint>(bus.tx.programOffset) + TxProgramStart));
        const uint32_t startUs = nowUs() + PIO_SYNC_LEAD_US;
        pio_sm_put(bus.pio, sm, 0u - startUs);
        txExec(bus, pio_encode_pull(false, true));
        txExec(bus, pio_encode_mov(pio_x, pio_osr));
        txExec(bus, pio_encode_mov(pio_osr, pio_null));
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
    void TIMER_RAM_FUNC(txSynchronise)(ExtraBus& bus)
    {
        for (int attempt = 0; attempt < PIO_SYNC_ATTEMPTS; ++attempt)
        {
            if (txStartSynchronised(bus))
            {
                return;
            }
        }
        fatalError(); // TIMERAWL and the state machine cannot be synchronised
    }

    // Wait for room for a pair of edge times in the TX FIFO of the state machine
    void TIMER_RAM_FUNC(txWaitForRoom)(const ExtraBus& bus)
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
    void TIMER_RAM_FUNC(txSend)(const ExtraBus& bus, const uint32_t first, const uint32_t second)
    {
        txWaitForRoom(bus);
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

    // End of a pulse that starts at riseUs, as the match processing will take it (pioPulseEnd() of bus 0)
    bool TIMER_RAM_FUNC(txPulseEnd)(const uint8_t timerNum, const uint32_t now, const uint32_t riseUs, uint32_t& endUs)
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
        if (end - riseUs > PIO_MAX_PLANNED_PULSE_US)
        {
            return false;
        }
        endUs = end;
        return true;
    }

    bool TIMER_RAM_FUNC(txEndPlanned)(const ExtraBus& bus)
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

    // Give the state machine the next edges of the bus PWM (pioPlanTxEdge() of bus 0). Interrupts disabled.
    // @return microseconds until the match processing takes over the first planned edge, 0 if none is planned
    uint32_t TIMER_RAM_FUNC(txPlanEdge)(ExtraBus& bus, const uint8_t timerNum, const uint32_t now)
    {
        PioTx& tx = bus.tx;
        const TimerState& st = timers[timerNum];
        if (tx.plannedCount > 0 && static_cast<int32_t>(tx.planned[0].edgeUs - now) < PioTargetLeadUs)
        {
            return takeOverDelay(tx.planned[0].edgeUs, now);
        }

        bool wanted = false;
        uint32_t wantedUs = 0;
        bool rising = false;
        uint32_t alarmUs = 0;
        if (tx.high && !st.matchLevel[PwmStartChannel])
        {
            wanted = true;
            wantedUs = now;
        }
        else if (nextPwmEdge(timerNum, now, wantedUs, alarmUs, rising) && rising != tx.high)
        {
            wanted = true;
        }

        if (!wanted)
        {
            if (tx.plannedCount > 0 && tx.planned[0].rising)
            {
                txSend(bus, 0, 0);
                tx.plannedCount = 0;
            }
            if (tx.plannedCount == 0)
            {
                return 0;
            }
            return takeOverDelay(tx.planned[0].edgeUs, now);
        }

        uint32_t firstUs = wantedUs;
        txWaitForRoom(bus);
        const uint32_t sendUs = nowUs();
        if (tx.plannedCount > 0 && static_cast<int32_t>(tx.planned[0].edgeUs - sendUs) < PioTargetLeadUs)
        {
            return takeOverDelay(tx.planned[0].edgeUs, now);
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
        const bool withEnd = rising && txPulseEnd(timerNum, now, firstUs, secondUs);
        if (withEnd && secondUs == 0)
        {
            secondUs = 1;
        }

        const PioTxEdge& planned = tx.planned[0];
        const bool sameFirst = tx.plannedCount > 0 && planned.rising == rising && planned.wantedUs == wantedUs;
        bool sameSecond = (tx.plannedCount == 1 && !withEnd);
        if (tx.plannedCount == 2 && withEnd)
        {
            sameSecond = (tx.planned[1].edgeUs == secondUs);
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
        txSend(bus, 0u - firstUs, encodedSecond);
        tx.planned[0].edgeUs = firstUs;
        tx.planned[0].wantedUs = wantedUs;
        tx.planned[0].rising = rising;
        tx.plannedCount = 1;
        if (withEnd)
        {
            tx.planned[1].edgeUs = secondUs;
            tx.planned[1].wantedUs = secondUs;
            tx.planned[1].rising = false;
            tx.plannedCount = 2;
        }
        return takeOverDelay(firstUs, now);
    }

    // Take over the first planned edge once its time has come and check its confirmation (pioTxTakeOver() of bus 0)
    bool TIMER_RAM_FUNC(txTakeOver)(ExtraBus& bus, bool& rising, uint32_t& edgeUs, bool& confirmed)
    {
        PioTx& tx = bus.tx;
        const uint32_t entryUs = nowUs();
        if (tx.plannedCount == 0 || static_cast<int32_t>(entryUs - tx.planned[0].edgeUs) < 0)
        {
            return false;
        }
        const uint sm = static_cast<uint>(tx.sm);
        rising = tx.planned[0].rising;
        edgeUs = tx.planned[0].edgeUs;
        tx.planned[0] = tx.planned[1];
        --tx.plannedCount;

        while (pio_sm_is_rx_fifo_empty(bus.pio, sm) && static_cast<int32_t>(nowUs() - edgeUs) < PIO_CONFIRM_WAIT_US)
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
            tx.high = rising;
        }
        else
        {
            const uint32_t irqState = save_and_disable_interrupts();
            txSynchronise(bus); // TX LOW, nothing planned
            restore_interrupts(irqState);
        }
        return true;
    }

    // ---- programs shared with bus 0 ----

    // Another running further bus in the PIO block of bus, nullptr if none
    ExtraBus* otherBusIn(const ExtraBus& bus)
    {
        for (ExtraBus& other: extraBuses)
        {
            if (&other != &bus && other.pio == bus.pio && other.tx.sm >= 0)
            {
                return &other;
            }
        }
        return nullptr;
    }

    // The offsets of the TX and RX program in the PIO block of the bus: the ones of bus 0 in PIO0, of another further
    // bus in the same block, or a copy loaded now
    void takePrograms(ExtraBus& bus)
    {
        if (!pioTxRunning())
        {
            fatalError(); // bus 0 begins first: its programs are the ones of the further buses
        }
        if (bus.pio == BusPio)
        {
            bus.tx.programOffset = pioTx.programOffset;
            bus.rx.programOffset = pioRx.programOffset;
            return;
        }
        const ExtraBus* other = otherBusIn(bus);
        if (other != nullptr)
        {
            bus.tx.programOffset = other->tx.programOffset;
            bus.rx.programOffset = other->rx.programOffset;
            return;
        }
        txProgram.instructions = txProgramInstructions;
        txProgram.length = TxProgramLength;
        txProgram.origin = -1;
        rxProgram.instructions = rxProgramInstructions;
        rxProgram.length = RxProgramLength;
        rxProgram.origin = -1;
        bus.tx.programOffset = pio_add_program(bus.pio, &txProgram);
        bus.rx.programOffset = pio_add_program(bus.pio, &rxProgram);
        bus.ownPrograms = true;
    }

    // Remove the programs of the bus from its PIO block if no other further bus there uses them
    void releasePrograms(ExtraBus& bus)
    {
        if (!bus.ownPrograms)
        {
            return;
        }
        bus.ownPrograms = false;
        ExtraBus* other = otherBusIn(bus);
        if (other != nullptr)
        {
            other->ownPrograms = true; // the other bus removes them
            return;
        }
        pio_remove_program(bus.pio, &txProgram, static_cast<uint>(bus.tx.programOffset));
        pio_remove_program(bus.pio, &rxProgram, static_cast<uint>(bus.rx.programOffset));
    }

    // Start the TX state machine (pioTxBegin() of bus 0)
    void txBegin(ExtraBus& bus)
    {
        const uint32_t sysHz = clock_get_hz(clk_sys);
        if (sysHz % TX_SM_HZ != 0 || sysHz / TX_SM_HZ > MAX_SM_DIVIDER)
        {
            fatalError(); // the state machine needs an integer divider to 10 MHz
        }
        bus.tx.sm = pio_claim_unused_sm(bus.pio, true);
        const uint sm = static_cast<uint>(bus.tx.sm);
        const uint offset = static_cast<uint>(bus.tx.programOffset);

        pio_sm_config smConfig = pio_get_default_sm_config();
        sm_config_set_wrap(&smConfig, offset + TxProgramStart, offset + TxProgramWrap);
        sm_config_set_out_pins(&smConfig, bus.txGpio, 1);
        sm_config_set_set_pins(&smConfig, bus.txGpio, 1);
        sm_config_set_in_pins(&smConfig, bus.txGpio);
        sm_config_set_mov_status(&smConfig, STATUS_TX_LESSTHAN, PAIR_WORDS);
        sm_config_set_clkdiv_int_frac(&smConfig, static_cast<uint16_t>(sysHz / TX_SM_HZ), 0);
        pio_sm_init(bus.pio, sm, offset + TxProgramStart, &smConfig);
        pio_sm_set_consecutive_pindirs(bus.pio, sm, bus.txGpio, 1, true);
        pio_gpio_init(bus.pio, bus.txGpio);

        const uint32_t irqState = save_and_disable_interrupts();
        txSynchronise(bus);
        restore_interrupts(irqState);
    }

    // Stop the TX state machine, TX LOW by SIO (pioTxEnd() of bus 0)
    void txEnd(ExtraBus& bus)
    {
        const uint sm = static_cast<uint>(bus.tx.sm);
        pio_sm_set_enabled(bus.pio, sm, false);
        txExec(bus, pio_encode_set(pio_pins, 0));
        gpio_set_function(bus.txGpio, GPIO_FUNC_SIO);
        pio_sm_unclaim(bus.pio, sm);
        bus.tx.sm = -1; // the program offset stays for releasePrograms()
    }

    // ---- RX (as timer_pio_rx.cpp) ----

    // Timer value at the time of a past edge, as the LPC11xx capture register latched it (captureValueAt() of bus 0)
    uint32_t TIMER_RAM_FUNC(captureValueAt)(const uint8_t timerNum, const uint32_t edgeUs)
    {
        constexpr uint32_t CYCLE_16_BIT = 0x10000u;
        const TimerState& st = timers[timerNum];
        const uint32_t beforeChangeUs = st.cycleChangeUs - edgeUs;
        if (st.running && beforeChangeUs - 1 < CYCLE_16_BIT)
        {
            return (edgeUs - st.prevStartUs) & timerMask(timerNum);
        }
        return currentValue(timerNum, edgeUs);
    }

    // Capture event of a timer: falling edge on the capture pin at the system time edgeUs
    void TIMER_RAM_FUNC(captureEventAt)(const uint8_t timerNum, const int ch, const uint32_t edgeUs)
    {
        TimerState& st = timers[timerNum];
        if (!(st.captureModeValue[ch] & FALLING_EDGE))
        {
            return;
        }

        st.captureValue[ch] = captureValueAt(timerNum, edgeUs);
#ifdef SBLIB_BUS_MONITOR
        st.captureTimeUs[ch] = edgeUs;
#endif
        if (st.captureModeValue[ch] & INTERRUPT)
        {
            st.flags |= Timer::flagMask(static_cast<TimerCapture>(ch));
            if (st.irqEnabled)
            {
                callIrqHandler(timerNum);
            }
        }
    }

    /**
     * DMA interrupt of the RX edges of the further buses (EXTRA_RX_DMA_IRQ): each bus whose stamp channel raised it
     * (INTS1) gets the time stamp of its last falling edge. Several edges of a bus before this interrupt: only the last
     * one counts, as with the capture register.
     */
    void TIMER_RAM_FUNC(extraBusRxIrq)()
    {
        for (int index = 0; index < EXTRA_BUS_COUNT; ++index)
        {
            PioRx& rx = extraBuses[index].rx;
            if (rx.sm < 0 || !dma_channel_get_irq1_status(static_cast<uint>(rx.stampChannel)))
            {
                continue;
            }
            dma_channel_acknowledge_irq1(static_cast<uint>(rx.stampChannel));
            const uint32_t edgeUs = rx.edgeUs;
            if (rx.hasEdge && edgeUs == rx.lastEdgeUs)
            {
                continue;
            }
            rx.hasEdge = true;
            rx.lastEdgeUs = edgeUs;
            captureEventAt(static_cast<uint8_t>(FIRST_EXTRA_BUS_TIMER + index), CAP0, edgeUs);
        }
    }

    // Number of further buses with a running RX edge detection (the DMA interrupt is on while there is one)
    int runningRxCount()
    {
        int count = 0;
        for (const ExtraBus& bus: extraBuses)
        {
            if (bus.rx.sm >= 0)
            {
                ++count;
            }
        }
        return count;
    }

    // Start the RX edge detection of the bus: state machine, DMA channels and DMA interrupt (pioRxBegin() of bus 0)
    void rxBegin(ExtraBus& bus)
    {
        PioRx& rx = bus.rx;
        rx.sm = pio_claim_unused_sm(bus.pio, true);
        const uint sm = static_cast<uint>(rx.sm);
        const uint offset = static_cast<uint>(rx.programOffset);

        pio_sm_config smConfig = pio_get_default_sm_config();
        sm_config_set_wrap(&smConfig, offset, offset + RxProgramLength - 1);
        sm_config_set_in_pins(&smConfig, bus.rxGpio);
        sm_config_set_clkdiv_int_frac(&smConfig, 1, 0);
        pio_sm_init(bus.pio, sm, offset, &smConfig);

        rx.drainChannel = dma_claim_unused_channel(true);
        rx.stampChannel = dma_claim_unused_channel(true);
        const uint drain = static_cast<uint>(rx.drainChannel);
        const uint stamp = static_cast<uint>(rx.stampChannel);

        dma_channel_config drainConfig = dma_channel_get_default_config(drain);
        channel_config_set_transfer_data_size(&drainConfig, DMA_SIZE_32);
        channel_config_set_read_increment(&drainConfig, false);
        channel_config_set_write_increment(&drainConfig, false);
        channel_config_set_dreq(&drainConfig, pio_get_dreq(bus.pio, sm, false));
        channel_config_set_chain_to(&drainConfig, stamp);
        channel_config_set_high_priority(&drainConfig, true);
        dma_channel_configure(drain, &drainConfig, &rx.drainSink, &bus.pio->rxf[sm], 1, false);

        dma_channel_config stampConfig = dma_channel_get_default_config(stamp);
        channel_config_set_transfer_data_size(&stampConfig, DMA_SIZE_32);
        channel_config_set_read_increment(&stampConfig, false);
        channel_config_set_write_increment(&stampConfig, false);
        channel_config_set_dreq(&stampConfig, DREQ_FORCE);
        channel_config_set_chain_to(&stampConfig, drain);
        channel_config_set_high_priority(&stampConfig, true);
        dma_channel_configure(stamp, &stampConfig, &rx.edgeUs, &timer_hw->timerawl, 1, false);

        dma_channel_acknowledge_irq1(stamp);
        dma_channel_set_irq1_enabled(stamp, true);
        // The first further bus installs the handler of all of them
        if (runningRxCount() == 1)
        {
            irq_set_exclusive_handler(EXTRA_RX_DMA_IRQ, extraBusRxIrq);
            irq_set_enabled(EXTRA_RX_DMA_IRQ, true);
        }

        dma_channel_start(drain); // waits for the first word of the state machine
        pio_sm_set_enabled(bus.pio, sm, true);
    }

    // Stop the RX edge detection of the bus and release its resources (pioRxEnd() of bus 0)
    void rxEnd(ExtraBus& bus)
    {
        PioRx& rx = bus.rx;
        const uint sm = static_cast<uint>(rx.sm);
        const uint drain = static_cast<uint>(rx.drainChannel);
        const uint stamp = static_cast<uint>(rx.stampChannel);

        pio_sm_set_enabled(bus.pio, sm, false);
        dma_channel_set_irq1_enabled(stamp, false);
        // The last further bus removes the handler of all of them
        if (runningRxCount() == 1)
        {
            irq_set_enabled(EXTRA_RX_DMA_IRQ, false);
            irq_remove_handler(EXTRA_RX_DMA_IRQ, extraBusRxIrq);
        }
        // No chaining anymore before the abort (an aborted channel must not trigger the other one)
        dma_channel_config drainConfig = dma_get_channel_config(drain);
        channel_config_set_chain_to(&drainConfig, drain);
        dma_channel_set_config(drain, &drainConfig, false);
        dma_channel_config stampConfig = dma_get_channel_config(stamp);
        channel_config_set_chain_to(&stampConfig, stamp);
        dma_channel_set_config(stamp, &stampConfig, false);
        dma_channel_cleanup(drain);
        dma_channel_cleanup(stamp);
        dma_channel_acknowledge_irq1(stamp);
        dma_channel_unclaim(drain);
        dma_channel_unclaim(stamp);

        pio_sm_unclaim(bus.pio, sm);
        rx.sm = -1; // the program offset stays for releasePrograms()
    }

} // namespace

ExtraBusTimer::ExtraBusTimer(const uint8_t aTimerNum, const PIO pio, const uint32_t rxPin, const uint32_t txPin) :
    Timer(aTimerNum)
{
    if (aTimerNum < FIRST_EXTRA_BUS_TIMER || aTimerNum >= TimerCount)
    {
        fatalError(); // no further bus has this timer
    }
    ExtraBus& bus = extraBusOf(aTimerNum);
    bus.pio = pio;
    bus.rxGpio = digitalPinToGpio(rxPin);
    bus.txGpio = digitalPinToGpio(txPin);
}

namespace timer_emulation
{
    void busPinsBegin(const uint8_t timerNum)
    {
        if (timerNum == TIMER16_1)
        {
            // SIO output latch LOW (no pulse) for the time the pin is not driven by the state machine. The
            // direction is set by pinMode(PIN_EIB_TX, OUTPUT_MATCH).
            gpio_put(PIN_EIB_TX, false);
            pioTxBegin();
            pioRxBegin();
            return;
        }
        ExtraBus& bus = extraBusOf(timerNum);
        if (bus.pio == nullptr)
        {
            fatalError(); // the timer of a further bus is an ExtraBusTimer with the hardware of its line
        }
        gpio_put(bus.txGpio, false);
        takePrograms(bus);
        txBegin(bus);
        rxBegin(bus);
    }

    void busPinsEnd(const uint8_t timerNum)
    {
        if (timerNum == TIMER16_1)
        {
            pioTxEnd();
            pioRxEnd();
            gpio_put(PIN_EIB_TX, false);
            return;
        }
        ExtraBus& bus = extraBusOf(timerNum);
        if (bus.tx.sm < 0)
        {
            return;
        }
        rxEnd(bus);
        txEnd(bus);
        releasePrograms(bus);
        bus.tx = PioTx{};
        bus.rx = PioRx{};
        gpio_put(bus.txGpio, false);
    }

    bool TIMER_RAM_FUNC(busTxRunning)(const uint8_t timerNum)
    {
        if (timerNum == TIMER16_1)
        {
            return pioTxRunning();
        }
        return extraBusOf(timerNum).tx.sm >= 0;
    }

    uint32_t TIMER_RAM_FUNC(busPlanTxEdge)(const uint8_t timerNum, const uint32_t now)
    {
        if (timerNum == TIMER16_1)
        {
            return pioPlanTxEdge(timerNum, now);
        }
        return txPlanEdge(extraBusOf(timerNum), timerNum, now);
    }

    bool TIMER_RAM_FUNC(busTxTakeOver)(const uint8_t timerNum, bool& rising, uint32_t& edgeUs, bool& confirmed)
    {
        if (timerNum == TIMER16_1)
        {
            return pioTxTakeOver(rising, edgeUs, confirmed);
        }
        return txTakeOver(extraBusOf(timerNum), rising, edgeUs, confirmed);
    }

    bool TIMER_RAM_FUNC(busTxEndPlanned)(const uint8_t timerNum)
    {
        if (timerNum == TIMER16_1)
        {
            return pioTxEndPlanned();
        }
        return txEndPlanned(extraBusOf(timerNum));
    }

    uint32_t TIMER_RAM_FUNC(busTxFirstPlannedUs)(const uint8_t timerNum)
    {
        if (timerNum == TIMER16_1)
        {
            return pioTxFirstPlannedUs();
        }
        return extraBusOf(timerNum).tx.planned[0].edgeUs;
    }

    void busRxDiscardEdges(const uint8_t timerNum)
    {
        if (timerNum == TIMER16_1)
        {
            pioRxDiscardEdges();
            return;
        }
        PioRx& rx = extraBusOf(timerNum).rx;
        rx.hasEdge = true;
        rx.lastEdgeUs = rx.edgeUs;
    }

    uint busRxDmaIrq(const uint8_t timerNum)
    {
        uint irq = RxDmaIrq;
        if (timerNum != TIMER16_1)
        {
            irq = EXTRA_RX_DMA_IRQ;
        }
        return irq;
    }

    void busTxPinFunction(const uint32_t gpio, gpio_function_t& function)
    {
        if (gpio == digitalPinToGpio(PIN_EIB_TX))
        {
            function = GPIO_FUNC_PIO0;
            return;
        }
        for (const ExtraBus& bus: extraBuses)
        {
            if (bus.pio != nullptr && bus.txGpio == gpio)
            {
                function = static_cast<gpio_function_t>(pio_get_funcsel(bus.pio));
                return;
            }
        }
    }

} // namespace timer_emulation
