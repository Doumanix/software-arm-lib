/*
 *  timer_pio_rx.cpp - RP2350 emulation of the LPC11xx timers: the capture CAP0 of the bus timer (falling
 *                     edges of PIN_EIB_RX) by a PIO state machine and DMA.
 *
 *  The state machine detects the falling edges of PIN_EIB_RX and DMA copies the system time (TIMERAWL) of each
 *  edge. The capture value is the timer value at that time, as latched by the LPC11xx capture hardware,
 *  independent of the interrupt latency. The DMA interrupt then sets the capture flag and calls the interrupt
 *  handler of the timer.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_emulation.h"
#include "sblib/io_pin_names.h"

#include <hardware/dma.h>
#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/pio_instructions.h>

using namespace timer_emulation;

namespace
{
    /**
     * RX by PIO and DMA: the state machine pushes one word per falling edge of PIN_EIB_RX. DMA channel
     * drainChannel takes it from the RX FIFO and triggers stampChannel, which copies TIMERAWL to edgeUs and
     * triggers drainChannel again. The end of stampChannel raises RxDmaIrq.
     */
    struct PioRx
    {
        int sm = -1;
        int programOffset = -1;
        int drainChannel = -1;
        int stampChannel = -1;
        uint32_t drainSink = 0;       // the words of the RX FIFO (not used)
        volatile uint32_t edgeUs = 0; // system time of the last falling edge, written by DMA
        bool hasEdge = false;         // lastEdgeUs is valid
        uint32_t lastEdgeUs = 0;      // the last edge time processed
    };

    PioRx pioRx;

    // RX program: one word into the RX FIFO per falling edge of the input pin
    constexpr uint RxProgramLength = 3;
    uint16_t rxProgramInstructions[RxProgramLength];
    pio_program_t rxProgram = {};

    /**
     * Timer value at the time of a past edge, as the LPC11xx capture register latched it: also if the counter
     * started a new cycle (RESET, value(), restart()) between the edge and now.
     */
    uint32_t TIMER_RAM_FUNC(captureValueAt)(const uint8_t timerNum, const uint32_t edgeUs)
    {
        const TimerState& st = timers[timerNum];
        const uint32_t beforeChangeUs = st.cycleChangeUs - edgeUs;
        // Edge up to one 16 bit cycle before the last restart of the counter: value of the cycle before
        if (st.running && beforeChangeUs - 1 < 0x10000u)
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
        if (st.captureModeValue[ch] & INTERRUPT)
        {
            st.flags |= Timer::flagMask(static_cast<TimerCapture>(ch));
            if (st.irqEnabled)
            {
                callIrqHandler(timerNum);
            }
        }
    }

    // DMA interrupt of the RX edges (capture CAP0 of timer16_1): the time stamp of the last falling edge
    void TIMER_RAM_FUNC(pioRxIrq)()
    {
        dma_channel_acknowledge_irq0(static_cast<uint>(pioRx.stampChannel));
        const uint32_t edgeUs = pioRx.edgeUs;
        // Several edges before this interrupt: only the last one counts, as with the capture register
        if (pioRx.hasEdge && edgeUs == pioRx.lastEdgeUs)
        {
            return;
        }
        pioRx.hasEdge = true;
        pioRx.lastEdgeUs = edgeUs;
        captureEventAt(TIMER16_1, CAP0, edgeUs);
    }

    void buildRxProgram()
    {
        rxProgramInstructions[0] = static_cast<uint16_t>(pio_encode_wait_pin(true, 0));  // wait for HIGH
        rxProgramInstructions[1] = static_cast<uint16_t>(pio_encode_wait_pin(false, 0)); // falling edge
        rxProgramInstructions[2] = static_cast<uint16_t>(pio_encode_push(false, false)); // one word, no stall
        rxProgram.instructions = rxProgramInstructions;
        rxProgram.length = RxProgramLength;
        rxProgram.origin = -1;
    }

} // namespace

