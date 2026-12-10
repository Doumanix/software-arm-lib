/*
 *  test_bus_collision.cpp - Host tests of the KNX TP1 bus (sblib src/eib/bus.cpp) on the simulated bus line:
 *                           collision and arbitration with another device (KNX 03_02_02 2.3.1) and a series
 *                           of own telegrams with foreign traffic.
 *
 *  Where the library sets a value of its own, the case says so. The code is named by function, state and
 *  constant of sblib/src/eib/bus.cpp and sblib/inc/sblib/eib/bus_const.h; the other device is the model Peer
 *  of bus_test_support.h.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/eib/bus_const.h"
#include "sblib/io_pin_names.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <hardware/gpio.h> // simulation: sim::
#include <hardware/irq.h>
#include <hardware/timer.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

namespace
{

    // Time of our first start bit when sending groupWrite() on a fresh bus (the simulation is deterministic)
    uint64_t firstStartBitUs()
    {
        startBus();
        send(groupWrite());
        sim::advance(20000);
        const auto chars = decodeTx();
        REQUIRE_FALSE(chars.empty());
        return chars.front().startUs;
    }

    // ------------------------------------------------------------------ collision

    /**
     * We send groupWrite(); the peer starts `remote` offsetUs after our start bit (negative: before),
     * acknowledges our frames afterwards. Fresh bus, peer attached.
     */
    void runCollision(Peer& peer, const std::vector<uint8_t>& remote, const int offsetUs, const uint64_t runUs = 150000)
    {
        const uint64_t t0 = firstStartBitUs();
        startBus();
        peer.attach();
        send(groupWrite());
        peer.send(static_cast<uint64_t>(static_cast<int64_t>(t0) + offsetUs), remote);
        sim::advance(runUs);
    }

    // Position (us after the start bit of the frame) of the first bit where the peer sends 0 and we send 1
    uint64_t collisionPointUs(const std::vector<uint8_t>& ours, const std::vector<uint8_t>& remote)
    {
        for (size_t n = 0; n < std::min(ours.size(), remote.size()); ++n)
        {
            const auto zo = zeroBits(ours[n]);
            for (const uint32_t k: zeroBits(remote[n]))
            {
                if (std::find(zo.begin(), zo.end(), k) == zo.end())
                {
                    return n * CharTimeUs + k * BitTime;
                }
            }
        }
        return UINT64_MAX;
    }

    void checkCollision(Peer& peer, const std::vector<uint8_t>& remote, const std::vector<uint8_t>& expected,
                        const uint64_t remoteStartUs)
    {
        // The peer's frame is complete on the bus and was received by us
        REQUIRE(bus->telegramReceived());
        CHECK(std::vector<uint8_t>(bus->telegram, bus->telegram + bus->telegramLen) == remote);

        const auto data = peer.dataFrames();
        REQUIRE(data.size() >= 2);

        // 1st attempt: we stop sending at the collided bit (SEND_BITS_OF_BYTE, KNX 03_02_02 2.3.1)
        const TxFrame& lost = data[0];
        CHECK(lost.collided);
        const uint64_t point = collisionPointUs(expected, remote);
        INFO("collision at " << point << " us after the start bit, our frame " << hex(lost.bytes()));
        for (const auto& c: lost.chars)
        {
            CHECK(c.startUs <= lost.startUs() + point);
        }
        const auto pulses = txPulses();
        for (const auto& p: pulses)
        {
            if (p.startUs > lost.startUs() + point + 20 && p.startUs < remoteStartUs + remote.size() * RemoteCharUs)
            {
                FAIL("TX pulse at " << p.startUs << " after the collision, during the frame of the peer");
            }
        }

        // We acknowledge the peer's frame 15 bit times after its end (Bus::handleTelegram())
        const Peer::Frame remoteFrame{remoteStartUs, remote};
        const TxFrame* ack = peer.acknowledgeOf(remoteFrame);
        REQUIRE(ack != nullptr);
        CHECK(ack->chars[0].value == SB_BUS_ACK);
        CHECK(std::llabs(static_cast<int64_t>(ack->startUs()) -
                         static_cast<int64_t>(remoteFrame.endOfStopUs() + AckDelayUs)) <= 5);

        // 2nd attempt: same frame, repeat flag unchanged (SEND_BITS_OF_BYTE, KNX 03_02_02 2.3.1 and 2.4.2),
        // after at least 50 bit times line idle after our acknowledge, with the tolerance of Figure 39 (tts, 50 bit
        // times - 50 us)
        const TxFrame& again = data[1];
        CHECK_FALSE(again.collided);
        CHECK(again.bytes() == expected);
        CHECK(again.startUs() >= ack->endOfStopUs() + bitTimesUs(50) - 50);
        CHECK(callback.finished == 1);
        CHECK(callback.lastSuccessful);
    }

} // namespace

