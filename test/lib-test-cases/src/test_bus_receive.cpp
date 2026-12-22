/**
 * Unit tests of Bus when receiving standard and L_Data_Extended frames from the emulated line: frame check,
 * acknowledge and passing the frame on (KNX 03_02_02 v01.03.03 2.4.2, pp. 38-39). Only the public interface of Bus
 * is used: frames go in as signals on the line, the received telegram (telegram, telegramLen) and the acknowledge
 * character on the line come out.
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

    constexpr uint16_t REMOTE_ADDRESS = 0x1102;  // 1.1.2
    constexpr uint16_t FOREIGN_ADDRESS = 0x1166; // 1.1.102
    constexpr uint16_t BROADCAST = 0x0000;       // group address 0/0/0

    // EFF 0100b in bits 0..3 of CTRLE, not 0000b (2.2.5.3, Figure 34, p. 29)
    constexpr uint8_t EFF_ZONE_ADDRESSED = 0x04;

    // Number of octets including the check octet (2.4.2, p. 38)
    constexpr uint16_t STANDARD_FRAME_MIN_LENGTH = LPDU_STANDARD_HEADER_LENGTH + LPDU_CHECKSUM_LENGTH;
    constexpr uint16_t STANDARD_FRAME_MAX_LENGTH =
            LPDU_STANDARD_HEADER_LENGTH + LPDU_STANDARD_MAX_APDU_LENGTH + LPDU_CHECKSUM_LENGTH;
    constexpr uint16_t EXTENDED_FRAME_MIN_LENGTH = LPDU_EXTENDED_HEADER_LENGTH + LPDU_CHECKSUM_LENGTH;

    constexpr uint8_t OCTET_BEHIND_CHECK_OCTET = 0x55; // any value
    constexpr uint8_t CHANGED_BIT = 0x01;              // a bit of the last octet before the check octet

    /** @return A standard frame from the remote device to the own address without the check octet */
    Frame standardFrameToOwnAddress(const uint8_t lengthField, const uint16_t dataOctets)
    {
        return standardFrame(REMOTE_ADDRESS, OWN_ADDRESS, ADDRESS_TYPE_PHYSICAL, lengthField, dataOctets);
    }

    /** @return An extended frame from the remote device to the own address with EFF 0000b without the check octet */
    Frame extendedFrameToOwnAddress(const uint8_t lengthField, const uint16_t dataOctets)
    {
        return extendedFrame(REMOTE_ADDRESS, OWN_ADDRESS, ADDRESS_TYPE_PHYSICAL, LPDU_EXTENDED_FRAME_FORMAT_STANDARD,
                             lengthField, dataOctets);
    }

    /** Extended frame to the own address with EFF 0000b and a length field that matches the data octets */
    Frame extendedFrameToOwnAddress(const uint16_t dataOctets)
    {
        return extendedFrameToOwnAddress(static_cast<uint8_t>(dataOctets), dataOctets);
    }

    /** @return An extended frame from the remote device with one data octet without the check octet */
    Frame shortExtendedFrame(const uint16_t destination, const uint8_t addressType,
                             const uint8_t eff = LPDU_EXTENDED_FRAME_FORMAT_STANDARD)
    {
        return extendedFrame(REMOTE_ADDRESS, destination, addressType, eff, SHORT_APDU_LENGTH, SHORT_APDU_LENGTH);
    }

    /** Send a frame including its check octet from the remote device */
    void sendFrame(BusOnLine& t, const LineOctets& frame)
    {
        t.line.sendFrameAndRun(frame.data(), static_cast<uint16_t>(frame.size()));
    }

    void requireAcknowledged(const BusOnLine& t)
    {
        const auto sent = t.line.sentCharacters();
        REQUIRE(sent.size() == 1);
        REQUIRE(sent.front().value == SB_BUS_ACK);
        REQUIRE(sent.front().parityValid);
    }

    /** The upper layer gets the number of received octets, not the length field (2.4.2, Example 1, p. 38) */
    void requirePassedOn(const BusOnLine& t, const LineOctets& frame)
    {
        const auto count = static_cast<uint16_t>(frame.size());
        REQUIRE(t.bus.telegramReceived());
        REQUIRE(t.bus.telegramLen == count);
        REQUIRE(memcmp(t.bus.telegram, frame.data(), count) == 0);
    }

    void requirePassedOnAndAcknowledged(const BusOnLine& t, const LineOctets& frame)
    {
        requirePassedOn(t, frame);
        requireAcknowledged(t);
    }

    void requireNotAcknowledged(const BusOnLine& t)
    {
        REQUIRE_FALSE(t.bus.telegramReceived());
        REQUIRE(t.line.sentCharacters().empty());
    }

} // namespace

