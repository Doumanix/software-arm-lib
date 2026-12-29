/*
 *  test_bus_repetition.cpp - Host tests of the KNX TP1 bus (sblib src/eib/bus.cpp) on the simulated bus line:
 *                            the acknowledge of another device (ACK, NACK, BUSY or none) and the repetitions
 *                            (KNX 03_02_02 2.4.2, A.7, A.8; KNX 03_05_01 4.3.3), a download-like load with
 *                            repetitions (also with an interrupt of the application), pause()/resume() while
 *                            another device sends.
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
#include "timer_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/eib/bus_const.h"
#include "sblib/io_pin_names.h"

#include <algorithm>
#include <cstdlib>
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

    // MemoryWrite of 4 bytes to us (connection oriented, sequence number seq), 15 bytes with checksum
    std::vector<uint8_t> memoryWrite(const uint32_t seq, const uint16_t address)
    {
        return withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x67,
                             static_cast<uint8_t>(0x42 | ((seq & 15) << 2)), 0x84, static_cast<uint8_t>(address >> 8),
                             static_cast<uint8_t>(address), static_cast<uint8_t>(seq), static_cast<uint8_t>(seq * 7),
                             static_cast<uint8_t>(address), 0xA5});
    }

} // namespace

// ------------------------------------------------------------------ BUSY and NACK

namespace
{

    // Long enough for the first transmission and all repetitions with 150 bit times wait each
    constexpr uint64_t REPLIES_RUN_US = 600000;

    // On the started bus we send groupWrite(), the peer acknowledges our data frames with replies (afterwards: nothing)
    std::vector<TxFrame> sendWithReplies(Peer& peer, const std::vector<Reply>& replies, const uint64_t runUs)
    {
        peer.attach();
        peer.replies = replies;
        peer.otherwise = Reply::None;
        send(groupWrite());
        sim::advance(runUs);
        return peer.dataFrames();
    }

    // As sendWithReplies(), on a freshly started bus
    std::vector<TxFrame> runReplies(Peer& peer, const std::vector<Reply>& replies,
                                    const uint64_t runUs = REPLIES_RUN_US)
    {
        startBus();
        return sendWithReplies(peer, replies, runUs);
    }

    // KNX 03_05_01 4.3.3 (PID_MAX_RETRY_COUNT): default of nak_retry and busy_retry
    constexpr size_t DEFAULT_NAK_RETRY = 3;
    constexpr size_t DEFAULT_BUSY_RETRY = 3;
    // KNX 03_02_02 2.4.2 p. 40: the first transmission of the request LPDU before any repetition
    constexpr size_t FIRST_TRANSMISSION = 1;

    // Time from the end of the stop bit of the peer's acknowledge to the start of our next data frame
    std::vector<int64_t> repetitionGaps(const Peer& peer, const std::vector<TxFrame>& data)
    {
        std::vector<int64_t> gaps;
        for (size_t i = 1; i < data.size(); ++i)
        {
            int64_t gap = -1;
            for (const auto& f: peer.sent)
            {
                if (f.startUs > data[i - 1].endOfStopUs() && f.startUs < data[i].startUs())
                {
                    gap = static_cast<int64_t>(data[i].startUs()) - static_cast<int64_t>(f.endOfStopUs());
                }
            }
            if (gap < 0) // no acknowledge: from the end of our previous frame
            {
                gap = static_cast<int64_t>(data[i].startUs()) - static_cast<int64_t>(data[i - 1].endOfStopUs());
            }
            gaps.push_back(gap);
        }
        return gaps;
    }

    const auto ourFrame =
            withChecksum({0xBC, OwnAddress >> 8, OwnAddress & 0xff, 0x00, GroupAddress, 0xE1, 0x00, 0x81});

    // KNX 03_02_02 2.4.2 p. 40: after NACK "repeat after 50 bit times" (from the end of the acknowledge; without
    // acknowledge see NoAckRepeatGapUs), after BUSY "repeat after at least 150 bit times wait time" (A.8 p. 48:
    // regardless of whether the bus is free)
    constexpr int64_t NackRepeatGapUs = bitTimesUs(50);
    constexpr int64_t BusyRepeatGapUs = bitTimesUs(150);
    // The specification requires the wait on the bus, so the lower limit does not use TimerLeadUs
    // (bus_test_support.h): the library counts the wait on its timer from its own detection of the end of the stop
    // bit, a timer that leads the bus would start the last repetition (no random delay) too early.
    // Upper limit of this test, KNX gives no maximum: random delay of the library before sending (up to 3 bit
    // times) plus its detection of the end of the acknowledge (2 bit times + 30 us after the stop bit) plus 10 us
    constexpr int64_t GapMarginUs = bitTimesUs(3) + bitTimesUs(2) + 30 + 10;

} // namespace

TEST_CASE("bus acknowledge: BUSY repeats after 150 bit times, then ACK finishes", "[rp2350][bus][busy]")
{
    // Bus::handleTelegram(): BUSY (also NACK+BUSY 0x00, SB_BUS_NACK_BUSY, KNX 03_02_02 2.2.7 footnote 13) -> wait,
    // repeat with cleared repeat flag (WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
    for (const Reply busy: {Reply::Busy, Reply::NackBusy})
    {
        DYNAMIC_SECTION("reply 0x" << std::hex << static_cast<int>(busy))
        {
            Peer peer;
            const auto data = runReplies(peer, {busy, Reply::Ack});
            REQUIRE(data.size() == 2);
            CHECK(data[0].bytes() == ourFrame);
            CHECK(data[1].bytes() == repeated(ourFrame));
            const auto gaps = repetitionGaps(peer, data);
            CHECK(gaps[0] >= BusyRepeatGapUs);
            CHECK(gaps[0] <= BusyRepeatGapUs + GapMarginUs);
            CHECK(callback.finished == 1);
            CHECK(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus acknowledge: NACK repeats after 50 bit times, then ACK finishes", "[rp2350][bus][busy]")
{
    // Bus::handleTelegram(): NACK -> repeat after 50 bit times
    Peer peer;
    const auto data = runReplies(peer, {Reply::Nack, Reply::Ack});
    REQUIRE(data.size() == 2);
    CHECK(data[1].bytes() == repeated(ourFrame));
    const auto gaps = repetitionGaps(peer, data);
    CHECK(gaps[0] >= NackRepeatGapUs);
    CHECK(gaps[0] <= NackRepeatGapUs + GapMarginUs);
    CHECK(callback.lastSuccessful);
}

TEST_CASE("bus acknowledge: without acknowledge repeats 50 bit times after the acknowledge time-out",
          "[rp2350][bus][busy]")
{
    // SEND_WAIT_FOR_RX_ACK: time-out -> WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE -> repetition. KNX 03_02_02
    // 2.4.2 p. 40: repeat after 50 bit times following the acknowledge time-out of 15 bit times + 30 us (A.7 p. 47),
    // the 50 bit times line idle of 2.3.1 p. 32 count from the end of the message cycle, Figure 38 p. 33: "> 50".
    // Upper limit: the random delay for access fairness, 2.3.4 p. 37, Figure 41 "tolerance < 3 bit times".
    Peer peer;
    const auto data = runReplies(peer, {});
    REQUIRE(data.size() == 4);
    CHECK(peer.ours.size() == data.size()); // no other start bit of ours in between
    const auto gaps = repetitionGaps(peer, data);
    for (size_t i = 0; i < gaps.size(); ++i)
    {
        INFO("repetition " << i + 1 << " starts " << gaps[i] << " us after the end of the preceding frame");
        CHECK(data[i + 1].bytes() == repeated(ourFrame));
        CHECK(gaps[i] >= NoAckRepeatGapUs);
        CHECK(gaps[i] < NoAckRepeatGapUs + bitTimesUs(3));
    }
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
}

TEST_CASE("bus acknowledge: 3 repetitions on BUSY or NACK, then reported as failed", "[rp2350][bus][busy]")
{
    // 3 NACK and 3 BUSY repetitions: default of KNX 03_05_01 4.3.3 (PID_MAX_RETRY_COUNT), in the library
    // NACK_RETRY_DEFAULT and BUSY_RETRY_DEFAULT; counters sendRetries, sendBusyRetries (SEND_END_OF_TX),
    // finish in Bus::handleTelegram() when the next acknowledge comes after the last repetition
    for (const Reply r: {Reply::Busy, Reply::Nack})
    {
        DYNAMIC_SECTION("always 0x" << std::hex << static_cast<int>(r))
        {
            Peer peer;
            const auto data = runReplies(peer, {r, r, r, r, r, r});
            CHECK(data.size() == 4);
            for (size_t i = 1; i < data.size(); ++i)
            {
                CHECK(data[i].bytes() == repeated(ourFrame));
            }
            int64_t minGap = NackRepeatGapUs;
            if (r == Reply::Busy)
            {
                minGap = BusyRepeatGapUs;
            }
            for (const auto gap: repetitionGaps(peer, data))
            {
                CHECK(gap >= minGap);
                CHECK(gap <= minGap + GapMarginUs);
            }
            CHECK(callback.finished == 1);
            CHECK_FALSE(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus acknowledge: BUSY and NACK alternately use separate counters", "[rp2350][bus][busy]")
{
    // KNX 03_02_02 2.4.2 p. 40: after BUSY up to busy_retry repetitions, in all other cases up to nak_retry; "In the
    // maximum, the same request LPDU is transmitted (nak_retry + busy_retry + 1) times". Only the counter of the kind
    // just received ends the repetitions, so NACK and BUSY alternately reach that maximum: 7 with the defaults.
    constexpr size_t MAX_TRANSMISSIONS = DEFAULT_NAK_RETRY + DEFAULT_BUSY_RETRY + FIRST_TRANSMISSION;
    const std::vector<Reply> nackFirst = {Reply::Nack, Reply::Busy, Reply::Nack, Reply::Busy,
                                          Reply::Nack, Reply::Busy, Reply::Nack, Reply::Busy};
    const std::vector<Reply> busyFirst = {Reply::Busy, Reply::Nack, Reply::Busy, Reply::Nack,
                                          Reply::Busy, Reply::Nack, Reply::Busy, Reply::Nack};
    for (const auto& replies: {nackFirst, busyFirst})
    {
        DYNAMIC_SECTION("first reply 0x" << std::hex << static_cast<int>(replies[0]))
        {
            Peer peer;
            const auto data = runReplies(peer, replies);
            CHECK(data.size() == MAX_TRANSMISSIONS);
            CHECK(callback.finished == 1);
            CHECK_FALSE(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus acknowledge: an ACK after the last allowed of alternate repetitions finishes successfully",
          "[rp2350][bus][busy]")
{
    // KNX 03_02_02 2.4.2 p. 40: ACK -> L_Data.con with l_status = OK, also after the (nak_retry + busy_retry)th
    // repetition; the upper layer learns the result once (finishedSendingTelegram())
    constexpr size_t MAX_TRANSMISSIONS = DEFAULT_NAK_RETRY + DEFAULT_BUSY_RETRY + FIRST_TRANSMISSION;
    Peer peer;
    const auto data = runReplies(peer, {Reply::Nack, Reply::Busy, Reply::Nack, Reply::Busy, Reply::Nack, Reply::Busy,
                                        Reply::Ack});
    CHECK(data.size() == MAX_TRANSMISSIONS);
    CHECK(callback.finished == 1);
    CHECK(callback.lastSuccessful);
}

TEST_CASE("bus acknowledge: nak_retry or busy_retry 0 ends only the repetitions of its kind", "[rp2350][bus][busy]")
{
    // KNX 03_02_02 2.4.2 p. 40: BUSY is repeated up to busy_retry times, NACK up to nak_retry times; a limit of 0
    // ends that kind at once with l_status = not_ok and leaves the other one. Set with Bus::maxSendRetries() and
    // Bus::maxSendBusyRetries() (SYSTEMB: PID_MAX_RETRY_COUNT, KNX 03_05_01 4.3.3).
    constexpr size_t RETRIES = 3;
    constexpr size_t NONE = 0;
    struct Case
    {
        size_t nakRetry;
        size_t busyRetry;
        Reply reply;
        size_t transmissions;
    };
    const Case cases[] = {
        {RETRIES, NONE, Reply::Busy, FIRST_TRANSMISSION},
        {RETRIES, NONE, Reply::Nack, FIRST_TRANSMISSION + RETRIES},
        {NONE, RETRIES, Reply::Nack, FIRST_TRANSMISSION},
        {NONE, RETRIES, Reply::Busy, FIRST_TRANSMISSION + RETRIES},
        {NONE, NONE, Reply::Busy, FIRST_TRANSMISSION},
        {NONE, NONE, Reply::Nack, FIRST_TRANSMISSION},
    };
    for (const auto& c: cases)
    {
        DYNAMIC_SECTION("nak_retry " << c.nakRetry << ", busy_retry " << c.busyRetry << ", always 0x" << std::hex
                                     << static_cast<int>(c.reply))
        {
            startBus();
            bus->maxSendRetries(static_cast<uint8_t>(c.nakRetry));
            bus->maxSendBusyRetries(static_cast<uint8_t>(c.busyRetry));
            Peer peer;
            const std::vector<Reply> replies(c.transmissions + 1, c.reply);
            const auto data = sendWithReplies(peer, replies, REPLIES_RUN_US);
            CHECK(data.size() == c.transmissions);
            CHECK(callback.finished == 1);
            CHECK_FALSE(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus acknowledge: a missing acknowledge after BUSY counts against nak_retry", "[rp2350][bus][busy]")
{
    // KNX 03_02_02 2.4.2 p. 40: an acknowledge time-out is one of "all other cases", repeated up to nak_retry times,
    // also when the acknowledge before was BUSY: 1 BUSY repetition, then nak_retry repetitions without acknowledge
    constexpr size_t BUSY_REPETITIONS = 1;
    constexpr size_t TRANSMISSIONS = FIRST_TRANSMISSION + BUSY_REPETITIONS + DEFAULT_NAK_RETRY;
    Peer peer;
    const auto data = runReplies(peer, {Reply::Busy});
    CHECK(data.size() == TRANSMISSIONS);
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
}

// ------------------------------------------------------------------ download-like load

namespace
{

    struct DownloadResult
    {
        std::unique_ptr<Peer> peer = std::make_unique<Peer>();
        Consumer consumer;
    };

    /**
     * The peer sends count MemoryWrite telegrams to us, each 50 bit times after our acknowledge of the
     * previous one (the shortest spacing for the same priority), and repeats a telegram up to 3 times
     * without our acknowledge. The application takes each telegram after processUs. afterStart runs after the
     * start of the bus (e.g. further interrupt sources).
     */
    void runDownload(DownloadResult& r, const size_t count, const uint32_t processUs,
                     const std::vector<size_t>& missFirstAck = {}, const std::function<void()>& onTelegram = {},
                     const std::function<void()>& afterStart = {})
    {
        startBus();
        if (afterStart)
        {
            afterStart();
        }
        r.peer->attach();
        for (size_t i = 0; i < count; ++i)
        {
            r.peer->download.telegrams.push_back(
                    memoryWrite(static_cast<uint32_t>(i), static_cast<uint16_t>(0x4000 + 4 * i)));
        }
        r.peer->download.missFirstAck = missFirstAck;
        r.consumer.processUs = processUs;
        r.consumer.onTelegram = onTelegram;
        r.peer->startDownload(sim::now() + 1000);
        const uint64_t limit = sim::now() + count * 200000;
        while (!r.peer->download.done && sim::now() < limit)
        {
            runMain(r.consumer, 10000);
        }
        runMain(r.consumer, 50000);
    }

    // Every telegram was received exactly once, in order
    void checkDelivered(const DownloadResult& r, const size_t count)
    {
        REQUIRE(r.peer->download.done);
        CHECK(r.consumer.received.size() == count);
        for (size_t i = 0; i < std::min(count, r.consumer.received.size()); ++i)
        {
            INFO("telegram " << i);
            auto got = r.consumer.received[i];
            got[0] |= SB_TEL_REPEAT_FLAG; // a repetition may have been taken
            got.back() = withChecksum(std::vector<uint8_t>(got.begin(), got.end() - 1)).back();
            CHECK(got == r.peer->download.telegrams[i]);
        }
    }

} // namespace

