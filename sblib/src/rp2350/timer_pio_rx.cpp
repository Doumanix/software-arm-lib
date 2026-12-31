/*
 *  timer_pio_rx.cpp - RP2350 emulation of the LPC11xx timers: the capture CAP0 of a bus timer (falling
 *                     edges of the RX pin of its bus) by a PIO state machine and DMA.
 *
 *  The state machine detects the falling edges of the RX pin and DMA copies the system time (TIMERAWL) of each
 *  edge. The capture value is the timer value at that time, as latched by the LPC11xx capture hardware,
 *  independent of the interrupt latency. The DMA interrupt then sets the capture flag and calls the interrupt
 *  handler of the timer. The functions take the bus (BusLine) as parameter: bus 0 (timer16_1, PIN_EIB_RX in PIO0)
 *  and the further buses (bus_extra.cpp) share them.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_emulation.h"

#include <hardware/dma.h>
#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/pio_instructions.h>

using namespace timer_emulation;

namespace timer_emulation
{
    uint16_t rxProgramInstructions[RxProgramLength];
}

namespace
{
    // Edges up to one cycle of a 16 bit timer before the last restart of its counter
    constexpr uint32_t CYCLE_16_BIT = 0x10000u;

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
     * The DMA interrupt of the RX edges of the bus raised its interrupt: the time stamp of the last falling edge.
     * Several edges before this interrupt: only the last one counts, as with the capture register.
     */
    void TIMER_RAM_FUNC(rxEdgeIrq)(BusLine& bus)
    {
        PioRx& rx = bus.rx;
        dma_irqn_acknowledge_channel(bus.rxDmaIrqIndex, static_cast<uint>(rx.stampChannel));
        const uint32_t edgeUs = rx.edgeUs;
        if (rx.hasEdge && edgeUs == rx.lastEdgeUs)
        {
            return;
        }
        rx.hasEdge = true;
        rx.lastEdgeUs = edgeUs;
        captureEventAt(bus.timerNum, CAP0, edgeUs);
    }

    // DMA interrupt of the RX edges of bus 0 (capture CAP0 of timer16_1)
    void TIMER_RAM_FUNC(pioRxIrq)()
    {
        rxEdgeIrq(busLines[0]);
    }

#if SBLIB_BUS_COUNT > 1
    // DMA interrupt of the RX edges of the further buses (EXTRA_RX_DMA_IRQ): each bus whose stamp channel raised it
    void TIMER_RAM_FUNC(extraBusRxIrq)()
    {
        for (int index = 1; index < BUS_COUNT; ++index)
        {
            BusLine& bus = busLines[index];
            const uint stamp = static_cast<uint>(bus.rx.stampChannel);
            if (bus.rx.sm >= 0 && dma_irqn_get_channel_status(bus.rxDmaIrqIndex, stamp))
            {
                rxEdgeIrq(bus);
            }
        }
    }
#endif

    // The DMA interrupt of the RX edges of the bus and its handler
    uint rxDmaIrqOf(const BusLine& bus)
    {
        return DMA_IRQ_0 + bus.rxDmaIrqIndex;
    }

    irq_handler_t rxDmaHandlerOf(const BusLine& bus)
    {
        irq_handler_t handler = pioRxIrq;
#if SBLIB_BUS_COUNT > 1
        if (rxDmaIrqOf(bus) == EXTRA_RX_DMA_IRQ)
        {
            handler = extraBusRxIrq;
        }
#endif
        return handler;
    }

    // Number of buses with a running RX edge detection on the DMA interrupt of bus (it is on while there is one)
    int runningRxCount(const BusLine& bus)
    {
        int count = 0;
        for (const BusLine& other: busLines)
        {
            if (other.rx.sm >= 0 && other.rxDmaIrqIndex == bus.rxDmaIrqIndex)
            {
                ++count;
            }
        }
        return count;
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
    // Start the RX edge detection of the bus: state machine, DMA channels and DMA interrupt
    void pioRxBegin(BusLine& bus)
    {
        PioRx& rx = bus.rx;
        rx = PioRx{};
        rx.sm = pio_claim_unused_sm(bus.pio, true);
        // The program of another bus in the same PIO block, or a copy loaded now
        const BusLine* other = otherBusIn(bus);
        if (other != nullptr)
        {
            rx.programOffset = other->rx.programOffset;
        }
        else
        {
            buildRxProgram();
            rx.programOffset = pio_add_program(bus.pio, &rxProgram);
            rx.ownProgram = true;
        }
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

        dma_irqn_acknowledge_channel(bus.rxDmaIrqIndex, stamp);
        dma_irqn_set_channel_enabled(bus.rxDmaIrqIndex, stamp, true);
        // The first bus on the DMA interrupt installs its handler
        if (runningRxCount(bus) == 1)
        {
            irq_set_exclusive_handler(rxDmaIrqOf(bus), rxDmaHandlerOf(bus));
            irq_set_enabled(rxDmaIrqOf(bus), true);
        }

        dma_channel_start(drain); // waits for the first word of the state machine
        pio_sm_set_enabled(bus.pio, sm, true);
    }

    // Stop the RX edge detection of the bus and release its resources
    void pioRxEnd(BusLine& bus)
    {
        PioRx& rx = bus.rx;
        if (rx.sm < 0)
        {
            return;
        }
        const uint sm = static_cast<uint>(rx.sm);
        const uint drain = static_cast<uint>(rx.drainChannel);
        const uint stamp = static_cast<uint>(rx.stampChannel);

        pio_sm_set_enabled(bus.pio, sm, false);
        dma_irqn_set_channel_enabled(bus.rxDmaIrqIndex, stamp, false);
        // The last bus on the DMA interrupt removes its handler
        if (runningRxCount(bus) == 1)
        {
            irq_set_enabled(rxDmaIrqOf(bus), false);
            irq_remove_handler(rxDmaIrqOf(bus), rxDmaHandlerOf(bus));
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
        dma_irqn_acknowledge_channel(bus.rxDmaIrqIndex, stamp);
        dma_channel_unclaim(drain);
        dma_channel_unclaim(stamp);

        // The program stays for another bus in the same PIO block, which removes it then
        BusLine* other = otherBusIn(bus);
        if (other != nullptr && rx.ownProgram)
        {
            other->rx.ownProgram = true;
        }
        else if (rx.ownProgram)
        {
            pio_remove_program(bus.pio, &rxProgram, static_cast<uint>(rx.programOffset));
        }
        pio_sm_unclaim(bus.pio, sm);
        rx = PioRx{};
    }

    // Discard the edges detected before: a pending DMA interrupt of an old edge finds no new edge time
    void pioRxDiscardEdges(BusLine& bus)
    {
        bus.rx.hasEdge = true;
        bus.rx.lastEdgeUs = bus.rx.edgeUs;
    }

} // namespace timer_emulation