TEST_CASE("Bus receive: a correct standard frame to the own address is acknowledged and passed on",
          "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    LineOctets frame;

    SECTION("8 octets, the shortest standard frame")
    {
        frame = withCheckOctet(standardFrameToOwnAddress(EMPTY_APDU_LENGTH, EMPTY_APDU_LENGTH));
        REQUIRE(frame.size() == STANDARD_FRAME_MIN_LENGTH);
    }

    SECTION("23 octets, the longest standard frame")
    {
        frame = withCheckOctet(standardFrameToOwnAddress(LPDU_STANDARD_MAX_APDU_LENGTH, LPDU_STANDARD_MAX_APDU_LENGTH));
        REQUIRE(frame.size() == STANDARD_FRAME_MAX_LENGTH);
    }

    SECTION("the length field does not match the received octets")
    {
        frame = withCheckOctet(standardFrameToOwnAddress(LPDU_STANDARD_MAX_APDU_LENGTH, SHORT_APDU_LENGTH));
    }

    sendFrame(t, frame);
    requirePassedOnAndAcknowledged(t, frame);
}

TEST_CASE("Bus receive: a standard frame with a wrong number of octets is not acknowledged", "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    LineOctets frame;

    SECTION("7 octets")
    {
        // without the TPCI octet, the check octet follows octet 5
        Frame octets = standardFrameToOwnAddress(EMPTY_APDU_LENGTH, EMPTY_APDU_LENGTH);
        octets.pop_back();
        frame = withCheckOctet(octets);
    }

    SECTION("24 octets")
    {
        frame = withCheckOctet(
                standardFrameToOwnAddress(LPDU_STANDARD_MAX_APDU_LENGTH, LPDU_STANDARD_MAX_APDU_LENGTH + 1));
        REQUIRE(frame.size() == STANDARD_FRAME_MAX_LENGTH + 1);
    }

    sendFrame(t, frame);
    requireNotAcknowledged(t);
}

TEST_CASE("Bus receive: a correct extended frame to the own address is acknowledged and passed on",
          "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    LineOctets frame;

    SECTION("9 octets, the shortest extended frame")
    {
        frame = withCheckOctet(extendedFrameToOwnAddress(EMPTY_APDU_LENGTH));
        REQUIRE(frame.size() == EXTENDED_FRAME_MIN_LENGTH);
    }

    SECTION("the frame fills the telegram buffer")
    {
        frame = withCheckOctet(extendedFrameToOwnAddress(EXTENDED_DATA_OCTETS_FILLING_BUFFER));
        REQUIRE(frame.size() == TelegramBufferSize);
    }

    sendFrame(t, frame);
    requirePassedOnAndAcknowledged(t, frame);
}

TEST_CASE("Bus receive: the length field of an extended frame is not checked", "[SBLIB][KNX][Bus]")
{
    // 2.4.2, Example 1 (p. 38): for the acknowledge it is not checked whether the length field matches the length
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    uint8_t lengthField = 0;
    constexpr uint16_t DATA_OCTETS = SHORT_APDU_LENGTH;

    SECTION("length field above the received octets")
    {
        lengthField = DATA_OCTETS + 1;
    }

    SECTION("length field below the received octets")
    {
        lengthField = DATA_OCTETS - 1;
    }

    SECTION("length field 255, the escape code")
    {
        lengthField = LENGTH_FIELD_ESCAPE;
    }

    const LineOctets frame = withCheckOctet(extendedFrameToOwnAddress(lengthField, DATA_OCTETS));
    sendFrame(t, frame);
    requirePassedOnAndAcknowledged(t, frame);

    // The upper layer must not take the length from the length field: telegramLen ends at the check octet
    REQUIRE(t.bus.telegramLen == EXTENDED_FRAME_MIN_LENGTH + DATA_OCTETS);
    REQUIRE(t.bus.telegramLen != telegramSize(t.bus.telegram) + LPDU_CHECKSUM_LENGTH);
}

TEST_CASE("Bus receive: an extended frame is not acknowledged and not passed on", "[SBLIB][KNX][Bus]")
{
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    LineOctets frame;

    SECTION("8 octets, without the TPCI octet")
    {
        Frame octets = extendedFrameToOwnAddress(EMPTY_APDU_LENGTH);
        octets.pop_back();
        frame = withCheckOctet(octets);
    }

    SECTION("extended frame format not 0000b, an unknown frame format (KNX 03_03_02 v01.03.02 2.2.4, p. 10)")
    {
        // to the broadcast address, which the bus acknowledges with EFF 0000b
        frame = withCheckOctet(shortExtendedFrame(BROADCAST, ADDRESS_TYPE_GROUP, EFF_ZONE_ADDRESSED));
    }

    SECTION("more octets than the telegram buffer holds, the octet behind the check octet is not stored")
    {
        // A correct frame that fills the buffer and one more octet
        frame = withCheckOctet(extendedFrameToOwnAddress(EXTENDED_DATA_OCTETS_FILLING_BUFFER));
        REQUIRE(frame.size() == TelegramBufferSize);
        frame.push_back(OCTET_BEHIND_CHECK_OCTET);
    }

    SECTION("a correct frame longer than the telegram buffer (2.4.2, p. 39)")
    {
        // The check octet covers all octets, the frame exceeds the reception capabilities of the bus
        frame = withCheckOctet(extendedFrameToOwnAddress(EXTENDED_DATA_OCTETS_FILLING_BUFFER + 1));
        REQUIRE(frame.size() == TelegramBufferSize + 1);
    }

    sendFrame(t, frame);
    requireNotAcknowledged(t);
}