TEST_CASE("bus collision: the peer wins in the control field, we receive, acknowledge and repeat",
          "[rp2350][bus][collision]")
{
    // Peer 0xB0 (system priority) vs. our 0xBC (low priority): bit 2 of the control field. The 0 bit of the peer
    // follows our 0 bit at once (69 us later in the same timer cycle); both edges must be captured, otherwise
    // bus.cpp detects the collision one bit late and receives 0xB4 instead of 0xB0.
    const auto remote = remoteConnect(0xB0);
    for (const int offset: {-20, 0, 3})
    {
        DYNAMIC_SECTION("peer starts " << offset << " us after our start bit")
        {
            Peer peer;
            runCollision(peer, remote, offset);
            const auto expected =
                    withChecksum({0xBC, OwnAddress >> 8, OwnAddress & 0xff, 0x00, GroupAddress, 0xE1, 0x00, 0x81});
            checkCollision(peer, remote, expected, peer.sent[0].startUs);
            CHECK(peer.dataFrames().size() == 2);
        }
    }
}

TEST_CASE("bus collision: the peer wins later in the frame (source address, last data byte)",
          "[rp2350][bus][collision]")
{
    const auto expected =
            withChecksum({0xBC, OwnAddress >> 8, OwnAddress & 0xff, 0x00, GroupAddress, 0xE1, 0x00, 0x81});
    SECTION("byte 2 (source address 1.1.2 vs. 1.1.101), bit 0")
    {
        Peer peer;
        const auto remote = remoteGroupWrite(0);
        runCollision(peer, remote, 0);
        checkCollision(peer, remote, expected, peer.sent[0].startUs);
    }
    SECTION("byte 7 (data), bit 0: second device with our address 1.1.101")
    {
        Peer peer;
        const auto remote =
                withChecksum({0xBC, OwnAddress >> 8, OwnAddress & 0xff, 0x00, GroupAddress, 0xE1, 0x00, 0x80});
        runCollision(peer, remote, 0);
        checkCollision(peer, remote, expected, peer.sent[0].startUs);
    }
}

TEST_CASE("bus collision: start bit synced to a foreign edge before ours ends 35 us after that edge",
          "[rp2350][bus][collision]")
{
    // SEND_START_BIT: a foreign edge up to 30 us before our start bit -> MAT0 now, MAT2 = capture + 34. As on the
    // LPC11xx (PWM output LOW with the reset by MR2) our pulse ends at capture + 35, also if it is then shorter than
    // 35 us (1, 5.5, 9.2 us). The 30 us are the tolerance of a receiver for the start bit of a character (KNX 03_02_02
    // 2.3.1, Figure 40, page 35: tcp at least 13 bit times - 30 us).
    const auto remote = remoteConnect(0xB0);
    for (const int offset: {-1, -5, -6, -9, -10, -20, -30})
    {
        DYNAMIC_SECTION("peer starts " << -offset << " us before our start bit")
        {
            Peer peer;
            runCollision(peer, remote, offset);
            const uint64_t foreignUs = peer.sent[0].startUs;
            const auto pulses = txPulses();
            REQUIRE_FALSE(pulses.empty());
            const Pulse& first = pulses.front();
            INFO("foreign edge " << foreignUs << ", our pulse " << first.startUs << " + " << first.widthUs);
            CHECK(first.startUs > foreignUs);
            CHECK(first.startUs + first.widthUs == foreignUs + PulseTime);
            // The rest of our frame up to the collision and the repetition: 35 us pulses
            for (size_t i = 1; i < pulses.size(); ++i)
            {
                CHECK(pulses[i].widthUs == PulseTime);
            }
            const auto expected =
                    withChecksum({0xBC, OwnAddress >> 8, OwnAddress & 0xff, 0x00, GroupAddress, 0xE1, 0x00, 0x81});
            checkCollision(peer, remote, expected, peer.sent[0].startUs);
        }
    }
}