TEST_CASE("bus load: 50 telegrams at the shortest spacing are all received and acknowledged once",
          "[rp2350][bus][load]")
{
    DownloadResult r;
    runDownload(r, 50, 0);
    checkDelivered(r, 50);
    for (size_t i = 0; i < 50; ++i)
    {
        INFO("telegram " << i);
        CHECK(r.peer->download.attempts[i] == 1);
        CHECK(r.peer->download.acknowledged[i]);
    }
    CHECK(r.peer->dataFrames().empty()); // we sent only acknowledges
}

TEST_CASE("bus load: a slow application gets every telegram once through the repetitions", "[rp2350][bus][load]")
{
    // While telegram[] is taken (telegramLen != 0) bus.cpp sends no acknowledge (Bus::handleTelegram(),
    // KNX 03_02_02 2.4.2 p. 39), the peer repeats; the repetition is taken when the buffer is free.
    // 35 ms per telegram: longer than one telegram with acknowledge and pause (about 28 ms).
    DownloadResult r;
    runDownload(r, 20, 35000);
    checkDelivered(r, 20);
    uint32_t repetitions = 0;
    for (size_t i = 0; i < 20; ++i)
    {
        CHECK(r.peer->download.acknowledged[i]);
        repetitions += r.peer->download.attempts[i] - 1;
    }
    CHECK(repetitions > 0);
}

