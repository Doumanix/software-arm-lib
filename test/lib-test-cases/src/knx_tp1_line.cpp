/**
 * Emulated KNX TP1 line for unit tests of Bus from the outside, see knx_tp1_line.h.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "knx_tp1_line.h"

#include <sblib/digital_pin.h>
#include <sblib/io_pin_names.h>

namespace
{
    // Registers of the LPC11xx 16-bit timer (UM10398 Rev. 12.4, chapter 18): MCR has 3 bits per match channel
    // (interrupt, reset, stop), CCR 3 bits for capture channel 0 (rising edge, falling edge, interrupt), IR has the
    // match flags in bits 0..3 and the capture flag of channel 0 in bit 4, PWMC the PWM enable of match channel n in
    // bit n. The counter has 16 bits and counts microseconds. A PWM output is set high by its match and cleared when
    // the counter is reset (p. 344).
    constexpr uint32_t MATCH_CHANNELS = 4;
    constexpr uint32_t MCR_INTERRUPT = 1;
    constexpr uint32_t MCR_RESET = 2;
    constexpr uint32_t MCR_BITS_PER_CHANNEL = 3;
    constexpr uint32_t CCR_FALLING_EDGE = 2;
    constexpr uint32_t CCR_INTERRUPT = 4;
    constexpr uint32_t IR_MATCH_0 = 1;
    constexpr uint32_t IR_CAPTURE_0 = 1 << 4;
    constexpr uint32_t PWMC_MATCH_0 = 1;
    constexpr uint64_t COUNTER_RANGE = 0x10000;
    constexpr uint64_t COUNTER_TICK = 1; // one count of the counter in us

    // Timer::restart() writes TCR = 2 (counter reset) and then TCR = 1 (counter enable). The emulated register keeps
    // only the last value, so the line marks TCR with an unused bit and takes TCR == 1 as a restart.
    constexpr uint32_t TCR_ENABLED = 1;
    constexpr uint32_t TCR_UNUSED_BIT = 0x80;
    constexpr uint32_t TCR_MARKER = TCR_UNUSED_BIT | TCR_ENABLED;

    // The interrupt handler runs a few microseconds after a falling edge, so its spike filter (bus.cpp,
    // ZERO_BIT_MIN_TIME) sees the line still low.
    constexpr uint32_t INTERRUPT_LATENCY = 5;

    // Acceptance window of a 0 bit: n bit times - 7 us .. + 33 us after the start bit (03_02_02 v01.03.03
    // 1.2.2.8, Figure 22, p. 18)
    constexpr int64_t BIT_WINDOW_EARLY = 7;
    constexpr int64_t BIT_WINDOW_LATE = 33;

    constexpr uint8_t ALL_DATA_BITS_ONE = 0xff; // a sent character before its low pulses clear data bits

    volatile uint32_t* matchRegister(const uint32_t channel)
    {
        return &(&_LPC_TMR16B1.MR0)[channel];
    }

    /** The even parity bit: 1 if the number of 1 data bits is odd */
    bool parityBitOf(const uint8_t value)
    {
        bool parity = false;
        for (uint32_t i = 0; i < KnxTp1Line::DATA_BITS; ++i)
        {
            if (value & (1 << i))
            {
                parity = !parity;
            }
        }
        return parity;
    }
} // namespace

KnxTp1Line::KnxTp1Line(Bus& aBus) :
    bus(aBus)
{
    _LPC_TMR16B1.IR = 0;
    _LPC_TMR16B1.TC = 0;
    digitalWrite(PIN_EIB_RX, true);
}

uint64_t KnxTp1Line::now() const
{
    return time;
}

bool KnxTp1Line::remoteLow(const uint64_t t) const
{
    for (const auto start : remotePulses)
    {
        if (t >= start && t < start + TP1_BIT_PULSE_TIME)
        {
            return true;
        }
    }
    return false;
}