TEST_CASE("bus collision: a peer that starts more than 30 us before us is no collision, we defer",
          "[rp2350][bus][collision]")
{
    // SEND_START_BIT: start bit captured more than 30 us before ours (Figure 40, see above) -> receive
    Peer peer;
    const auto remote = remoteConnect(0xB0);
    runCollision(peer, remote, -31);
    REQUIRE(bus->telegramReceived());
    const auto data = peer.dataFrames();
    REQUIRE(data.size() == 1);
    CHECK_FALSE(data[0].collided);
    CHECK(data[0].startUs() > peer.sent[0].endOfStopUs());
    CHECK(callback.lastSuccessful);
}

TEST_CASE("bus collision: after 4 lost arbitrations the telegram is given up", "[rp2350][bus][collision]")
{
    // KNX 03_02_02 2.3.1 p. 35: after a lost arbitration the device tries again after 50 bit times line idle; it
    // gives no limit. The library sets one: 3 more attempts (COLLISION_RETRY_MAX), then TX_RETRY_ERROR
    // (WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE). The peer wins in byte 2.
    constexpr size_t LibraryAttempts = 1 + 3;
    startBus();
    Peer peer;
    peer.attach();
    for (int i = 0; i < 6; ++i)
    {
        peer.collideWith.push_back(remoteGroupWrite(0));
    }
    Consumer consumer;
    send(groupWrite());
    runMain(consumer, 400000);

    const auto data = peer.dataFrames();
    size_t attempts = 0;
    for (const auto& f: data)
    {
        CHECK(f.collided);
        CHECK(f.chars[0].value == 0xBC); // repeat flag never cleared by a collision
        ++attempts;
    }
    CHECK(attempts == LibraryAttempts);
    CHECK(consumer.received.size() == attempts); // every frame of the peer was received
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
}

TEST_CASE("bus collision: a faulty frame that won the arbitration gets no NAK", "[rp2350][bus][collision][nak]")
{
    // The frame of the peer to our group address has a wrong check octet (KNX 03_02_02 2.5.3) and would get a NAK
    // (2.4.2 p. 39). After a collision of our own frame Bus::handleTelegram() sends none: the bytes up to the
    // collision are a copy of what we sent. The frame is not taken, ours is sent again.
    Peer peer;
    auto remote = remoteGroupWrite(0);
    remote.back() ^= 0x01;
    runCollision(peer, remote, 0);
    CHECK_FALSE(bus->telegramReceived());
    REQUIRE_FALSE(peer.sent.empty());
    CHECK(peer.sent[0].bytes == remote);
    CHECK(peer.acknowledgeOf(peer.sent[0]) == nullptr);
    const auto data = peer.dataFrames();
    REQUIRE(data.size() >= 2);
    CHECK(data[0].collided);
    CHECK(data[1].bytes() ==
          withChecksum({0xBC, OwnAddress >> 8, OwnAddress & 0xff, 0x00, GroupAddress, 0xE1, 0x00, 0x81}));
}

TEST_CASE("bus collision: an acknowledge collides with the NACK of another receiver", "[rp2350][bus][collision]")
{
    // KNX: on the wire NACK (0x0C) wins over ACK (0xCC) at bit 6; ack_char is not repeated
    // (Bus::encounteredCollision(), SEND_BITS_OF_BYTE). Afterwards the bus must work normally.
    startBus();
    Peer peer;
    peer.attach();
    const auto remote = remoteGroupWrite(1);
    const uint64_t t0 = sim::now() + 1000;
    peer.send(t0, remote);
    const Peer::Frame frame{t0, remote};
    peer.send(frame.endOfStopUs() + AckDelayUs, {SB_BUS_NACK});
    sim::advance(40000);

    REQUIRE(bus->telegramReceived());
    REQUIRE(peer.ours.size() == 1);
    const TxFrame& ack = peer.ours[0];
    CHECK(ack.collided);
    // our pulses: start bit and data bits 0, 1, 4, 5 of 0xCC; no pulse after bit 6 (no parity pulse)
    const auto pulses = txPulses();
    REQUIRE_FALSE(pulses.empty());
    CHECK(pulses.back().startUs < ack.startUs() + 7 * BitTime);
    CHECK(ack.chars[0].widths.size() == 5);

    // the bus still receives and acknowledges
    bus->discardReceivedTelegram();
    const uint64_t t1 = sim::now() + 1000;
    peer.send(t1, remoteGroupWrite(0));
    sim::advance(40000);
    CHECK(bus->telegramReceived());
    CHECK(peer.acknowledgeOf({t1, remoteGroupWrite(0)}) != nullptr);
}