TEST_CASE("bus load: a repetition after a lost acknowledge is acknowledged but not taken twice", "[rp2350][bus][load]")
{
    // Bus::handleTelegram(): a repeated frame equal to the last taken one is acknowledged, not taken again
    DownloadResult r;
    runDownload(r, 10, 0, {3, 7});
    checkDelivered(r, 10);
    CHECK(r.peer->download.attempts[3] == 2);
    CHECK(r.peer->download.attempts[7] == 2);
}

TEST_CASE("bus load: the repetition of a telegram still in the buffer is acknowledged, another one is not",
          "[rp2350][bus][load]")
{
    // KNX 03_02_02 2.4.2: a received telegram is acknowledged. The application needs longer than the peer's
    // repetitions and the first acknowledge is lost: the repetition of the telegram in telegram[] is
    // acknowledged and not taken again; a different telegram stays without acknowledge (no BUSY, bus.cpp)
    DownloadResult r;
    runDownload(r, 2, 300000, {0});
    REQUIRE(r.peer->download.done);
    CHECK(r.consumer.received.size() == 1);
    CHECK(r.peer->download.attempts[0] == 2);
    CHECK(r.peer->download.acknowledged[0]);
    CHECK_FALSE(r.peer->download.acknowledged[1]);
}

// ------------------------------------------------------------------ GPIO interrupt of the application

