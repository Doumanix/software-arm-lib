/*
 *  test_bus_keepsource.cpp - Host tests of Bus::sendTelegramKeepSource() (CMake option SBLIB_BUS_SEND_KEEP_SOURCE of
 *                            the sblib) on the simulated bus line: the sender address of the frame stays as written,
 *                            checksum, repetitions, result and counter as with Bus::sendTelegram().
 *
 *  Only built with the option (targets rp2350_bus_tests_keepsource*). Every case ends with a counter-check on
 *  Bus::sendTelegram(), which still sets the own address. The result and the counter of Bus::sendStatus() are checked
 *  where the option SBLIB_BUS_SEND_RESULT is set too.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"
#include "timer_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/eib/bus_const.h"
#include "sblib/io_pin_names.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include <hardware/gpio.h> // simulation: sim::

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

#ifndef SBLIB_BUS_SEND_KEEP_SOURCE
#error "test_bus_keepsource.cpp needs SBLIB_BUS_SEND_KEEP_SOURCE"
#endif

namespace
{

    constexpr uint16_t FOREIGN_SOURCE = 0x11EF;      // a sender address that is not the own address
    constexpr size_t BUFFER_SIZE = 300;
    constexpr uint16_t CHANGED_OWN_ADDRESS = 0x1234; // another own address

    // Octets of an extended frame (L_Data_Extended), KNX 03_02_02
    constexpr size_t EXT_CONTROL2_OCTET = 1;
    constexpr size_t EXT_SOURCE_HIGH_OCTET = 2;
    constexpr size_t EXT_SOURCE_LOW_OCTET = 3;
    constexpr uint8_t EXT_CONTROL2_VALUE = 0xE0;     // group address, hop count 6, extended frame format 0
    constexpr uint8_t EXT_CONTROL1_VALUE = 0x3C;     // extended frame, low priority, no repetition
    constexpr uint16_t EXT_APDU_LENGTH = 20;         // APDU octets after the TPCI octet in the extended frame tests
    constexpr uint8_t EXT_DESTINATION_HIGH = 0x00;   // destination address 0/0/100 of the frame, high octet
    constexpr uint8_t TPCI_DATA = 0x00;              // TPCI octet of a group value write
    constexpr uint8_t APDU_FIRST_VALUE = 0x80;       // value of the first APDU octet, then counting up
    constexpr unsigned BITS_PER_OCTET = 8;
    constexpr uint16_t OCTET_MASK = 0xff;
    constexpr size_t EXT_HEADER_LENGTH = 8;          // octets before the data of an extended frame

    std::vector<uint8_t> keepBuffer;

    // Frame with the given sender address (standard frame octets 1 and 2), without checksum
    std::vector<uint8_t> frameFrom(const uint16_t source)
    {
        std::vector<uint8_t> tel = groupWrite();
        tel[SOURCE_HIGH_OCTET] = static_cast<uint8_t>(source >> BITS_PER_OCTET);
        tel[SOURCE_LOW_OCTET] = static_cast<uint8_t>(source & OCTET_MASK);
        return tel;
    }

    // Queue the frame with Bus::sendTelegramKeepSource(); returns the expected bytes on the bus, with checksum
    std::vector<uint8_t> sendKeep(const std::vector<uint8_t>& tel)
    {
        keepBuffer = tel;
        keepBuffer.resize(BUFFER_SIZE, 0);
        bus->sendTelegramKeepSource(keepBuffer.data(), static_cast<uint16_t>(tel.size()));
        return withChecksum(tel);
    }

    void checkBytes(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected)
    {
        INFO("expected " << hex(expected) << ", sent " << hex(actual));
        CHECK(actual == expected);
    }

    void runReplies(Peer& peer, const std::vector<Reply>& replies, const Reply otherwise = Reply::None)
    {
        peer.attach();
        peer.replies = replies;
        peer.otherwise = otherwise;
    }

#ifdef SBLIB_BUS_SEND_RESULT
    // Count and result of the last ended sending process, only with SBLIB_BUS_SEND_RESULT
    void checkStatus(const uint32_t count, const Bus::SendResult result)
    {
        const auto status = bus->sendStatus();
        CHECK(status.count == count);
        CHECK(status.result == result);
    }
#endif

} // namespace

TEST_CASE("bus keep source: the sender address of the frame stays, the checksum fits", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    const auto expected = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    CHECK(peer.dataFrames()[0].bytes()[SOURCE_HIGH_OCTET] == (FOREIGN_SOURCE >> BITS_PER_OCTET));
    CHECK(peer.dataFrames()[0].bytes()[SOURCE_LOW_OCTET] == (FOREIGN_SOURCE & OCTET_MASK));
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(1, Bus::SendResult::Acknowledged);
#endif
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);

    // counter-check: Bus::sendTelegram() sets the own address in the same frame
    send(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_HIGH_OCTET] == (OwnAddress >> BITS_PER_OCTET));
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_LOW_OCTET] == (OwnAddress & OCTET_MASK));
}

TEST_CASE("bus keep source: the source 0000h is not replaced", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    const auto expected = sendKeep(frameFrom(0));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    CHECK(peer.dataFrames()[0].bytes()[SOURCE_HIGH_OCTET] == 0);
    CHECK(peer.dataFrames()[0].bytes()[SOURCE_LOW_OCTET] == 0);

    // counter-check: Bus::sendTelegram() replaces 0000h by the own address
    checkBytes(send(frameFrom(0)), withChecksum(frameFrom(OwnAddress)));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_HIGH_OCTET] == (OwnAddress >> BITS_PER_OCTET));
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_LOW_OCTET] == (OwnAddress & OCTET_MASK));
}

TEST_CASE("bus keep source: every repetition without acknowledge carries the source", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::None);
    const auto expected = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(REPETITIONS_DONE_US);
    REQUIRE(peer.dataFrames().size() == 4); // the frame and three repetitions, as with sendTelegram()
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    for (size_t i = 1; i < 4; ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(expected));
    }
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(1, Bus::SendResult::NotAcknowledged);
#endif
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);

    // counter-check: Bus::sendTelegram() has the same number of frames, the result and the counter, with the own
    // address
    const auto own = send(frameFrom(FOREIGN_SOURCE));
    sim::advance(REPETITIONS_DONE_US);
    REQUIRE(peer.dataFrames().size() == 8);
    checkBytes(peer.dataFrames()[4].bytes(), own);
    for (size_t i = 5; i < 8; ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(own));
    }
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(2, Bus::SendResult::NotAcknowledged);
#endif
    CHECK(callback.finished == 2);
}

TEST_CASE("bus keep source: the same buffer sent again is a first transmission, not a repetition",
          "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::None);
    const auto expected = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(REPETITIONS_DONE_US);
    REQUIRE(peer.dataFrames().size() == 4); // the frame and three repetitions; the library cleared the repeat flag
                                            // in the buffer of the caller for them

    // The caller sends the very same buffer again (no new content)
    bus->sendTelegramKeepSource(keepBuffer.data(), static_cast<uint16_t>(expected.size() - 1));
    sim::advance(REPETITIONS_DONE_US);
    REQUIRE(peer.dataFrames().size() == 8);
    checkBytes(peer.dataFrames()[4].bytes(), expected); // repeat flag set again: first transmission
    for (size_t i = 5; i < 8; ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(expected));
    }
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(2, Bus::SendResult::NotAcknowledged);
#endif
    CHECK(callback.finished == 2);
}

TEST_CASE("bus keep source: NACK, then acknowledged, the repetition carries the source", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Nack, Reply::Ack});
    const auto expected = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(REPETITIONS_REST_US);
    REQUIRE(peer.dataFrames().size() == 2);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    checkBytes(peer.dataFrames()[1].bytes(), repeated(expected));
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(1, Bus::SendResult::Acknowledged);
#endif
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);

    // counter-check: the own address in the repetition of Bus::sendTelegram(), result and counter as above
    Peer other;
    runReplies(other, {Reply::Nack, Reply::Ack});
    const auto own = send(frameFrom(FOREIGN_SOURCE));
    sim::advance(REPETITIONS_REST_US);
    REQUIRE(other.dataFrames().size() == 2);
    checkBytes(other.dataFrames()[1].bytes(), repeated(own));
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(2, Bus::SendResult::Acknowledged);
#endif
}

TEST_CASE("bus keep source: BUSY until the end of the repetitions counts once", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::Busy);
    const auto expected = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(BUSY_REPETITIONS_DONE_US);
    REQUIRE(peer.dataFrames().size() == 4);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    for (size_t i = 1; i < peer.dataFrames().size(); ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(expected));
    }
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(1, Bus::SendResult::NotAcknowledged);
#endif
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);

    // counter-check: the count of frames equals that of Bus::sendTelegram()
    const auto frames = peer.dataFrames().size();
    send(frameFrom(FOREIGN_SOURCE));
    sim::advance(BUSY_REPETITIONS_DONE_US);
    CHECK(peer.dataFrames().size() == 2 * frames);
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(2, Bus::SendResult::NotAcknowledged);
#endif
}

TEST_CASE("bus keep source: both entries one after another", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack, Reply::Ack});
    const auto first = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    const auto second = send(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    const auto third = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 3);
    checkBytes(peer.dataFrames()[0].bytes(), first);
    checkBytes(peer.dataFrames()[1].bytes(), second); // the own address
    checkBytes(peer.dataFrames()[2].bytes(), third);
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_LOW_OCTET] == (OwnAddress & OCTET_MASK));
    CHECK(peer.dataFrames()[2].bytes()[SOURCE_LOW_OCTET] == (FOREIGN_SOURCE & OCTET_MASK));
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(3, Bus::SendResult::Acknowledged);
#endif
    CHECK(callback.finished == 3);
}

TEST_CASE("bus keep source: the own address of the bus does not change the frame", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    bus->setOwnAddress(CHANGED_OWN_ADDRESS);
    const auto expected = sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);

    // counter-check: Bus::sendTelegram() takes the changed own address
    send(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_HIGH_OCTET] == (CHANGED_OWN_ADDRESS >> BITS_PER_OCTET));
    CHECK(peer.dataFrames()[1].bytes()[SOURCE_LOW_OCTET] == (CHANGED_OWN_ADDRESS & OCTET_MASK));
}

#if SBLIB_MAX_APDU_LENGTH > 15
namespace
{
    // L_Data_Extended frame from the given source (octets 2 and 3) with apduLength octets after the TPCI octet,
    // without checksum
    std::vector<uint8_t> extendedFrameFrom(const uint16_t source, const uint16_t apduLength)
    {
        std::vector<uint8_t> tel = {EXT_CONTROL1_VALUE,
                                    EXT_CONTROL2_VALUE,
                                    static_cast<uint8_t>(source >> BITS_PER_OCTET),
                                    static_cast<uint8_t>(source & OCTET_MASK),
                                    EXT_DESTINATION_HIGH,
                                    GroupAddress,
                                    static_cast<uint8_t>(apduLength),
                                    TPCI_DATA};
        for (uint16_t i = 0; i < apduLength; ++i)
        {
            tel.push_back(static_cast<uint8_t>(APDU_FIRST_VALUE + i));
        }
        return tel;
    }
} // namespace

TEST_CASE("bus keep source: extended frame keeps the source in octets 2 and 3", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    const auto expected = sendKeep(extendedFrameFrom(FOREIGN_SOURCE, EXT_APDU_LENGTH));
    sim::advance(EXTENDED_FRAME_DONE_US);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    CHECK(peer.dataFrames()[0].bytes()[EXT_SOURCE_HIGH_OCTET] == (FOREIGN_SOURCE >> BITS_PER_OCTET));
    CHECK(peer.dataFrames()[0].bytes()[EXT_SOURCE_LOW_OCTET] == (FOREIGN_SOURCE & OCTET_MASK));
    CHECK(peer.dataFrames()[0].bytes()[EXT_CONTROL2_OCTET] == EXT_CONTROL2_VALUE); // octet 1 is not the sender
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(1, Bus::SendResult::Acknowledged);
#endif

    // counter-check: Bus::sendTelegram() sets the own address in octets 2 and 3
    keepBuffer = extendedFrameFrom(FOREIGN_SOURCE, EXT_APDU_LENGTH);
    keepBuffer.resize(BUFFER_SIZE, 0);
    bus->sendTelegram(keepBuffer.data(), static_cast<uint16_t>(EXT_HEADER_LENGTH + EXT_APDU_LENGTH));
    sim::advance(EXTENDED_FRAME_DONE_US);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[EXT_SOURCE_HIGH_OCTET] == (OwnAddress >> BITS_PER_OCTET));
    CHECK(peer.dataFrames()[1].bytes()[EXT_SOURCE_LOW_OCTET] == (OwnAddress & OCTET_MASK));
}

TEST_CASE("bus keep source: a frame above the buffer size is rejected", "[rp2350][bus][keepsource]")
{
    startBus();
    std::vector<uint8_t> buffer(TelegramBufferSize + 16, 0);
    buffer[CONTROL_OCTET] = CONTROL_STANDARD_LOW;
#   if defined(DEBUG)
    CHECK_THROWS_AS(bus->sendTelegramKeepSource(buffer.data(), TelegramBufferSize), std::runtime_error);
#   else
    bus->sendTelegramKeepSource(buffer.data(), TelegramBufferSize);
#   endif
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(1, Bus::SendResult::Rejected);
#endif
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
    CHECK_FALSE(bus->sendingFrame());
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(decodeTx().empty());

    // counter-check: a frame that fits is sent and counted
    Peer peer;
    runReplies(peer, {Reply::Ack});
    sendKeep(frameFrom(FOREIGN_SOURCE));
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(peer.dataFrames().size() == 1);
#ifdef SBLIB_BUS_SEND_RESULT
    checkStatus(2, Bus::SendResult::Acknowledged);
#endif
}
#endif