// ------------------------------------------------------------------ own telegram series with foreign traffic

namespace
{

    // The application of examples/example-txstresstest (group mode): one send buffer for all telegrams, the next
    // group telegram (0/0/100..108 in turn) pauseUs after the bus finished the previous one (sendingFrame()).
    struct StressApp
    {
        uint32_t pauseUs = 6000;
        uint32_t wanted = 10;
        std::vector<uint8_t> buffer = std::vector<uint8_t>(32, 0);
        std::vector<std::vector<uint8_t>> expected; // with sender and checksum
        std::vector<uint64_t> handedUs;
        uint64_t sendingSeenUs = 0;
        std::function<void(uint32_t index)> beforeSend;

        void poll()
        {
            if (bus->sendingFrame())
            {
                sendingSeenUs = sim::now();
                return;
            }
            if (expected.size() >= wanted || sim::now() < sendingSeenUs + pauseUs)
            {
                return;
            }

            const auto index = static_cast<uint32_t>(expected.size());
            if (beforeSend)
            {
                beforeSend(index);
            }
            const std::vector<uint8_t> tel = {0xBC,
                                              0x00,
                                              0x00,
                                              0x00,
                                              static_cast<uint8_t>(GroupAddress + index % 9),
                                              0xE1,
                                              0x00,
                                              static_cast<uint8_t>(0x80 | ((index / 9) & 1))};
            std::copy(tel.begin(), tel.end(), buffer.begin());
            bus->sendTelegram(buffer.data(), static_cast<uint16_t>(tel.size()));
            auto withSender = tel;
            withSender[1] = OwnAddress >> 8;
            withSender[2] = OwnAddress & 0xff;
            expected.push_back(withChecksum(withSender));
            handedUs.push_back(sim::now());
            sendingSeenUs = sim::now();
        }
    };

    void runStress(StressApp& app, const uint64_t maxUs = 600000)
    {
        const uint64_t end = sim::now() + maxUs;
        while (sim::now() < end && (app.expected.size() < app.wanted || bus->sendingFrame()))
        {
            sim::advance(50);
            app.poll();
        }
        sim::advance(20000);
    }

    // Complete frames of ours: every telegram of the application in order, each at least once, repetitions only
    // with the repeat flag cleared. Returns the number of repetitions; the pause starts at the end of the
    // last transmission of the previous telegram.
    uint32_t checkSeries(const Peer& peer, const StressApp& app)
    {
        REQUIRE(app.expected.size() == app.wanted);
        std::vector<TxFrame> complete;
        for (const auto& f: peer.dataFrames())
        {
            bool parityOk = true;
            for (const auto& c: f.chars)
            {
                parityOk = parityOk && c.parityOk;
            }
            if (!f.collided && parityOk && f.chars.size() == app.expected[0].size())
            {
                complete.push_back(f);
            }
        }

        uint32_t repetitions = 0;
        size_t index = 0;
        uint64_t lastEndUs = 0;
        for (const auto& f: complete)
        {
            INFO("frame " << hex(f.bytes()) << " at " << f.startUs());
            if (index > 0 && f.bytes() == repeated(app.expected[index - 1]))
            {
                ++repetitions;
                lastEndUs = f.endOfStopUs();
                continue;
            }
            REQUIRE(index < app.expected.size());
            CHECK(f.bytes() == app.expected[index]);
            if (index > 0)
            {
                CHECK(app.handedUs[index] >= lastEndUs + app.pauseUs);
            }
            lastEndUs = f.endOfStopUs();
            ++index;
        }
        CHECK(index == app.expected.size());
        CHECK(callback.finished == static_cast<int>(app.wanted));
        CHECK(callback.lastSuccessful);
        return repetitions;
    }

} // namespace