namespace
{

    // Input pin of the application with its own GPIO interrupt (e.g. a hand actuation button), IO_IRQ_BANK0 at the
    // default priority of the SDK.
    constexpr uint AppPin = 6;
    uint32_t appIrqCount = 0;
    uint32_t appEdgeCount = 0;
    bool appEdgesOn = false;
    uint32_t appHandlerUs = 0; // duration of the application's interrupt handler (busy wait)

    void appPinIrq()
    {
        if (!(gpio_get_irq_event_mask(AppPin) & GPIO_IRQ_EDGE_FALL))
        {
            return;
        }
        gpio_acknowledge_irq(AppPin, GPIO_IRQ_EDGE_FALL);
        ++appIrqCount;
        const uint64_t endUs = time_us_64() + appHandlerUs;
        while (time_us_64() < endUs)
        {
            // the handler is busy
        }
    }

    // Falling edges on the application pin every periodUs from startUs on, while appEdgesOn
    void appEdges(const uint64_t startUs, const uint32_t periodUs)
    {
        sim::atHardware(startUs,
                        [=]()
                        {
                            if (!appEdgesOn)
                            {
                                return;
                            }
                            ++appEdgeCount;
                            sim::fallingEdge(AppPin);
                            appEdges(startUs + periodUs, periodUs);
                        });
    }

} // namespace

