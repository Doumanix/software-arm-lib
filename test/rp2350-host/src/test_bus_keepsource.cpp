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

    constexpr uint16_t ForeignSource = 0x11EF; // 1.1.239, not the own address 1.1.101
    constexpr size_t BufferSize = 300;

    std::vector<uint8_t> keepBuffer;

    // Frame with the given sender address (standard frame octets 1 and 2), without checksum
    std::vector<uint8_t> frameFrom(const uint16_t source)
    {
        std::vector<uint8_t> tel = groupWrite();
        tel[1] = static_cast<uint8_t>(source >> 8);
        tel[2] = static_cast<uint8_t>(source & 0xff);
        return tel;
    }

    // Queue the frame with Bus::sendTelegramKeepSource(); returns the expected bytes on the bus, with checksum
    std::vector<uint8_t> sendKeep(const std::vector<uint8_t>& tel)
    {
        keepBuffer = tel;
        keepBuffer.resize(BufferSize, 0);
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

    // The expected result of the sending process; exists also without SBLIB_BUS_SEND_RESULT, then it is not checked
    enum class Expected
    {
        Acknowledged,
        NotAcknowledged,
        Rejected
    };

#ifdef SBLIB_BUS_SEND_RESULT
    void checkStatus(const uint32_t count, const Expected expected)
    {
        Bus::SendResult result = Bus::SendResult::None;
        switch (expected)
        {
            case Expected::Acknowledged:
                result = Bus::SendResult::Acknowledged;
                break;
            case Expected::NotAcknowledged:
                result = Bus::SendResult::NotAcknowledged;
                break;
            case Expected::Rejected:
                result = Bus::SendResult::Rejected;
                break;
        }
        const auto status = bus->sendStatus();
        CHECK(status.count == count);
        CHECK(status.result == result);
    }
#else
    void checkStatus(const uint32_t count, const Expected expected)
    {
    }
#endif

} // namespace

TEST_CASE("bus keep source: the sender address of the frame stays, the checksum fits", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    const auto expected = sendKeep(frameFrom(ForeignSource));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    CHECK(peer.dataFrames()[0].bytes()[1] == 0x11);
    CHECK(peer.dataFrames()[0].bytes()[2] == 0xEF);
    checkStatus(1, Expected::Acknowledged);
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);

    // counter-check: Bus::sendTelegram() sets the own address in the same frame
    send(frameFrom(ForeignSource));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[1] == (OwnAddress >> 8));
    CHECK(peer.dataFrames()[1].bytes()[2] == (OwnAddress & 0xff));
}

TEST_CASE("bus keep source: the source 0000h is not replaced", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    const auto expected = sendKeep(frameFrom(0));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    CHECK(peer.dataFrames()[0].bytes()[1] == 0x00);
    CHECK(peer.dataFrames()[0].bytes()[2] == 0x00);

    // counter-check: Bus::sendTelegram() replaces 0000h by the own address
    checkBytes(send(frameFrom(0)), withChecksum(frameFrom(OwnAddress)));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[1] == (OwnAddress >> 8));
    CHECK(peer.dataFrames()[1].bytes()[2] == (OwnAddress & 0xff));
}

TEST_CASE("bus keep source: every repetition without acknowledge carries the source", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::None);
    const auto expected = sendKeep(frameFrom(ForeignSource));
    sim::advance(400000);
    REQUIRE(peer.dataFrames().size() == 4); // the frame and three repetitions, as with sendTelegram()
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    for (size_t i = 1; i < 4; ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(expected));
    }
    checkStatus(1, Expected::NotAcknowledged);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);

    // counter-check: Bus::sendTelegram() has the same number of frames, the result and the counter, with the own
    // address
    const auto own = send(frameFrom(ForeignSource));
    sim::advance(400000);
    REQUIRE(peer.dataFrames().size() == 8);
    checkBytes(peer.dataFrames()[4].bytes(), own);
    for (size_t i = 5; i < 8; ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(own));
    }
    checkStatus(2, Expected::NotAcknowledged);
    CHECK(callback.finished == 2);
}

TEST_CASE("bus keep source: the same buffer sent again is a first transmission, not a repetition",
          "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::None);
    const auto expected = sendKeep(frameFrom(ForeignSource));
    sim::advance(400000);
    REQUIRE(peer.dataFrames().size() == 4); // the frame and three repetitions; the library cleared the repeat flag
                                            // in the buffer of the caller for them

    // The caller sends the very same buffer again (no new content)
    bus->sendTelegramKeepSource(keepBuffer.data(), static_cast<uint16_t>(expected.size() - 1));
    sim::advance(400000);
    REQUIRE(peer.dataFrames().size() == 8);
    checkBytes(peer.dataFrames()[4].bytes(), expected); // repeat flag set again: first transmission
    for (size_t i = 5; i < 8; ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(expected));
    }
    checkStatus(2, Expected::NotAcknowledged);
    CHECK(callback.finished == 2);
}

TEST_CASE("bus keep source: NACK, then acknowledged, the repetition carries the source", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Nack, Reply::Ack});
    const auto expected = sendKeep(frameFrom(ForeignSource));
    sim::advance(300000);
    REQUIRE(peer.dataFrames().size() == 2);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    checkBytes(peer.dataFrames()[1].bytes(), repeated(expected));
    checkStatus(1, Expected::Acknowledged);
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);

    // counter-check: the own address in the repetition of Bus::sendTelegram(), result and counter as above
    Peer other;
    runReplies(other, {Reply::Nack, Reply::Ack});
    const auto own = send(frameFrom(ForeignSource));
    sim::advance(300000);
    REQUIRE(other.dataFrames().size() == 2);
    checkBytes(other.dataFrames()[1].bytes(), repeated(own));
    checkStatus(2, Expected::Acknowledged);
}

