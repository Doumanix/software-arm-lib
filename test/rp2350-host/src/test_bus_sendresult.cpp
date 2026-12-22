/*
 *  test_bus_sendresult.cpp - Host tests of Bus::sendStatus() and Bus::idle() (CMake option SBLIB_BUS_SEND_RESULT of
 *                            the sblib) on the simulated bus line: result and count of the ended sending processes,
 *                            "bus at rest".
 *
 *  Only built with the option (targets rp2350_bus_tests_sendresult*). Every case ends with a counter-check: the
 *  count and result stay unchanged where nothing ended, idle() stays false where the bus is not at rest.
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

#ifndef SBLIB_BUS_SEND_RESULT
#error "test_bus_sendresult.cpp needs SBLIB_BUS_SEND_RESULT"
#endif

namespace
{

    using Result = Bus::SendResult;

    void checkStatus(const uint32_t count, const Result result)
    {
        const auto status = bus->sendStatus();
        CHECK(status.count == count);
        CHECK(status.result == result);
    }

    // Peer acknowledges our data frames with replies, afterwards nothing
    void runReplies(Peer& peer, const std::vector<Reply>& replies, const Reply otherwise = Reply::None)
    {
        peer.attach();
        peer.replies = replies;
        peer.otherwise = otherwise;
    }

} // namespace

TEST_CASE("bus send result: before the first sending nothing is counted, the bus is at rest", "[rp2350][bus][result]")
{
    startBus();
    checkStatus(0, Result::None);
    CHECK(bus->idle());

    // counter-check: a received telegram that we acknowledge is no sending process of a data frame
    remoteSend(sim::now() + REMOTE_START_DELAY_US, remoteGroupWrite());
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(bus->telegramReceived());
    CHECK(decodeTx().size() == 1); // our acknowledge
    checkStatus(0, Result::None);
}

TEST_CASE("bus send result: acknowledged", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack});
    send(groupWrite());
    checkStatus(0, Result::None); // queued, not ended
    sim::advance(IN_FRAME_US);
    checkStatus(0, Result::None); // during the frame
    sim::advance(FRAME_AND_ACK_DONE_US);
    checkStatus(1, Result::Acknowledged);
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);
    CHECK(bus->idle());
    CHECK(peer.dataFrames().size() == 1);
}

TEST_CASE("bus send result: NACK, then acknowledged counts once", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Nack, Reply::Ack});
    send(groupWrite());
    sim::advance(ACK_WINDOW_DONE_US); // frame sent, NACK received, repetition not finished
    CHECK(peer.dataFrames().size() == 1);
    checkStatus(0, Result::None); // the NACK ends nothing
    sim::advance(REPETITIONS_REST_US);
    REQUIRE(peer.dataFrames().size() == 2);
    checkStatus(1, Result::Acknowledged);
    CHECK(callback.finished == 1);
}

TEST_CASE("bus send result: BUSY, then acknowledged counts once", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Busy, Reply::Ack});
    send(groupWrite());
    sim::advance(ACK_WINDOW_DONE_US);
    checkStatus(0, Result::None);
    sim::advance(REPETITIONS_DONE_US);
    REQUIRE(peer.dataFrames().size() == 2);
    checkStatus(1, Result::Acknowledged);
}

TEST_CASE("bus send result: no acknowledge until the end of the repetitions", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::None);
    send(groupWrite());
    sim::advance(FIRST_REPETITIONS_US); // first repetitions
    CHECK(peer.dataFrames().size() == 2); // the first frame and its first repetition (65 bit times later) are out
    checkStatus(0, Result::None); // not ended before the last repetition
    sim::advance(REPETITIONS_REST_US);
    CHECK(peer.dataFrames().size() == 4);
    checkStatus(1, Result::NotAcknowledged);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
    CHECK(bus->idle());
}

TEST_CASE("bus send result: BUSY until the end of the repetitions", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {}, Reply::Busy);
    send(groupWrite());
    sim::advance(BUSY_REPETITIONS_DONE_US);
    checkStatus(1, Result::NotAcknowledged);
    CHECK_FALSE(callback.lastSuccessful);
}

TEST_CASE("bus send result: two sending processes in a row are counted", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack}, Reply::None); // the first is acknowledged, the second is not
    send(groupWrite());
    sim::advance(FRAME_AND_ACK_DONE_US);
    checkStatus(1, Result::Acknowledged);
    CHECK_FALSE(bus->sendingFrame());

    const auto before = bus->sendStatus().count;
    send(groupWrite());
    checkStatus(before, Result::Acknowledged); // counter-check: the new frame ended nothing yet
    sim::advance(REPETITIONS_DONE_US);
    checkStatus(2, Result::NotAcknowledged);
    CHECK(callback.finished == 2);
}

TEST_CASE("bus send result: a frame of the application is found by the count before sendTelegram",
          "[rp2350][bus][result]")
{
    // The application asks sendingFrame() (false) and reads the count; the next count is the end of its frame.
    startBus();
    Peer peer;
    // every repetition is a data frame for the peer: the second sending process gets 4 times None
    runReplies(peer, {Reply::Ack, Reply::None, Reply::None, Reply::None, Reply::None}, Reply::Ack);
    for (const Result expected: {Result::Acknowledged, Result::NotAcknowledged, Result::Acknowledged})
    {
        REQUIRE_FALSE(bus->sendingFrame());
        const auto count = bus->sendStatus().count;
        send(groupWrite());
        sim::advance(COLLISIONS_DONE_US);
        const auto status = bus->sendStatus();
        CHECK(status.count == count + 1);
        CHECK(status.result == expected);
    }
}

TEST_CASE("bus send result: not at rest while sending, receiving and waiting", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack});
    REQUIRE(bus->idle());

    // queued, the frame did not start yet
    send(groupWrite());
    CHECK_FALSE(bus->idle());
    // during the frame
    sim::advance(IN_FRAME_US);
    CHECK_FALSE(bus->idle());
    // acknowledge window and the wait time after the frame
    sim::advance(ACK_WINDOW_DONE_US);
    CHECK_FALSE(bus->idle());
    // 50 bit times after the acknowledge
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(bus->idle());

    // during the reception of a foreign telegram, also one that is not for us
    remoteSend(sim::now() + REMOTE_START_DELAY_US,
               withChecksum({0xBC, 0x11, 0x02, 0x00, 0x77, 0xE1, 0x00, 0x81}));
    sim::advance(REMOTE_START_DELAY_US + 3 * RemoteCharUs);
    CHECK_FALSE(bus->idle());
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(bus->idle());
    checkStatus(1, Result::Acknowledged); // counter-check: the reception counted nothing
}

TEST_CASE("bus send result: not at rest while the acknowledge of a received telegram is sent", "[rp2350][bus][result]")
{
    startBus();
    remoteSend(sim::now() + REMOTE_START_DELAY_US, remoteGroupWrite());
    // end of the telegram + 15 bit times: our acknowledge is being sent
    sim::advance(REMOTE_START_DELAY_US + 9 * RemoteCharUs + AckDelayUs + ACK_MARGIN_US);
    CHECK_FALSE(bus->idle());
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(bus->idle());
    checkStatus(0, Result::None); // our acknowledge is no data frame
}

TEST_CASE("bus send result: stopImmediately while sending discards the frame, visible as Aborted",
          "[rp2350][bus][result]")
{
    startBus();
    send(groupWrite());
    sim::advance(IN_FRAME_US); // in the frame
    REQUIRE(bus->sendingFrame());
    bus->stopImmediately();
    checkStatus(1, Result::Aborted);
    CHECK_FALSE(bus->idle());
    CHECK_FALSE(bus->sendingFrame());
    CHECK(callback.finished == 0); // finishedSendingTelegram() as before: not called

    // the bus stays silent and stopped, nothing else is counted
    const auto sent = decodeTx().size();
    sim::advance(REPETITIONS_REST_US);
    CHECK(decodeTx().size() == sent);
    CHECK_FALSE(bus->idle());
    checkStatus(1, Result::Aborted);
}

TEST_CASE("bus send result: stopImmediately without a frame counts nothing and the bus is not at rest",
          "[rp2350][bus][result]")
{
    startBus();
    REQUIRE(bus->idle());
    bus->stopImmediately();
    checkStatus(0, Result::None);
    CHECK_FALSE(bus->idle());
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK_FALSE(bus->idle()); // stopped until begin()

    // counter-check: begin() starts the bus again
    bus->begin(OwnAddress);
    sim::advance(BUS_IDLE_US);
    CHECK(bus->idle());
    checkStatus(0, Result::None);
}

TEST_CASE("bus send result: stopImmediately while waiting for the acknowledge", "[rp2350][bus][result]")
{
    startBus();
    send(groupWrite());
    // frame sent, waiting for the acknowledge or in the repetition
    sim::advance(FRAME_START_MARGIN_US + 8 * RemoteCharUs);
    sim::advance(LATE_ACK_US);
    REQUIRE(bus->sendingFrame());
    bus->stopImmediately();
    checkStatus(1, Result::Aborted);
    CHECK_FALSE(bus->idle());
}

TEST_CASE("bus send result: begin() while a frame is queued discards it, visible as Aborted", "[rp2350][bus][result]")
{
    startBus();
    send(groupWrite());
    REQUIRE(bus->sendingFrame());
    bus->begin(OwnAddress);
    checkStatus(1, Result::Aborted);
    CHECK_FALSE(bus->sendingFrame());
    CHECK(callback.finished == 0);
}

TEST_CASE("bus send result: the sending ends in begin() before the interrupts are locked, counted once",
          "[rp2350][bus][result]")
{
    // The acknowledge arrives (interrupt) after begin() looked at the queued frame and before it locks the interrupts:
    // the frame ended with Acknowledged and must not be counted a second time as Aborted
    startBus();
    Peer peer;
    runReplies(peer, {Reply::Ack});
    send(groupWrite());
    sim::advance(IN_FRAME_US);
    REQUIRE(bus->sendingFrame());
    bool injected = false;
    sim::setInterruptBoundaryHook(
            [&injected](const sim::InterruptBoundary boundary)
            {
                if (!injected && boundary == sim::InterruptBoundary::BeforeDisable)
                {
                    injected = true;
                    sim::advance(FRAME_AND_ACK_DONE_US);
                }
            });
    bus->begin(OwnAddress);
    sim::setInterruptBoundaryHook({});
    CHECK(injected);
    checkStatus(1, Result::Acknowledged);
    CHECK_FALSE(bus->sendingFrame());

    // counter-check: begin() with a frame still queued counts it as Aborted (case above)
    send(groupWrite());
    bus->begin(OwnAddress);
    checkStatus(2, Result::Aborted);
}

TEST_CASE("bus send result: given up after lost arbitrations is NotSent", "[rp2350][bus][result]")
{
    // The frame never was sent completely (collision in byte 2 on every attempt, see test_bus_collision.cpp)
    startBus();
    Peer peer;
    peer.attach();
    for (int i = 0; i < 6; ++i)
    {
        peer.collideWith.push_back(remoteGroupWrite(0));
    }
    Consumer consumer;
    send(groupWrite());
    runMain(consumer, FIRST_FRAME_DONE_US);
    checkStatus(0, Result::None); // counter-check: not ended before the last attempt
    runMain(consumer, REPETITIONS_DONE_US);
    checkStatus(1, Result::NotSent);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
}

TEST_CASE("bus send result: a collision, then acknowledged counts once", "[rp2350][bus][result]")
{
    startBus();
    Peer peer;
    peer.attach();
    peer.collideWith.push_back(remoteGroupWrite(0));
    Consumer consumer;
    send(groupWrite());
    runMain(consumer, COLLISIONS_DONE_US);
    checkStatus(1, Result::Acknowledged);
    CHECK(callback.lastSuccessful);
}

TEST_CASE("bus send result: sent once, then lost arbitrations in the repetitions is NotAcknowledged",
          "[rp2350][bus][result]")
{
    // The first transmission is complete but gets no acknowledge; every repetition collides until the collision limit.
    // The frame was sent, so it is NotAcknowledged (not NotSent, see test above)
    startBus();
    Peer peer;
    peer.attach();
    peer.replies = {Reply::None};
    int frames = 0;
    peer.onFrameStart = [&peer, &frames](uint64_t)
    {
        if (++frames == 2)
        {
            for (int i = 0; i < 6; ++i)
            {
                peer.collideWith.push_back(remoteGroupWrite(0));
            }
        }
    };
    Consumer consumer;
    send(groupWrite());
    runMain(consumer, FIRST_FRAME_DONE_US);
    checkStatus(0, Result::None); // the first frame is out, nothing ended
    runMain(consumer, COLLISIONS_DONE_US);
    checkStatus(1, Result::NotAcknowledged);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
    // the first transmission, then the first attempt of the repetition and its 3 retries after collisions
    CHECK(peer.dataFrames().size() == 1 + 1 + COLLISION_RETRY_MAX);
}

TEST_CASE("bus send result: a foreign frame instead of the acknowledge, then acknowledged counts once",
          "[rp2350][bus][result]")
{
    // Another device sends a telegram in the acknowledge slot: the frame is repeated, a late ACK of the foreign
    // telegram must not end it
    startBus();
    Peer peer;
    peer.attach();
    peer.replies = {Reply::None};
    peer.otherwise = Reply::Ack;
    send(groupWrite());
    const auto chars = runUntilSent(8);
    REQUIRE(chars.size() == 8);
    peer.send(endOfStopBit(chars.back().startUs) + AckDelayUs, remoteGroupWrite(1));
    sim::advance(FIRST_FRAME_DONE_US);
    checkStatus(0, Result::None); // the foreign telegram ends nothing
    sim::advance(REPETITIONS_DONE_US);
    checkStatus(1, Result::Acknowledged);
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);
    CHECK(peer.dataFrames().size() == 2);
}

#if SBLIB_MAX_APDU_LENGTH > 15
TEST_CASE("bus send result: a frame above the buffer size is Rejected", "[rp2350][bus][result]")
{
    startBus();
    std::vector<uint8_t> buffer(TelegramBufferSize + 16, 0);
    buffer[CONTROL_OCTET] = CONTROL_STANDARD_LOW;
#   if defined(DEBUG)
    CHECK_THROWS_AS(bus->sendTelegram(buffer.data(), TelegramBufferSize), std::runtime_error);
#   else
    bus->sendTelegram(buffer.data(), TelegramBufferSize);
#   endif
    checkStatus(1, Result::Rejected);
    CHECK_FALSE(bus->sendingFrame());
    CHECK(bus->idle());
    sim::advance(FRAME_AND_ACK_DONE_US);
    CHECK(decodeTx().empty());

    // counter-check: a frame that fits is sent and counted
    Peer peer;
    runReplies(peer, {Reply::Ack});
    send(groupWrite());
    sim::advance(FRAME_AND_ACK_DONE_US);
    checkStatus(2, Result::Acknowledged);
}
#endif