uint64_t KnxTp1Line::nextEventIn() const
{
    const uint64_t tc = _LPC_TMR16B1.TC;
    uint64_t next = COUNTER_RANGE - tc; // overflow of the counter
    for (uint32_t c = 0; c < MATCH_CHANNELS; ++c)
    {
        const uint64_t mr = *matchRegister(c);
        if (mr >= COUNTER_RANGE)
        {
            continue;
        }
        uint64_t dt = mr - tc;
        if (mr <= tc)
        {
            dt = COUNTER_RANGE - tc + mr;
        }
        if (dt < next)
        {
            next = dt;
        }
    }
    for (const auto start : remotePulses)
    {
        for (const auto edge : {start, start + TP1_BIT_PULSE_TIME})
        {
            if (edge > time && edge - time < next)
            {
                next = edge - time;
            }
        }
    }
    return next;
}

void KnxTp1Line::handleEdges(uint32_t& flags)
{
    const bool low = output || remoteLow(time);
    if (low && !lineLow && (_LPC_TMR16B1.CCR & CCR_FALLING_EDGE))
    {
        _LPC_TMR16B1.CR0 = _LPC_TMR16B1.TC;
        if (_LPC_TMR16B1.CCR & CCR_INTERRUPT)
        {
            flags |= IR_CAPTURE_0;
        }
    }
    lineLow = low;
    digitalWrite(PIN_EIB_RX, !lineLow);
}

void KnxTp1Line::markCounter()
{
    _LPC_TMR16B1.TCR = TCR_MARKER;
    markedCounter = _LPC_TMR16B1.TC;
}

void KnxTp1Line::checkRestart()
{
    // restarted and not set to another value afterwards
    if (_LPC_TMR16B1.TCR == TCR_ENABLED && _LPC_TMR16B1.TC == markedCounter)
    {
        _LPC_TMR16B1.TC = 0;
    }
    markCounter();
}

void KnxTp1Line::callInterruptHandler(const uint32_t flags)
{
    if (flags & IR_CAPTURE_0)
    {
        _LPC_TMR16B1.TC += INTERRUPT_LATENCY;
        time += INTERRUPT_LATENCY;
    }
    _LPC_TMR16B1.IR = flags;
    markCounter();
    bus.timerInterruptHandler();
    checkRestart();
    _LPC_TMR16B1.IR = 0; // the emulated register is not cleared by writing 1 bits
}

void KnxTp1Line::advanceTime(const uint64_t dt)
{
    time += dt;
    _LPC_TMR16B1.TC = static_cast<uint32_t>((_LPC_TMR16B1.TC + dt) % COUNTER_RANGE);
}

void KnxTp1Line::advance(const uint64_t dt)
{
    advanceTime(dt);
    const uint64_t tc = _LPC_TMR16B1.TC;

    uint32_t flags = 0;
    bool reset = false;
    for (uint32_t c = 0; c < MATCH_CHANNELS; ++c)
    {
        if (*matchRegister(c) == tc)
        {
            if ((_LPC_TMR16B1.PWMC & (PWMC_MATCH_0 << c)) && !output)
            {
                output = true;
                ownPulses.push_back(time);
            }
            const uint32_t mode = _LPC_TMR16B1.MCR >> (c * MCR_BITS_PER_CHANNEL);
            if (mode & MCR_INTERRUPT)
            {
                flags |= IR_MATCH_0 << c;
            }
            if (mode & MCR_RESET)
            {
                reset = true;
            }
        }
    }

    handleEdges(flags);
    if (reset)
    {
        // the counter keeps the match value for one tick, then it is 0
        time += COUNTER_TICK;
        _LPC_TMR16B1.TC = 0;
        output = false;
        handleEdges(flags);
    }

    // The interrupt handler can change the match registers, which can change the output at once
    while (flags)
    {
        callInterruptHandler(flags);
        flags = 0;
        handleEdges(flags);
    }
}

void KnxTp1Line::run(const uint64_t microseconds)
{
    const uint64_t end = time + microseconds;
    checkRestart(); // e.g. Bus::sendTelegram() since the last run
    while (time < end)
    {
        uint64_t dt = nextEventIn();
        if (dt == 0)
        {
            dt = COUNTER_TICK;
        }
        if (time + dt > end)
        {
            dt = end - time;
            advanceTime(dt);
            markCounter();
            break;
        }
        advance(dt);
    }
}