TEST_CASE("bus load: GPIO interrupts of the application during a download disturb neither side",
          "[rp2350][bus][load][pin]")
{
    // An edge every 997 us (no multiple of the bit time, longer than any interrupt lock of the bus), the
    // application's handler takes 0, 5 or 20 us. Bus::begin() gives the bus timer the highest interrupt priority:
    // its alarm and capture interrupts preempt the handler of the application, so the download is received and
    // acknowledged as without it, and the application gets every edge.
    for (const uint32_t handlerUs: {0u, 5u, 20u})
    {
        DYNAMIC_SECTION("application handler " << handlerUs << " us")
        {
            DownloadResult r;
            appIrqCount = 0;
            appEdgeCount = 0;
            appHandlerUs = handlerUs;
            runDownload(r, 30, 0, {}, {},
                        []()
                        {
                            gpio_set_irq_enabled(AppPin, GPIO_IRQ_EDGE_FALL, true);
                            gpio_add_raw_irq_handler(AppPin, appPinIrq);
                            irq_set_enabled(IO_IRQ_BANK0, true);
                            appEdgesOn = true;
                            appEdges(sim::now() + 500, 997);
                        });
            appEdgesOn = false;
            sim::advance(2000); // the handler of the last edge has finished
            gpio_remove_raw_irq_handler(AppPin, appPinIrq);
            gpio_set_irq_enabled(AppPin, GPIO_IRQ_EDGE_FALL, false);

            checkDelivered(r, 30);
            for (size_t i = 0; i < 30; ++i)
            {
                INFO("telegram " << i);
                CHECK(r.peer->download.attempts[i] == 1);
                CHECK(r.peer->download.acknowledged[i]);
            }
            CHECK(r.peer->dataFrames().empty());
            CHECK(appEdgeCount > 500); // the download takes about 0.8 s
            CHECK(appIrqCount == appEdgeCount);
        }
    }
}

