/**
 * Unit tests of Bus::sendTelegram() with standard and L_Data_Extended frames on the emulated line: own address, check
 * octet, the characters on the line, the repetition without acknowledge and the limit of the telegram buffer
 * (KNX 03_02_02 v01.03.03 2.4.2, p. 38). Only the public interface of Bus is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "test_bus.h"

#include <sblib/eib/bus_const.h>
#include <sblib/eib/knx_lpdu.h>

#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bus_line;

    constexpr uint16_t SOURCE_SET_BY_BUS = 0x0000; // 0.0.0, the bus sets its own address

    // Source address in octets 1/2 of a standard frame and 2/3 of an extended frame (behind the control field and
    // CTRLE), and the first octet behind it (2.2.4.1, 2.2.5.1)
    constexpr uint16_t STANDARD_SOURCE = LPDU_CONTROL_FIELD_LENGTH;
    constexpr uint16_t EXTENDED_SOURCE = STANDARD_SOURCE + LPDU_EXTENDED_HEADER_LENGTH - LPDU_STANDARD_HEADER_LENGTH;
    constexpr uint16_t STANDARD_BEHIND_SOURCE = STANDARD_SOURCE + LPDU_ADDRESS_LENGTH;
    constexpr uint16_t EXTENDED_BEHIND_SOURCE = EXTENDED_SOURCE + LPDU_ADDRESS_LENGTH;

    // Octets behind the telegram buffer, they must stay unchanged
    constexpr uint16_t GUARD_OCTETS = 16;
    constexpr uint8_t GUARD_VALUE = 0xa5;
    constexpr uint16_t BUFFER_SIZE = TelegramBufferSize + GUARD_OCTETS;

    // Upper bound for the time until a frame is on the line: the idle line before it and its characters
    constexpr uint64_t IDLE_TIME = KnxTp1Line::IDLE_BIT_TIMES * KnxTp1Line::TP1_BIT_TIME;

    uint64_t sendDuration(const uint16_t characters)
    {
        return IDLE_TIME +
               static_cast<uint64_t>(characters) * KnxTp1Line::CHARACTER_BIT_TIMES * KnxTp1Line::TP1_BIT_TIME;
    }

    void requireGuardUnchanged(const uint8_t* buffer)
    {
        for (uint16_t i = TelegramBufferSize; i < BUFFER_SIZE; ++i)
        {
            REQUIRE(buffer[i] == GUARD_VALUE);
        }
    }

    /** The characters on the line are the frame with correct parity, the last one is its check octet */
    void requireOnLine(const std::vector<LineCharacter>& sent, const uint8_t* frame, const uint16_t count)
    {
        REQUIRE(sent.size() == count);
        for (uint16_t i = 0; i < count; ++i)
        {
            INFO("character " << i);
            REQUIRE(sent[i].parityValid);
            REQUIRE(sent[i].value == frame[i]);
        }
        const uint16_t octetsBeforeCheckOctet = count - LPDU_CHECKSUM_LENGTH;
        REQUIRE(frame[octetsBeforeCheckOctet] == checkOctet(frame, octetsBeforeCheckOctet));
    }

    /** @return A standard frame 0.0.0 -> 0/0/100 with one data octet without the check octet (2.2.4.1, p. 27) */
    Frame standardGroupFrame()
    {
        return standardFrame(SOURCE_SET_BY_BUS, GROUP, ADDRESS_TYPE_GROUP, SHORT_APDU_LENGTH, SHORT_APDU_LENGTH);
    }

    /** @return An extended frame 0.0.0 -> 0/0/100 with EFF 0000b without the check octet (2.2.5.1, p. 29) */
    Frame extendedGroupFrame(const uint8_t lengthField, const uint16_t dataOctets)
    {
        return extendedFrame(SOURCE_SET_BY_BUS, GROUP, ADDRESS_TYPE_GROUP, LPDU_EXTENDED_FRAME_FORMAT_STANDARD,
                             lengthField, dataOctets);
    }

    /**
     * Copy the octets to the start of the buffer.
     *
     * @return The number of octets
     */
    uint16_t copyToBuffer(uint8_t* buffer, const Frame& octets)
    {
        memcpy(buffer, octets.data(), octets.size());
        return static_cast<uint16_t>(octets.size());
    }

} // namespace

TEST_CASE("Bus send: a standard frame gets the own address and the check octet", "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    uint8_t buffer[BUFFER_SIZE];
    memset(buffer, GUARD_VALUE, BUFFER_SIZE);

    // Group frame to 0/0/100, the source 0.0.0 is replaced by the own address in octets 1/2 (2.2.4.1, p. 27)
    const Frame frame = standardGroupFrame();
    const uint16_t frameLength = copyToBuffer(buffer, frame);
    const uint16_t characters = frameLength + LPDU_CHECKSUM_LENGTH;

    t.bus.sendTelegram(buffer, frameLength);
    const auto sent = t.line.runUntilSent(characters, sendDuration(characters));

    REQUIRE(senderAddress(buffer) == OWN_ADDRESS);
    REQUIRE(memcmp(buffer, frame.data(), STANDARD_SOURCE) == 0);
    REQUIRE(memcmp(buffer + STANDARD_BEHIND_SOURCE, frame.data() + STANDARD_BEHIND_SOURCE,
                   frameLength - STANDARD_BEHIND_SOURCE) == 0);
    requireOnLine(sent, buffer, characters);

    t.line.acknowledge(SB_BUS_ACK);
    REQUIRE(t.callback.finishedCount == 1);
    REQUIRE(t.callback.lastSuccessful);
    requireGuardUnchanged(buffer);
}