TEST_CASE("bus series: foreign traffic during our telegrams loses no telegram of the series",
          "[rp2350][bus][collision][series]")
{
    // Like examples/example-txstresstest: own group telegrams with a pause, foreign telegrams in between.
    // KNX 03_02_02 2.3.1 and 2.4.2: a collided frame is sent again (repeat flag unchanged), a frame without
    // acknowledge is repeated (repeat flag cleared), the waiting telegram of the application is not lost.
    constexpr uint32_t Target = 4;
    startBus();
    Peer peer;
    peer.attach();
    StressApp app;

    SECTION("no foreign traffic")
    {
        runStress(app);
        CHECK(checkSeries(peer, app) == 0);
        CHECK(peer.dataFrames().size() == app.wanted);
    }
    SECTION("the peer starts together with our frame and wins in byte 2")
    {
        app.beforeSend = [&peer](const uint32_t index)
        {
            if (index == Target)
            {
                peer.collideWith.push_back(remoteGroupWrite(0));
            }
        };
        runStress(app);
        CHECK(checkSeries(peer, app) == 0);
        REQUIRE(peer.dataFrames().size() == app.wanted + 1);
        CHECK(peer.dataFrames()[Target].collided);
    }
    SECTION("a foreign frame instead of the acknowledge")
    {
        // bus.cpp handleTelegram(): a frame while waiting for the acknowledge -> repetition
        peer.replies.assign(Target + 1, Reply::Ack);
        peer.replies[Target] = Reply::None;
        uint32_t frames = 0;
        peer.onFrameStart = [&peer, &frames](const uint64_t startUs)
        {
            if (frames++ == Target)
            {
                const uint64_t end = endOfStop(startUs + 8 * CharTimeUs);
                peer.send(end + AckDelayUs, remoteGroupWrite(1));
            }
        };
        runStress(app);
        CHECK(checkSeries(peer, app) == 1);
    }
    SECTION("a foreign edge off the bit raster stops our frame, a foreign frame follows 48 bit times later")
    {
        // bus.cpp SEND_BITS_OF_BYTE: falling edge shortly after our rising edge -> encounteredCollision(),
        // initState(). Our byte 6 (0x00) is cut after bit 4, the other device starts after the idle time. Nobody
        // acknowledges the cut frame.
        peer.replies.assign(Target + 1, Reply::Ack);
        peer.replies[Target] = Reply::None;
        uint32_t frames = 0;
        peer.onFrameStart = [&peer, &frames](const uint64_t startUs)
        {
            if (frames++ == Target)
            {
                const uint64_t edge = startUs + 6 * CharTimeUs + 5 * BitTime + PulseTime + 6;
                sim::remoteLow(edge, PulseTime);
                peer.send(edge + 48 * BitTime, remoteGroupWrite(1));
            }
        };
        runStress(app);
        CHECK(checkSeries(peer, app) == 0);
        REQUIRE(peer.dataFrames().size() == app.wanted + 1);
        const TxFrame cut = peer.dataFrames()[Target];
        CHECK(cut.chars.size() == 7);
        REQUIRE(bus->telegramReceived());
        CHECK(std::vector<uint8_t>(bus->telegram, bus->telegram + bus->telegramLen) == remoteGroupWrite(1));
        const auto foreign = std::find_if(peer.sent.begin(), peer.sent.end(),
                                          [](const Peer::Frame& f) { return f.bytes == remoteGroupWrite(1); });
        REQUIRE(foreign != peer.sent.end());
        CHECK(peer.acknowledgeOf(*foreign) != nullptr);
    }
    SECTION("a foreign frame starts while our telegram is handed over")
    {
        app.beforeSend = [&peer](const uint32_t index)
        {
            if (index == Target)
            {
                peer.send(sim::now() + 1, remoteGroupWrite(1));
            }
        };
        runStress(app);
        CHECK(checkSeries(peer, app) == 0);
        CHECK(peer.dataFrames().size() == app.wanted);
    }
}