// ------------------------------------------------------------------ pause() / resume()

TEST_CASE("bus pause: a telegram while paused is not taken nor acknowledged, its repetition after resume() is",
          "[rp2350][bus][pause]")
{
    // Bus::pause() in IDLE returns at once; paused, the bus timer raises no interrupt, also not for the edges of
    // the telegram (the application may write the flash meanwhile).
    // Bus::resume() restarts in INIT (42 bit times silence, Bus::initState()).
    for (const uint64_t resumeAfterUs: {15000u, 6000u})
    {
        DYNAMIC_SECTION("resume() " << resumeAfterUs << " us after the start of the telegram")
        {
            startBus();
            Peer peer;
            peer.attach();
            peer.download.telegrams = {remoteConnect()};
            Consumer consumer;

            const uint64_t before = sim::now();
            bus->pause();
            CHECK(sim::now() - before <= 2);
            uint32_t pausedInterrupts = 0;
            const auto busInterrupt = timertest::handlerHook;
            timertest::handlerHook = [&pausedInterrupts, busInterrupt](const uint8_t timerNum)
            {
                ++pausedInterrupts;
                busInterrupt(timerNum);
            };
            const uint64_t t0 = sim::now() + 1000;
            peer.startDownload(t0);
            runMain(consumer, t0 + resumeAfterUs - sim::now());
            timertest::handlerHook = busInterrupt;
            CHECK(pausedInterrupts == 0);
            CHECK(consumer.received.empty());
            CHECK(peer.ours.empty()); // nothing sent while paused
            bus->resume();
            runMain(consumer, 60000);

            CHECK(consumer.received.size() == 1);
            CHECK(peer.download.attempts[0] >= 2);
            CHECK(peer.download.acknowledged[0]);

            // sending works after resume()
            send(groupWrite());
            runMain(consumer, 60000);
            CHECK(callback.finished == 1);
            CHECK(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus pause: pause() waits for the acknowledge of a received telegram, a queued telegram is sent "
          "after resume()",
          "[rp2350][bus][pause]")
{
    // Bus::canPause(): only IDLE or WAIT_50BT...; with waitForTelegramSent = false a
    // queued, not yet sent telegram stays queued. Without repetitions the library adds no random delay before sending
    // (WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE), so the time of the queued telegram is exact.
    startBus();
    bus->maxSendRetries(0);
    Peer peer;
    peer.attach();
    Consumer consumer;
    const auto remote = remoteGroupWrite(1);
    const uint64_t t0 = sim::now() + 1000;
    peer.send(t0, remote);
    sim::advance(t0 + 3000 - sim::now());
    send(groupWrite()); // queued during the reception
    sim::advance(3000);

    bus->pause(false);
    const uint64_t paused = sim::now();

    sim::advance(20000); // e.g. a flash write
    const TxFrame* ack = peer.acknowledgeOf({t0, remote});
    REQUIRE(ack != nullptr);
    CHECK(paused >= ack->endOfStopUs() - 5);
    CHECK(paused <= ack->endOfStopUs() + 20);
    CHECK(peer.dataFrames().empty());
    const uint64_t resumed = sim::now();
    bus->resume();
    sim::advance(60000);
    const auto data = peer.dataFrames();
    REQUIRE(data.size() == 1);
    // A frame needs at least 50 bit times line idle before it (KNX 03_02_02 2.3.1); after resume() the library does
    // not know how long the bus was idle and waits for it. What the library waits: INIT 42 bit times, then "9 bit times
    // more" (Bus::initState(), INIT with WAIT_50BIT_FOR_IDLE), + 1 us, 3 bit times more for low priority
    // (WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
    constexpr uint64_t WaitUs = bitTimesUs(2) + bitTimesUs(50) + 1 + bitTimesUs(3);
    static_assert(WaitUs - 5 >= bitTimesUs(50), "at least 50 bit times line idle");
    CHECK(std::llabs(static_cast<int64_t>(data[0].startUs() - resumed) - static_cast<int64_t>(WaitUs)) <= 5);
    CHECK(callback.lastSuccessful);
}

TEST_CASE("bus pause: pause(true) returns when the queued telegram is acknowledged", "[rp2350][bus][pause]")
{
    startBus();
    Peer peer;
    peer.attach();
    send(groupWrite());
    bus->pause(true);
    const uint64_t after = sim::now();
    REQUIRE(callback.finished == 1);
    CHECK(callback.lastSuccessful);
    REQUIRE(peer.sent.size() == 1); // the peer's ACK of our telegram
    // A frame has ended when no start bit follows within 13 bit times + 30 us of the start of its last character
    // (KNX 03_02_02 2.3.1, Figure 40, tcp), i.e. 2 bit times + 30 us after the stop bit. The library detects the end
    // of the acknowledge then (RECV_WAIT_FOR_STARTBIT_OR_TELEND).
    constexpr uint64_t EndOfFrameUs = bitTimesUs(2) + 30;
    CHECK(after >= peer.sent[0].endOfStopUs() + EndOfFrameUs - 5);
    CHECK(after <= peer.sent[0].endOfStopUs() + EndOfFrameUs + 20);
}

TEST_CASE("bus pause: pause() during repetitions waits until the telegram is finished", "[rp2350][bus][pause]")
{
    // Bus::canPause(): no pause while repeatTelegram ("we must retry within a certain time")
    startBus();
    Peer peer;
    peer.attach();
    peer.otherwise = Reply::None;
    send(groupWrite());
    sim::advance(20000); // first transmission done, no acknowledge
    const uint64_t before = sim::now();
    bus->pause(false);
    const uint64_t after = sim::now();
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
    REQUIRE(peer.dataFrames().size() == 4);
    // after the last repetition: acknowledge timeout (SEND_WAIT_FOR_RX_ACK), then the library waits until a
    // repetition could start (50 bit times after the acknowledge time-out, KNX 03_02_02 2.4.2 p. 40) and returns
    // 1 bit time before, when it would start to listen before sending (WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
    constexpr uint64_t IdleUs = NoAckRepeatGapUs;
    const uint64_t last = peer.dataFrames().back().endOfStopUs();
    INFO("pause() took " << after - before << " us, returned " << after - last << " us after the last frame");
    CHECK(after >= last + IdleUs - bitTimesUs(1) - 5);
    CHECK(after <= last + IdleUs + 5);
}

TEST_CASE("bus pause: download with a flash write (pause) after some telegrams loses nothing", "[rp2350][bus][pause]")
{
    // The application pauses the bus for the flash write when a telegram arrives. The peer repeats
    // the telegrams that came during the pause; with 3 repetitions this covers about 3 x 28 ms.
    for (const uint32_t flashUs: {2000u, 20000u, 50000u})
    {
        DYNAMIC_SECTION("flash write " << flashUs << " us after every 4th telegram")
        {
            DownloadResult r;
            uint32_t count = 0;
            runDownload(r, 12, 0, {},
                        [&count, flashUs]()
                        {
                            if (++count % 4 == 0)
                            {
                                bus->pause();
                                sim::advance(flashUs);
                                bus->resume();
                            }
                        });
            checkDelivered(r, 12);
            for (size_t i = 0; i < 12; ++i)
            {
                CHECK(r.peer->download.acknowledged[i]);
            }
        }
    }
}

TEST_CASE("bus pause: a pause longer than the peer's 3 repetitions loses the telegram on layer 2",
          "[rp2350][bus][pause]")
{
    // Not a firmware deviation, the limit for pause(): telegram, acknowledge slot and 50 bit times take
    // about 28 ms here (15 byte MemoryWrite), 3 repetitions (NACK_RETRY_DEFAULT) cover about 85 ms.
    // A longer pause loses the telegram that arrives meanwhile (the transport layer of the sender
    // would have to repeat it).
    DownloadResult r;
    uint32_t count = 0;
    runDownload(r, 6, 0, {},
                [&count]()
                {
                    if (++count == 2)
                    {
                        bus->pause();
                        sim::advance(100000);
                        bus->resume();
                    }
                });
    REQUIRE(r.peer->download.done);
    CHECK(r.consumer.received.size() == 5);
    CHECK_FALSE(r.peer->download.acknowledged[2]);
    for (const size_t i: {0u, 1u, 3u, 4u, 5u})
    {
        CHECK(r.peer->download.acknowledged[i]);
    }
}

