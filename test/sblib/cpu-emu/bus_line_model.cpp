/**
 * The KNX TP1 line at the bus timer of the LPC111x, driven from outside, see bus_line_model.h
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "bus_line_model.h"

#include <bus_irq_probe.h>
#include <sblib/digital_pin.h>
#include <sblib/io_pin_names.h>
#include <sblib/timer.h>

#include <algorithm>
#include <limits>

namespace
{
    constexpr uint32_t MatchChannels = 4;
    constexpr uint32_t TxChannel = 0;             //!< MAT0 drives PIN_EIB_TX (PIO1_9, CT16B1_MAT0)
    constexpr uint32_t MatchInterrupt = 1;        //!< MCR bit 3i: interrupt flag at the match
    constexpr uint32_t MatchReset = 2;            //!< MCR bit 3i+1: counter reset after the match
    constexpr uint32_t CaptureFalling = 2;        //!< CCR bit 1: CR0 loads at a falling edge of CAP0
    constexpr uint32_t CaptureInterrupt = 4;      //!< CCR bit 2: capture flag at the load of CR0
    constexpr uint32_t CaptureFlag = 16;          //!< IR bit 4: flag of CAP0
    constexpr uint32_t TcrEnable = 1;             //!< TCR bit 0: counter enabled
    constexpr uint32_t TcrMarker = 0x10;          //!< TCR bit 4, unused by the timer
    constexpr uint32_t CharacterBits = 11;        //!< start bit, 8 data bits, parity bit, stop bit
    constexpr uint32_t ParityBit = 9;             //!< position of the parity bit in a character
    constexpr uint32_t StopBit = 10;              //!< position of the stop bit in a character
    constexpr uint32_t CharacterSpacing = 13;     //!< bit times from character to character in a frame
    constexpr uint32_t AcknowledgeDelay = 15;     //!< bit times from the end of the last character to the ack
    constexpr uint32_t FrameSpacing = 50;         //!< bit times of a quiet line before a frame
    constexpr uint32_t StandardFrameOverhead = 8; //!< octets of a standard frame besides its length field value
    constexpr uint32_t LengthOctet = 5;           //!< octet with the length field of a standard frame
    constexpr uint64_t Never = std::numeric_limits<uint64_t>::max();

    /// @return The word of MASKED_ACCESS that digitalRead() reads for PIN_EIB_RX (digital_pin.h)
    volatile uint32_t& rxWord()
    {
        return gpioPorts[digitalPinToPort(PIN_EIB_RX)]->MASKED_ACCESS[digitalPinToBitMask(PIN_EIB_RX)];
    }

    /// @return true if @p value has an even number of set bits
    bool evenBits(const uint32_t value)
    {
        return __builtin_parity(value) == 0;
    }
} // namespace

BusLineModel::BusLineModel(Bus& bus, LPC_TMR_TypeDef* timer, const uint32_t width) :
    bus(bus),
    timer(timer),
    mask(static_cast<uint32_t>((uint64_t{1} << width) - 1)),
    savedTcr(timer->TCR),
    savedIr(timer->IR),
    savedRx(rxWord())
{
    anchorCounter = timer->TC & mask;
    writeCounter();
    timer->IR = 0;
    updateRxPin();
}

BusLineModel::~BusLineModel()
{
    timer->TCR = savedTcr;
    timer->IR = savedIr;
    rxWord() = savedRx;
}

void BusLineModel::transmit(const Bytes& frame)
{
    const uint64_t start = std::max(time, lastActivity + FrameSpacing * BitTime);
    for (size_t i = 0; i < frame.size(); i++)
    {
        schedule(frame[i], start + i * CharacterSpacing * BitTime);
    }
}

void BusLineModel::answerWith(const uint8_t character)
{
    answer = character;
}

void BusLineModel::run(const uint64_t microseconds)
{
    runTo(time + microseconds, false);
}

bool BusLineModel::runUntilQuiet(const uint64_t limit)
{
    return runTo(time + limit, true);
}

bool BusLineModel::runTo(const uint64_t end, const bool untilQuiet)
{
    readWrites();
    bool quiet = false;
    while (true)
    {
        const Event event = nextEvent();
        quiet = event.time == 0;
        if (quiet || event.time > end)
        {
            break;
        }
        step(event);
    }
    // The last step can end behind end: a capture runs InterruptLatency after its edge, a counter reset one tick
    // after its match. The time doesn't run back, else advanceMillis() sees a negative time since its last call.
    if (!(quiet && untilQuiet))
    {
        time = std::max(time, end);
    }
    writeCounter();
    advanceMillis();
    return quiet;
}

const std::vector<BusLineModel::Frame>& BusLineModel::sent() const
{
    return frames;
}

void BusLineModel::clearSent()
{
    frames.clear();
    frameOpen = false;
}

uint32_t BusLineModel::interrupts() const
{
    return interruptCount;
}

BusLineModel::Bytes BusLineModel::withChecksum(Bytes frame)
{
    uint8_t checksum = 0xff;
    for (const uint8_t octet: frame)
    {
        checksum ^= octet;
    }
    frame.push_back(checksum);
    return frame;
}

void BusLineModel::readWrites()
{
    if (timer->TC != written)
    {
        anchorCounter = timer->TC & mask;
        anchorTime = time;
    }
    else if ((timer->TCR & (TcrMarker | TcrEnable)) == TcrEnable)
    {
        anchorCounter = 0; // restart(): TCR = 2, then 1
        anchorTime = time;
    }
    writeCounter();
}

void BusLineModel::writeCounter()
{
    timer->TC = counterAt(time);
    written = timer->TC;
    timer->TCR = Marker;
}

uint32_t BusLineModel::counterAt(const uint64_t at) const
{
    return static_cast<uint32_t>((anchorCounter + (at - anchorTime)) & mask);
}

uint64_t BusLineModel::ticksUntil(const uint32_t counter, const uint32_t value) const
{
    const uint64_t ticks = (value - counter) & mask;
    if (ticks == 0)
    {
        return uint64_t{mask} + 1;
    }
    return ticks;
}

bool BusLineModel::pulseChannel(const uint32_t channel) const
{
    return channel == TxChannel && (timer->PWMC & (1u << channel)) && !txHigh;
}

BusLineModel::Event BusLineModel::nextEvent() const
{
    // Pulses of the other device (the end of the running one, else the start of the next one), the decoder
    Event event;
    uint64_t best = Never;
    if (!pulses.empty())
    {
        event.lineRelease = pulses.front().started;
        event.lineEdge = !event.lineRelease;
        best = std::max(time, pulses.front().start);
        if (event.lineRelease)
        {
            best = std::max(time, pulses.front().end);
        }
    }
    if (inCharacter && characterStart + CharacterBits * BitTime <= best)
    {
        event = Event();
        event.decoderEnd = true;
        best = characterStart + CharacterBits * BitTime;
    }

    // The next match that sets a flag, resets the counter or starts a pulse, none behind the first reset
    const uint32_t counter = counterAt(time);
    uint64_t reset = Never;
    for (uint32_t channel = 0; channel < MatchChannels; channel++)
    {
        if (((timer->MCR >> (3 * channel)) & MatchReset) && (&timer->MR0)[channel] <= mask)
        {
            reset = std::min(reset, ticksUntil(counter, (&timer->MR0)[channel]));
        }
    }
    uint64_t ticks = Never;
    uint32_t channels = 0;
    bool matters = false;
    for (uint32_t channel = 0; channel < MatchChannels; channel++)
    {
        const uint32_t control = (timer->MCR >> (3 * channel)) & (MatchInterrupt | MatchReset);
        const uint32_t value = (&timer->MR0)[channel];
        if ((control == 0 && !pulseChannel(channel)) || value > mask)
        {
            continue;
        }
        const uint64_t until = ticksUntil(counter, value);
        if (until > reset || (!(control & MatchReset) && until == reset) || until > ticks)
        {
            continue;
        }
        if (until < ticks)
        {
            ticks = until;
            channels = 0;
            matters = txHigh; // a reset ends the pulse
        }
        channels |= 1u << channel;
        matters = matters || (control & MatchInterrupt) || pulseChannel(channel);
    }

    // A match without effect only keeps the counter right while something else is pending
    if (channels != 0 && (matters || best != Never) && time + ticks < best)
    {
        Event match;
        match.time = time + ticks;
        match.matchMask = channels;
        return match;
    }
    if (best != Never)
    {
        event.time = best;
    }
    return event;
}

void BusLineModel::step(const Event& event)
{
    time = event.time;
    uint32_t flags = 0;
    if (event.decoderEnd)
    {
        endCharacter();
        return;
    }
    if (event.lineRelease)
    {
        lastActivity = std::max(lastActivity, pulses.front().end);
        pulses.pop_front();
        updateRxPin();
        return;
    }
    if (event.lineEdge)
    {
        if (!lineLow())
        {
            flags = lineFalls();
        }
        pulses.front().started = true;
        if (flags != 0)
        {
            time += InterruptLatency;
            interrupt(flags);
        }
        updateRxPin();
        return;
    }

    bool reset = false;
    for (uint32_t channel = 0; channel < MatchChannels; channel++)
    {
        if (!(event.matchMask & (1u << channel)))
        {
            continue;
        }
        const uint32_t control = timer->MCR >> (3 * channel);
        if (control & MatchInterrupt)
        {
            flags |= 1u << channel;
        }
        reset = reset || (control & MatchReset);
        if (pulseChannel(channel))
        {
            if (!lineLow())
            {
                flags |= lineFalls();
            }
            txHigh = true;
            ownPulse();
        }
    }
    if (reset)
    {
        time++;
        anchorCounter = 0;
        anchorTime = time;
        if (txHigh)
        {
            txHigh = false;
            lastActivity = std::max(lastActivity, time);
        }
    }
    if (flags != 0)
    {
        interrupt(flags);
    }
    updateRxPin();
    writeCounter();
}

void BusLineModel::interrupt(const uint32_t flags)
{
    advanceMillis();
    updateRxPin();
    writeCounter();
    timer->IR = flags;
    interruptCount++;
    busTimerInterrupt(bus);
    timer->IR = 0;
    readWrites();
}

uint32_t BusLineModel::lineFalls()
{
    lastActivity = std::max(lastActivity, time);
    if (!(timer->CCR & CaptureFalling))
    {
        return 0;
    }
    timer->CR0 = counterAt(time);
    if (timer->CCR & CaptureInterrupt)
    {
        return CaptureFlag;
    }
    return 0;
}

void BusLineModel::ownPulse()
{
    if (inCharacter)
    {
        const uint64_t bit = (time - characterStart + BitTime / 2) / BitTime;
        if (bit < CharacterBits)
        {
            zeroBits |= 1u << bit;
        }
        return;
    }
    if (frameOpen && time > characterStart + CharacterSpacing * BitTime + BitTime / 2)
    {
        frameOpen = false; // the frame before ended without its length
    }
    inCharacter = true;
    characterStart = time;
    zeroBits = 1;
}

void BusLineModel::endCharacter()
{
    inCharacter = false;
    uint32_t bits = 0; // data bits and parity bit
    for (uint32_t bit = 1; bit <= ParityBit; bit++)
    {
        if (!(zeroBits & (1u << bit)))
        {
            bits |= 1u << (bit - 1);
        }
    }
    const uint8_t character = bits & 0xff;
    if (!frameOpen)
    {
        frames.push_back(Frame());
        frames.back().start = characterStart;
        frameOpen = true;
    }
    Frame& frame = frames.back();
    frame.bytes.push_back(character);
    frame.parityOk = frame.parityOk && !(zeroBits & (1u << StopBit)) && evenBits(bits);

    const size_t length = frame.bytes.size();
    if (length == 1 && !(character & 0x10)) // bit 4 of the first character: clear in an acknowledge
    {
        frameOpen = false;
    }
    else if (length > LengthOctet && length == (frame.bytes[LengthOctet] & 0x0fu) + StandardFrameOverhead)
    {
        frameOpen = false;
        if (answer != 0)
        {
            schedule(answer, time + AcknowledgeDelay * BitTime);
        }
    }
}

void BusLineModel::schedule(const uint8_t character, const uint64_t start)
{
    uint32_t bits = character | (1u << (StopBit - 1)); // data bits, parity bit, stop bit, LSB first
    if (!evenBits(character))
    {
        bits |= 1u << (ParityBit - 1); // even parity over the data bits and the parity bit
    }
    for (uint32_t bit = 0; bit < CharacterBits; bit++)
    {
        if (bit != 0 && ((bits >> (bit - 1)) & 1))
        {
            continue; // a 1 bit: no pulse
        }
        const Pulse pulse{start + bit * BitTime, start + bit * BitTime + PulseTime, false};
        const auto position = std::upper_bound(pulses.begin(), pulses.end(), pulse,
                                               [](const Pulse& a, const Pulse& b) { return a.start < b.start; });
        pulses.insert(position, pulse);
        lastActivity = std::max(lastActivity, pulse.end);
    }
}

bool BusLineModel::lineLow() const
{
    return txHigh || (!pulses.empty() && pulses.front().started && time < pulses.front().end);
}

void BusLineModel::updateRxPin() const
{
    rxWord() = digitalPinToBitMask(PIN_EIB_RX);
    if (lineLow())
    {
        rxWord() = 0;
    }
}

void BusLineModel::advanceMillis()
{
    const uint64_t milliseconds = (time - millisTime) / 1000;
    millisTime += milliseconds * 1000;
    setMillis(millis() + static_cast<unsigned int>(milliseconds));
}