TEST_CASE("Bus send: an extended frame gets the own address in octets 2/3", "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    uint8_t buffer[BUFFER_SIZE];
    memset(buffer, GUARD_VALUE, BUFFER_SIZE);
    Frame frame;

    SECTION("one data octet")
    {
        frame = extendedGroupFrame(SHORT_APDU_LENGTH, SHORT_APDU_LENGTH);
    }

    SECTION("the frame fills the telegram buffer")
    {
        frame = extendedGroupFrame(EXTENDED_DATA_OCTETS_FILLING_BUFFER, EXTENDED_DATA_OCTETS_FILLING_BUFFER);
        REQUIRE(frame.size() + LPDU_CHECKSUM_LENGTH == TelegramBufferSize);
    }

    const uint16_t length = copyToBuffer(buffer, frame);
    const uint16_t characters = length + LPDU_CHECKSUM_LENGTH;

    t.bus.sendTelegram(buffer, length);
    const auto sent = t.line.runUntilSent(characters, sendDuration(characters));

    // Source in octets 2/3 (2.2.5.4, p. 30), control field and CTRLE in octets 0/1 unchanged
    REQUIRE(senderAddress(buffer) == OWN_ADDRESS);
    REQUIRE(memcmp(buffer, frame.data(), EXTENDED_SOURCE) == 0);
    REQUIRE(memcmp(buffer + EXTENDED_BEHIND_SOURCE, frame.data() + EXTENDED_BEHIND_SOURCE,
                   length - EXTENDED_BEHIND_SOURCE) == 0);
    requireOnLine(sent, buffer, characters);

    t.line.acknowledge(SB_BUS_ACK);
    REQUIRE(t.callback.finishedCount == 1);
    REQUIRE(t.callback.lastSuccessful);
    requireGuardUnchanged(buffer);
}

TEST_CASE("Bus send: an extended frame at the buffer end is repeated with the repeat flag", "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    uint8_t buffer[BUFFER_SIZE];
    memset(buffer, GUARD_VALUE, BUFFER_SIZE);
    const Frame frame = extendedGroupFrame(EXTENDED_DATA_OCTETS_FILLING_BUFFER, EXTENDED_DATA_OCTETS_FILLING_BUFFER);
    const uint16_t length = copyToBuffer(buffer, frame);
    constexpr uint16_t COUNT = TelegramBufferSize;

    t.bus.sendTelegram(buffer, length);
    const auto first = t.line.runUntilSent(COUNT, sendDuration(COUNT));
    REQUIRE(first.size() == COUNT);
    REQUIRE_FALSE(isRepeated(&first.front().value));

    // No acknowledge: the frame is sent again, marked as repeated, with the check octet corrected
    t.line.clearSentCharacters();
    const auto repeated = t.line.runUntilSent(COUNT, sendDuration(COUNT));
    REQUIRE(isRepeated(buffer));
    requireOnLine(repeated, buffer, COUNT);

    t.line.acknowledge(SB_BUS_ACK);
    REQUIRE(t.callback.finishedCount == 1);
    REQUIRE(t.callback.lastSuccessful);
    requireGuardUnchanged(buffer);
}

TEST_CASE("Bus send: a frame that does not fit into the telegram buffer is not sent", "[SBLIB][KNX][Bus]")
{
    // A length field of 255 or more is not sent, confirmed with not_ok (2.4.2, p. 38)
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    uint8_t buffer[BUFFER_SIZE];
    memset(buffer, GUARD_VALUE, BUFFER_SIZE);
    uint16_t length = 0;

    SECTION("the given length leaves no room for the check octet")
    {
        const Frame frame =
                extendedGroupFrame(EXTENDED_DATA_OCTETS_FILLING_BUFFER, EXTENDED_DATA_OCTETS_FILLING_BUFFER);
        const uint16_t frameLength = copyToBuffer(buffer, frame);
        length = frameLength + LPDU_CHECKSUM_LENGTH;
    }

    SECTION("the length field 255")
    {
        // The given length fits, the bus would send the octets announced by the length field
        length = copyToBuffer(buffer, extendedGroupFrame(LENGTH_FIELD_ESCAPE, SHORT_APDU_LENGTH));
    }

    uint8_t bufferBefore[BUFFER_SIZE];
    memcpy(bufferBefore, buffer, BUFFER_SIZE);

    t.bus.sendTelegram(buffer, length);
    REQUIRE(t.callback.finishedCount == 1);
    REQUIRE_FALSE(t.callback.lastSuccessful);

    constexpr uint16_t FIRST_CHARACTER = 1; // long enough for the first character of a frame
    t.line.run(sendDuration(FIRST_CHARACTER));
    REQUIRE(t.line.sentCharacters().empty());
    REQUIRE_FALSE(t.bus.sendingFrame());
    REQUIRE(memcmp(buffer, bufferBefore, BUFFER_SIZE) == 0);
}