TEST_CASE("bus keep source: BUSY until the end of the repetitions counts once", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::Busy);
    const auto expected = sendKeep(frameFrom(ForeignSource));
    sim::advance(2000000);
    REQUIRE(peer.dataFrames().size() >= 2);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    for (size_t i = 1; i < peer.dataFrames().size(); ++i)
    {
        checkBytes(peer.dataFrames()[i].bytes(), repeated(expected));
    }
    checkStatus(1, Expected::NotAcknowledged);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);

    // counter-check: the count of frames equals that of Bus::sendTelegram()
    const auto frames = peer.dataFrames().size();
    send(frameFrom(ForeignSource));
    sim::advance(2000000);
    CHECK(peer.dataFrames().size() == 2 * frames);
    checkStatus(2, Expected::NotAcknowledged);
}

TEST_CASE("bus keep source: both entries one after another", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack, Reply::Ack});
    const auto first = sendKeep(frameFrom(ForeignSource));
    sim::advance(100000);
    const auto second = send(frameFrom(ForeignSource));
    sim::advance(100000);
    const auto third = sendKeep(frameFrom(ForeignSource));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 3);
    checkBytes(peer.dataFrames()[0].bytes(), first);
    checkBytes(peer.dataFrames()[1].bytes(), second); // the own address
    checkBytes(peer.dataFrames()[2].bytes(), third);
    CHECK(peer.dataFrames()[1].bytes()[2] == (OwnAddress & 0xff));
    CHECK(peer.dataFrames()[2].bytes()[2] == 0xEF);
    checkStatus(3, Expected::Acknowledged);
    CHECK(callback.finished == 3);
}

TEST_CASE("bus keep source: the own address of the bus does not change the frame", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    bus->setOwnAddress(0x1234);
    const auto expected = sendKeep(frameFrom(ForeignSource));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);

    // counter-check: Bus::sendTelegram() takes the changed own address
    send(frameFrom(ForeignSource));
    sim::advance(100000);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[1] == 0x12);
    CHECK(peer.dataFrames()[1].bytes()[2] == 0x34);
}

#if SBLIB_MAX_APDU_LENGTH > 15
namespace
{
    // L_Data_Extended frame from the given source (octets 2 and 3) with apduLength octets after the TPCI octet,
    // without checksum
    std::vector<uint8_t> extendedFrameFrom(const uint16_t source, const uint16_t apduLength)
    {
        std::vector<uint8_t> tel = {0x3C, 0xE0, static_cast<uint8_t>(source >> 8), static_cast<uint8_t>(source & 0xff),
                                    0x00, GroupAddress, static_cast<uint8_t>(apduLength), 0x00};
        for (uint16_t i = 0; i < apduLength; ++i)
        {
            tel.push_back(static_cast<uint8_t>(0x80 + i));
        }
        return tel;
    }
} // namespace

TEST_CASE("bus keep source: extended frame keeps the source in octets 2 and 3", "[rp2350][bus][keepsource]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack, Reply::Ack});
    const auto expected = sendKeep(extendedFrameFrom(ForeignSource, 20));
    sim::advance(200000);
    REQUIRE(peer.dataFrames().size() == 1);
    checkBytes(peer.dataFrames()[0].bytes(), expected);
    CHECK(peer.dataFrames()[0].bytes()[2] == 0x11);
    CHECK(peer.dataFrames()[0].bytes()[3] == 0xEF);
    CHECK(peer.dataFrames()[0].bytes()[1] == 0xE0); // octet 1 is not the sender
    checkStatus(1, Expected::Acknowledged);

    // counter-check: Bus::sendTelegram() sets the own address in octets 2 and 3
    keepBuffer = extendedFrameFrom(ForeignSource, 20);
    keepBuffer.resize(BufferSize, 0);
    bus->sendTelegram(keepBuffer.data(), static_cast<uint16_t>(8 + 20));
    sim::advance(200000);
    REQUIRE(peer.dataFrames().size() == 2);
    CHECK(peer.dataFrames()[1].bytes()[2] == (OwnAddress >> 8));
    CHECK(peer.dataFrames()[1].bytes()[3] == (OwnAddress & 0xff));
}

TEST_CASE("bus keep source: a frame above the buffer size is rejected", "[rp2350][bus][keepsource]")
{
    startBus();
    std::vector<uint8_t> buffer(TelegramBufferSize + 16, 0);
    buffer[0] = 0xBC;
#   if defined(DEBUG)
    CHECK_THROWS_AS(bus->sendTelegramKeepSource(buffer.data(), TelegramBufferSize), std::runtime_error);
#   else
    bus->sendTelegramKeepSource(buffer.data(), TelegramBufferSize);
#   endif
    checkStatus(1, Expected::Rejected);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
    CHECK_FALSE(bus->sendingFrame());
    sim::advance(100000);
    CHECK(decodeTx().empty());

    // counter-check: a frame that fits is sent and counted
    Peer peer;
    runReplies(peer, {Reply::Ack});
    sendKeep(frameFrom(ForeignSource));
    sim::advance(100000);
    CHECK(peer.dataFrames().size() == 1);
    checkStatus(2, Expected::Acknowledged);
}
#endif