TEST_CASE("Bus receive: a frame with a wrong control field is not acknowledged and not passed on",
          "[SBLIB][KNX][Bus]")
{
    // An L_Data frame has bit 6 (poll data frame) and bits 0 and 1 of the control field cleared (2.2.2, Figure 28,
    // p. 26); a correct frame meets 2.5.3 (2.4.2, p. 38)
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    Frame octets;
    uint8_t wrongBits = 0;

    SECTION("standard frame, poll data frame")
    {
        octets = standardFrameToOwnAddress(SHORT_APDU_LENGTH, SHORT_APDU_LENGTH);
        wrongBits = SB_TEL_DATA_FRAME_FLAG;
    }

    SECTION("standard frame, bit 0 set")
    {
        octets = standardFrameToOwnAddress(SHORT_APDU_LENGTH, SHORT_APDU_LENGTH);
        wrongBits = SB_TEL_NULL_FLAG;
    }

    SECTION("extended frame, poll data frame")
    {
        octets = extendedFrameToOwnAddress(SHORT_APDU_LENGTH);
        wrongBits = SB_TEL_DATA_FRAME_FLAG;
    }

    SECTION("extended frame, bit 1 set")
    {
        octets = extendedFrameToOwnAddress(SHORT_APDU_LENGTH);
        wrongBits = SB_TEL_ACK_REQ_FLAG;
    }

    // the control field is the first octet of both formats
    octets.front() |= wrongBits;
    sendFrame(t, withCheckOctet(octets));
    requireNotAcknowledged(t);
}

TEST_CASE("Bus receive: destination address and address type of an extended frame", "[SBLIB][KNX][Bus]")
{
    // The bus is addressed as for a standard frame (2.4.2, p. 38)
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);

    SECTION("a physical address of another device is not acknowledged")
    {
        sendFrame(t, withCheckOctet(shortExtendedFrame(FOREIGN_ADDRESS, ADDRESS_TYPE_PHYSICAL)));
        requireNotAcknowledged(t);
    }

    SECTION("a group address not in the address table is not acknowledged")
    {
        sendFrame(t, withCheckOctet(shortExtendedFrame(GROUP, ADDRESS_TYPE_GROUP)));
        requireNotAcknowledged(t);
    }

    SECTION("the broadcast address is acknowledged")
    {
        const LineOctets frame = withCheckOctet(shortExtendedFrame(BROADCAST, ADDRESS_TYPE_GROUP));
        sendFrame(t, frame);
        requirePassedOnAndAcknowledged(t, frame);
    }
}

TEST_CASE("Bus receive: with disabled transport layer an extended frame to another device is passed on",
          "[SBLIB][KNX][Bus]")
{
    // The application handles all frames by itself, e.g. an interface application (bus.cpp, handleTelegram())
    BusOnLine t(OWN_ADDRESS, BCU_STATUS_LINK_LAYER);
    const LineOctets frame = withCheckOctet(shortExtendedFrame(FOREIGN_ADDRESS, ADDRESS_TYPE_PHYSICAL));
    sendFrame(t, frame);
    requirePassedOn(t, frame);
}

TEST_CASE("Bus receive: with disabled link layer a frame is not acknowledged", "[SBLIB][KNX][Bus]")
{
    // The acknowledge is sent only in the normal link layer mode, not in bus monitor mode (bus.cpp, handleTelegram())
    BusOnLine t(OWN_ADDRESS, BCU_STATUS_TRANSPORT_LAYER);

    sendFrame(t, withCheckOctet(extendedFrameToOwnAddress(SHORT_APDU_LENGTH)));
    REQUIRE(t.line.sentCharacters().empty());
}

TEST_CASE("Bus receive: a repeated extended frame is acknowledged and passed on once", "[SBLIB][KNX][Bus]")
{
    // A repetition of the frame received before is acknowledged, but not passed on again (2.4.2, p. 39)
    BusOnLine t(OWN_ADDRESS, LAYERS_WITH_TRANSPORT_LAYER);
    const Frame octets = extendedFrameToOwnAddress(EXTENDED_DATA_OCTETS_FILLING_BUFFER);
    const LineOctets frame = withCheckOctet(octets);
    sendFrame(t, frame);
    requirePassedOnAndAcknowledged(t, frame);
    t.bus.discardReceivedTelegram();
    t.line.clearSentCharacters();

    Frame repeatedOctets = octets;
    setRepeated(repeatedOctets.data(), true);

    SECTION("the same frame")
    {
        sendFrame(t, withCheckOctet(repeatedOctets));
        requireAcknowledged(t);
        REQUIRE_FALSE(t.bus.telegramReceived());
    }

    SECTION("a frame that differs in the last octet before the check octet")
    {
        repeatedOctets.back() ^= CHANGED_BIT;
        const LineOctets repeated = withCheckOctet(repeatedOctets);
        sendFrame(t, repeated);
        requirePassedOnAndAcknowledged(t, repeated);
    }
}