uint64_t KnxTp1Line::send(const uint8_t* octets, const uint16_t count, const uint64_t delay)
{
    uint64_t start = time + delay;
    for (uint16_t i = 0; i < count; ++i)
    {
        remotePulses.push_back(start); // start bit
        for (uint32_t bit = 0; bit < DATA_BITS; ++bit)
        {
            if ((octets[i] & (1 << bit)) == 0)
            {
                remotePulses.push_back(start + (FIRST_DATA_BIT_INDEX + bit) * TP1_BIT_TIME);
            }
        }
        if (!parityBitOf(octets[i]))
        {
            remotePulses.push_back(start + PARITY_BIT_INDEX * TP1_BIT_TIME);
        }
        start += CHARACTER_BIT_TIMES * TP1_BIT_TIME;
    }
    return start - CHARACTER_GAP_BIT_TIMES * TP1_BIT_TIME;
}

void KnxTp1Line::sendFrameAndRun(const uint8_t* octets, const uint16_t count)
{
    const uint64_t end = send(octets, count, IDLE_BIT_TIMES * TP1_BIT_TIME);
    run(end - time + (ACK_WAIT_BIT_TIMES + CHARACTER_BIT_TIMES) * TP1_BIT_TIME);
}

std::vector<LineCharacter> KnxTp1Line::sentCharacters() const
{
    std::vector<LineCharacter> characters;
    size_t i = 0;
    while (i < ownPulses.size())
    {
        const uint64_t start = ownPulses[i];
        LineCharacter character = {start, ALL_DATA_BITS_ONE, false};
        bool parityBit = true;
        size_t j = i + 1;
        for (; j < ownPulses.size(); ++j)
        {
            const int64_t offset = static_cast<int64_t>(ownPulses[j] - start);
            if (offset > static_cast<int64_t>(STOP_BIT_INDEX * TP1_BIT_TIME) - BIT_WINDOW_EARLY)
            {
                break;
            }
            const int64_t bit = (offset + BIT_WINDOW_EARLY) / TP1_BIT_TIME;
            const int64_t deviation = offset - bit * static_cast<int64_t>(TP1_BIT_TIME);
            if (deviation < -BIT_WINDOW_EARLY || deviation > BIT_WINDOW_LATE)
            {
                continue;
            }
            if (bit >= FIRST_DATA_BIT_INDEX && bit < PARITY_BIT_INDEX)
            {
                character.value &= static_cast<uint8_t>(~(1 << (bit - FIRST_DATA_BIT_INDEX)));
            }
            else if (bit == PARITY_BIT_INDEX)
            {
                parityBit = false;
            }
        }
        character.parityValid = (parityBitOf(character.value) == parityBit);
        characters.push_back(character);
        i = j;
    }
    return characters;
}

void KnxTp1Line::clearSentCharacters()
{
    ownPulses.clear();
}

std::vector<LineCharacter> KnxTp1Line::runUntilSent(const size_t count, const uint64_t maxDuration)
{
    const uint64_t end = time + maxDuration;
    auto characters = sentCharacters();
    while (characters.size() < count && time < end)
    {
        run(TP1_BIT_TIME);
        characters = sentCharacters();
    }
    // the last character is complete after its stop bit
    run(CHARACTER_BITS * TP1_BIT_TIME);
    return sentCharacters();
}

void KnxTp1Line::acknowledge(const uint8_t character)
{
    const auto characters = sentCharacters();
    uint64_t start = time;
    if (!characters.empty())
    {
        start = characters.back().start + (CHARACTER_BITS + ACK_WAIT_BIT_TIMES) * TP1_BIT_TIME;
    }
    uint64_t delay = 0;
    if (start > time)
    {
        delay = start - time;
    }
    const uint64_t end = send(&character, 1, delay);
    run(end - time + CHARACTER_BIT_TIMES * TP1_BIT_TIME);
}