namespace timer_emulation
{
    // Start the RX edge detection: state machine, DMA channels and DMA interrupt
    void pioRxBegin()
    {
        pioRx = PioRx{};
        buildRxProgram();
        pioRx.sm = pio_claim_unused_sm(BusPio, true);
        pioRx.programOffset = pio_add_program(BusPio, &rxProgram);
        const uint sm = static_cast<uint>(pioRx.sm);
        const uint offset = static_cast<uint>(pioRx.programOffset);

        pio_sm_config smConfig = pio_get_default_sm_config();
        sm_config_set_wrap(&smConfig, offset, offset + RxProgramLength - 1);
        sm_config_set_in_pins(&smConfig, PIN_EIB_RX);
        sm_config_set_clkdiv_int_frac(&smConfig, 1, 0);
        pio_sm_init(BusPio, sm, offset, &smConfig);

        pioRx.drainChannel = dma_claim_unused_channel(true);
        pioRx.stampChannel = dma_claim_unused_channel(true);
        const uint drain = static_cast<uint>(pioRx.drainChannel);
        const uint stamp = static_cast<uint>(pioRx.stampChannel);

        dma_channel_config drainConfig = dma_channel_get_default_config(drain);
        channel_config_set_transfer_data_size(&drainConfig, DMA_SIZE_32);
        channel_config_set_read_increment(&drainConfig, false);
        channel_config_set_write_increment(&drainConfig, false);
        channel_config_set_dreq(&drainConfig, pio_get_dreq(BusPio, sm, false));
        channel_config_set_chain_to(&drainConfig, stamp);
        channel_config_set_high_priority(&drainConfig, true);
        dma_channel_configure(drain, &drainConfig, &pioRx.drainSink, &BusPio->rxf[sm], 1, false);

        dma_channel_config stampConfig = dma_channel_get_default_config(stamp);
        channel_config_set_transfer_data_size(&stampConfig, DMA_SIZE_32);
        channel_config_set_read_increment(&stampConfig, false);
        channel_config_set_write_increment(&stampConfig, false);
        channel_config_set_dreq(&stampConfig, DREQ_FORCE);
        channel_config_set_chain_to(&stampConfig, drain);
        channel_config_set_high_priority(&stampConfig, true);
        dma_channel_configure(stamp, &stampConfig, &pioRx.edgeUs, &timer_hw->timerawl, 1, false);

        dma_channel_acknowledge_irq0(stamp);
        dma_channel_set_irq0_enabled(stamp, true);
        irq_set_exclusive_handler(RxDmaIrq, pioRxIrq);
        irq_set_enabled(RxDmaIrq, true);

        dma_channel_start(drain); // waits for the first word of the state machine
        pio_sm_set_enabled(BusPio, sm, true);
    }

    // Stop the RX edge detection and release its resources
    void pioRxEnd()
    {
        if (pioRx.sm < 0)
        {
            return;
        }
        const uint sm = static_cast<uint>(pioRx.sm);
        const uint drain = static_cast<uint>(pioRx.drainChannel);
        const uint stamp = static_cast<uint>(pioRx.stampChannel);

        pio_sm_set_enabled(BusPio, sm, false);
        irq_set_enabled(RxDmaIrq, false);
        irq_remove_handler(RxDmaIrq, pioRxIrq);
        // No chaining anymore before the abort (an aborted channel must not trigger the other one)
        dma_channel_config drainConfig = dma_get_channel_config(drain);
        channel_config_set_chain_to(&drainConfig, drain);
        dma_channel_set_config(drain, &drainConfig, false);
        dma_channel_config stampConfig = dma_get_channel_config(stamp);
        channel_config_set_chain_to(&stampConfig, stamp);
        dma_channel_set_config(stamp, &stampConfig, false);
        dma_channel_cleanup(drain);
        dma_channel_cleanup(stamp);
        dma_channel_unclaim(drain);
        dma_channel_unclaim(stamp);

        pio_remove_program(BusPio, &rxProgram, static_cast<uint>(pioRx.programOffset));
        pio_sm_unclaim(BusPio, sm);
        pioRx = PioRx{};
    }

    // Discard the edges detected before: a pending DMA interrupt of an old edge finds no new edge time
    void pioRxDiscardEdges()
    {
        pioRx.hasEdge = true;
        pioRx.lastEdgeUs = pioRx.edgeUs;
    }

} // namespace timer_emulation
