/*
 *  test_bus_monitor.cpp - Host tests of the bus monitor (CMake option SBLIB_BUS_MONITOR of the sblib) on the
 *                         simulated bus line: every frame on the bus, also faulty ones and the one-octet acknowledges,
 *                         is read with its octets, status and the time of its start bit by Bus::monitorRead().
 *
 *  Only built with the option (targets rp2350_bus_tests_monitor*). The other device is the model Peer of
 *  bus_test_support.h. The cases use the public interface of Bus only: frames in, monitor entries, telegram and
 *  frames of the library on the TX pin out. The frame layout is KNX 03_02_02 2.2.2 to 2.2.5, the faults are those of
 *  2.5.3 (parity, stop bit, check octet), the acknowledge octets are ShortAcknowledgeFrame of bus_const.h.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/eib/bus_const.h"
#include "sblib/eib/knx_tpdu.h"
#include "sblib/io_pin_names.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <ios>
#include <vector>

#include <hardware/gpio.h> // simulation: sim::

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

#ifndef SBLIB_BUS_MONITOR
#error "test_bus_monitor.cpp needs SBLIB_BUS_MONITOR"
#endif

namespace
{

    constexpr uint16_t SENDER = 0x1102;              // 1.1.2, the other device
    constexpr uint16_t FOREIGN_ADDRESS = 0x1201;     // 1.2.1, no device of ours
    constexpr uint16_t EXTRA_ADDRESS = 0x1283;       // 1.2.131, set as an additional address
    constexpr uint16_t UNKNOWN_GROUP = 0x0777;       // 0/7/119, not in the address table
    constexpr uint8_t TPCI = T_CONNECT_PDU;          // content of the frames
    constexpr uint8_t TPCI_OTHER = T_DISCONNECT_PDU; // another content, so two frames differ

    // Control field (octet 0) and the octet with address type, hop count and length (octet 5), KNX 03_02_02 2.2.2 to
    // 2.2.4, as used in test_bus_receive.cpp. Bit 7 of the length octet is the address type: 0 individual, 1 group.
    constexpr uint8_t CTRL_STANDARD_SYSTEM = 0xB0;   // standard frame, system priority, not repeated
    constexpr uint8_t CTRL_STANDARD_LOW = 0xBC;      // standard frame, low priority, not repeated
    constexpr uint8_t CTRL_PREAMBLE_FAULT = 0x01;    // bit of the control field that must be 0 (PREAMBLE_MASK)
    constexpr uint8_t CTRL_EXTENDED_LOW = 0x3C;      // extended frame, low priority, not repeated
    constexpr uint8_t LENGTH_INDIVIDUAL_HOP6 = 0x60; // individual address, hop count 6, no APDU octets
    constexpr uint8_t LENGTH_GROUP_HOP6_1 = 0xE1;    // group address, hop count 6, one APDU octet
    constexpr uint8_t EXT_FLAGS_INDIVIDUAL_HOP6 = 0x60; // extended frame octet 1: individual address, hop count 6
    constexpr uint8_t APCI_GROUP_WRITE_HIGH = 0x00;     // GroupValueWrite, upper bits
    constexpr uint8_t APCI_GROUP_WRITE_VALUE = 0x80;    // GroupValueWrite, the value is in the lower bits
    constexpr uint8_t FILL_OCTET = 0x55;                // content of the octets of the long frames
    constexpr uint8_t CHECKSUM_FAULT = 0x01;            // bit that is flipped in the check octet

    constexpr uint8_t LAST_VALUE = 0x3f;                // value of the last frame of the ring test (6 bit)
    constexpr uint32_t FRAMES_SENT = 2;                 // frames of the switching test
    constexpr uint64_t COLLISION_RUN_US = 100000;       // the collision, the repetition and the acknowledge

    constexpr uint64_t FIRST_FRAME_US = 1000;     // the first frame starts this long after the call
    constexpr uint64_t AFTER_FRAME_US = 10000;    // end of a frame to the next one: acknowledge slot and 50 bit times
    constexpr uint64_t SETTLE_US = 20000;         // time to run after the last frame
    constexpr uint64_t SMALL_SHIFT_US = 77;       // a start that is a little later (not a multiple of a bit time)
    constexpr uint64_t LARGE_SHIFT_US = 12345;    // a start that is much later
    constexpr int LATE_BIT_US = 40;               // data bits this late are marked as a timing error (jitter tests)
    constexpr uint32_t EXTENDED_APDU_LENGTH = 40; // APDU octets of the extended frame, fits the long build
    constexpr uint32_t ONE_OCTET = 1;
    constexpr uint32_t STOP_BIT = 10;             // position of the stop bit in a character
    constexpr uint32_t STOP_BIT_FAULT_US = 20;    // a 0 bit this long after the start of the stop bit
    constexpr uint8_t ALL_STATUS_BITS = MONITOR_FRAME_ERROR_Msk | MONITOR_BIT_ERROR_Msk | MONITOR_PARITY_ERROR_Msk |
                                        MONITOR_TRUNCATED_Msk;

    constexpr uint8_t TL_ON = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    constexpr uint8_t TL_OFF = BCU_STATUS_LINK_LAYER;
    constexpr uint8_t MONITORING = 0; // layer status without BCU_STATUS_LINK_LAYER: the library does not acknowledge

    std::vector<uint8_t> toIndividual(const uint16_t address, const uint8_t tpci = TPCI)
    {
        return withChecksum({CTRL_STANDARD_SYSTEM, static_cast<uint8_t>(SENDER >> 8),
                             static_cast<uint8_t>(SENDER & 0xff), static_cast<uint8_t>(address >> 8),
                             static_cast<uint8_t>(address & 0xff), LENGTH_INDIVIDUAL_HOP6, tpci});
    }

    std::vector<uint8_t> toGroup(const uint16_t address, const uint8_t value = 0)
    {
        return withChecksum({CTRL_STANDARD_LOW, static_cast<uint8_t>(SENDER >> 8), static_cast<uint8_t>(SENDER & 0xff),
                             static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address & 0xff),
                             LENGTH_GROUP_HOP6_1, APCI_GROUP_WRITE_HIGH,
                             static_cast<uint8_t>(APCI_GROUP_WRITE_VALUE | value)});
    }

    std::vector<uint8_t> checksumError(std::vector<uint8_t> frame)
    {
        frame.back() ^= CHECKSUM_FAULT;
        return frame;
    }

    // A fault of a frame as in test_bus_receive.cpp: shifted bit edges and extra pulses relative to the start
    struct Fault
    {
        BitOffset offset = noOffset;
        std::function<void(uint64_t t0)> extra;
    };

    // Parity bit of character n inverted, the data bits as sent: a 0 parity bit is left out, a 1 parity bit
    // becomes a 0 bit (extra pulse)
    Fault parityError(const std::vector<uint8_t>& frame, const size_t character)
    {
        const auto zeros = zeroBits(frame[character]);
        if (std::find(zeros.begin(), zeros.end(), 9u) != zeros.end())
        {
            return {[character](const size_t c, const uint32_t k)
                    {
                        if (c == character && k == 9)
                        {
                            return OmitBit;
                        }
                        return 0;
                    },
                    {}};
        }
        return {noOffset,
                [character](const uint64_t t0)
                { sim::remoteLow(t0 + character * RemoteCharUs + 9 * BitTime, PulseTime); }};
    }

    // A 0 bit inside the stop bit of character n (framing error)
    Fault stopBitError(const size_t character)
    {
        return {noOffset, [character](const uint64_t t0)
                {
                    sim::remoteLow(t0 + character * RemoteCharUs + STOP_BIT * BitTime + STOP_BIT_FAULT_US, PulseTime);
                }};
    }

    // Both faults in one frame
    Fault both(const Fault& a, const Fault& b)
    {
        return {[a, b](const size_t character, const uint32_t k)
                {
                    const int first = a.offset(character, k);
                    if (first == OmitBit)
                    {
                        return OmitBit;
                    }
                    return first + b.offset(character, k);
                },
                [a, b](const uint64_t t0)
                {
                    if (a.extra)
                    {
                        a.extra(t0);
                    }
                    if (b.extra)
                    {
                        b.extra(t0);
                    }
                }};
    }

    // Data and parity bits late: a timing error that the library marks and accepts
    Fault lateBits()
    {
        return {[](const size_t, const uint32_t k)
                {
                    if (k == 0)
                    {
                        return 0;
                    }
                    return LATE_BIT_US;
                },
                {}};
    }

    // A frame to be sent by the other device, from `atUs` after the start of the run
    struct Item
    {
        uint64_t atUs = 0;
        std::vector<uint8_t> bytes;
        Fault fault;
    };

    // Items one after the other: each starts when the one before and the acknowledge slot are over
    std::vector<Item> inOrder(const std::vector<std::vector<uint8_t>>& frames)
    {
        std::vector<Item> items;
        uint64_t at = FIRST_FRAME_US;
        for (const auto& frame: frames)
        {
            items.push_back({at, frame, {}});
            at += frame.size() * RemoteCharUs + AFTER_FRAME_US;
        }
        return items;
    }

    struct Outcome
    {
        std::vector<Bus::MonitorFrame> frames; // what the monitor holds at the end
        std::vector<uint64_t> starts;          // start of each item, as sent
        std::vector<std::vector<uint8_t>> taken;     // frames passed up in Bus::telegram
        std::vector<std::vector<uint8_t>> ownFrames; // frames and acknowledges this device sent
        uint32_t lost = 0;
        uint32_t seen = 0;
    };

    std::vector<uint8_t> octets(const Bus::MonitorFrame& frame)
    {
        return {frame.data, frame.data + frame.len};
    }

    std::vector<Bus::MonitorFrame> readAll()
    {
        std::vector<Bus::MonitorFrame> frames;
        Bus::MonitorFrame monitored{};
        while (bus->monitorRead(monitored))
        {
            frames.push_back(monitored);
        }
        return frames;
    }

    // Fresh bus, the other device sends the items, the application takes every telegram at once.
    // `monitor` is the state of the monitor from the start, `layerStatus` that of the link and transport layer.
    Outcome play(const std::vector<Item>& items, const bool monitor, const uint8_t layerStatus = TL_ON,
                 const bool consume = true, const std::function<void()>& setup = {})
    {
        startBus();
        callback.layerStatus = layerStatus;
        bus->monitorMode(monitor);
        if (setup)
        {
            setup();
        }
        Peer peer;
        peer.attach();
        Consumer consumer;
        const uint64_t t0 = sim::now();
        Outcome o;
        uint64_t end = 0;
        for (const auto& item: items)
        {
            peer.send(t0 + item.atUs, item.bytes, item.fault.offset);
            if (item.fault.extra)
            {
                item.fault.extra(t0 + item.atUs);
            }
            o.starts.push_back(t0 + item.atUs);
            end = std::max(end, item.atUs + item.bytes.size() * RemoteCharUs);
        }
        if (consume)
        {
            runMain(consumer, end + SETTLE_US);
        }
        else
        {
            sim::advance(end + SETTLE_US);
        }
        o.frames = readAll();
        o.taken = consumer.received;
        if (!consume && bus->telegramReceived())
        {
            o.taken.emplace_back(bus->telegram, bus->telegram + bus->telegramLen);
        }
        for (const auto& ours: peer.ours)
        {
            o.ownFrames.push_back(ours.bytes());
        }
        o.lost = bus->monitorLost();
        o.seen = bus->monitorSeen();
        return o;
    }

    Outcome playFrames(const std::vector<std::vector<uint8_t>>& frames, const bool monitor = true,
                       const uint8_t layerStatus = TL_ON, const bool consume = true)
    {
        return play(inOrder(frames), monitor, layerStatus, consume);
    }

    // One entry: the frame as sent, status, start time (low 32 bit of the start bit of its first character)
    void checkEntry(const Outcome& o, const size_t index, const std::vector<uint8_t>& bytes, const uint8_t status)
    {
        REQUIRE(o.frames.size() > index);
        INFO("entry " << index);
        CHECK(octets(o.frames[index]) == bytes);
        CHECK(o.frames[index].status == status);
        CHECK(o.frames[index].startUs == static_cast<uint32_t>(o.starts[index]));
    }

    // Control octet of an extended frame of apduLength octets to our own address, with check octet
    std::vector<uint8_t> extendedToOwn(const uint32_t apduLength)
    {
        std::vector<uint8_t> frame = {CTRL_EXTENDED_LOW, EXT_FLAGS_INDIVIDUAL_HOP6, static_cast<uint8_t>(SENDER >> 8),
                                      static_cast<uint8_t>(SENDER & 0xff), static_cast<uint8_t>(OwnAddress >> 8),
                                      static_cast<uint8_t>(OwnAddress & 0xff), static_cast<uint8_t>(apduLength), TPCI};
        frame.resize(frame.size() + apduLength, FILL_OCTET);
        return withChecksum(frame);
    }

    // A standard frame to a foreign address, with `octetCount` octets including the check octet
    std::vector<uint8_t> foreignOfLength(const size_t octetCount)
    {
        std::vector<uint8_t> frame = toIndividual(FOREIGN_ADDRESS);
        frame.pop_back();
        frame.resize(octetCount - 1, FILL_OCTET);
        return withChecksum(frame);
    }

} // namespace

TEST_CASE("bus monitor: a correct frame is stored with its octets, no status and the time of its start bit",
          "[rp2350][bus][monitor]")
{
    const auto frame = toGroup(GroupAddress, 1);
    const Outcome o = playFrames({frame});
    REQUIRE(o.frames.size() == 1);
    checkEntry(o, 0, frame, 0);
    CHECK(o.frames[0].len == frame.size());
    CHECK(o.seen == 1);
    CHECK(o.lost == 0);
    // the frame is also passed up as without the monitor, and our own acknowledge is not a frame of the monitor
    REQUIRE(o.taken.size() == 1);
    CHECK(o.taken[0] == frame);
    REQUIRE(o.ownFrames.size() == 1);
    CHECK(o.ownFrames[0] == std::vector<uint8_t>{SB_BUS_ACK});
}

TEST_CASE("bus monitor: the status of a faulty frame, one fault each", "[rp2350][bus][monitor]")
{
    const auto frame = toIndividual(OwnAddress);

    SECTION("check octet: no status bit, the octets as received")
    {
        const auto faulty = checksumError(frame);
        const Outcome o = playFrames({faulty});
        checkEntry(o, 0, faulty, 0);
    }
    SECTION("parity of a character: parity error")
    {
        // a 0 and a 1 parity bit among them
        for (const size_t character: {SOURCE_HIGH_OCTET, TPCI_OCTET, frame.size() - 1})
        {
            INFO("character " << character);
            auto items = inOrder({frame});
            items[0].fault = parityError(frame, character);
            checkEntry(play(items, true), 0, frame, MONITOR_PARITY_ERROR_Msk);
        }
    }
    SECTION("stop bit: frame error")
    {
        auto items = inOrder({frame});
        items[0].fault = stopBitError(SOURCE_LOW_OCTET);
        checkEntry(play(items, true), 0, frame, MONITOR_FRAME_ERROR_Msk);
    }
    SECTION("preamble of the control field: frame error")
    {
        auto faulty = frame;
        faulty[CONTROL_OCTET] |= CTRL_PREAMBLE_FAULT;
        faulty.back() ^= CTRL_PREAMBLE_FAULT; // the check octet matches the changed octet
        checkEntry(playFrames({faulty}), 0, faulty, MONITOR_FRAME_ERROR_Msk);
    }
    SECTION("bit timing: bit error")
    {
        auto items = inOrder({frame});
        items[0].fault = lateBits();
        checkEntry(play(items, true), 0, frame, MONITOR_BIT_ERROR_Msk);
    }
    SECTION("more octets than the buffer holds: truncated and frame error")
    {
        const auto longFrame = foreignOfLength(TelegramBufferSize + ONE_OCTET);
        const Outcome o = playFrames({longFrame});
        REQUIRE(o.frames.size() == 1);
        const std::vector<uint8_t> kept(longFrame.begin(), longFrame.begin() + TelegramBufferSize);
        CHECK(o.frames[0].len == TelegramBufferSize);
        CHECK(octets(o.frames[0]) == kept);
        CHECK(o.frames[0].status == (MONITOR_TRUNCATED_Msk | MONITOR_FRAME_ERROR_Msk));
        CHECK(o.frames[0].startUs == static_cast<uint32_t>(o.starts[0]));
    }
    SECTION("a frame that fits the buffer exactly is not truncated")
    {
        const auto exact = foreignOfLength(TelegramBufferSize);
        const Outcome o = playFrames({exact});
        checkEntry(o, 0, exact, 0);
    }
    SECTION("two faults add their bits")
    {
        auto items = inOrder({frame});
        items[0].fault = both(parityError(frame, DESTINATION_HIGH_OCTET), stopBitError(DESTINATION_LOW_OCTET));
        const Outcome o = play(items, true);
        checkEntry(o, 0, frame, MONITOR_PARITY_ERROR_Msk | MONITOR_FRAME_ERROR_Msk);
    }
    SECTION("no fault sets a bit that is not used")
    {
        const Outcome o = playFrames({frame});
        CHECK((o.frames[0].status & ~ALL_STATUS_BITS) == 0);
    }
}

TEST_CASE("bus monitor: ACK, NAK and BUSY are entries of their own", "[rp2350][bus][monitor]")
{
    for (const uint8_t acknowledge: {SB_BUS_ACK, SB_BUS_NACK, SB_BUS_BUSY})
    {
        DYNAMIC_SECTION("acknowledge octet " << std::hex << static_cast<int>(acknowledge))
        {
            const Outcome o = playFrames({{acknowledge}});
            checkEntry(o, 0, {acknowledge}, 0);
            CHECK(o.frames[0].len == ONE_OCTET);
            CHECK(o.seen == 1);
        }
    }
    SECTION("a frame to another device and the acknowledge that follows: two entries in order")
    {
        const auto frame = toIndividual(FOREIGN_ADDRESS);
        const uint64_t ackAt = FIRST_FRAME_US + (frame.size() - 1) * RemoteCharUs + StopEndUs + AckDelayUs;
        const Outcome o = play({{FIRST_FRAME_US, frame, {}}, {ackAt, {SB_BUS_ACK}, {}}}, true);
        REQUIRE(o.frames.size() == 2);
        checkEntry(o, 0, frame, 0);
        checkEntry(o, 1, {SB_BUS_ACK}, 0);
        CHECK(o.frames[1].startUs - o.frames[0].startUs == ackAt - FIRST_FRAME_US);
    }
    SECTION("an acknowledge octet with a parity error")
    {
        auto items = inOrder({{SB_BUS_ACK}});
        items[0].fault = parityError({SB_BUS_ACK}, 0);
        checkEntry(play(items, true), 0, {SB_BUS_ACK}, MONITOR_PARITY_ERROR_Msk);
    }
}

TEST_CASE("bus monitor: a repetition is a frame of its own", "[rp2350][bus][monitor]")
{
    const auto first = toIndividual(OwnAddress);
    const auto second = repeated(first);
    REQUIRE(second != first);
    const Outcome o = playFrames({first, second});
    REQUIRE(o.frames.size() == 2);
    checkEntry(o, 0, first, 0);
    checkEntry(o, 1, second, 0);
    // the normal path takes the repetition of a frame it has already passed up only once (Bus::handleTelegram())
    CHECK(o.taken.size() == 1);
}

TEST_CASE("bus monitor: the receive buffer in use does not hide a frame from the monitor", "[rp2350][bus][monitor]")
{
    const auto first = toIndividual(OwnAddress, TPCI);
    const auto next = toIndividual(OwnAddress, TPCI_OTHER);
    const auto again = repeated(first);
    const Outcome o = playFrames({first, next, again}, true, TL_ON, false); // the application takes nothing
    REQUIRE(o.frames.size() == 3);
    checkEntry(o, 0, first, 0);
    checkEntry(o, 1, next, 0);
    checkEntry(o, 2, again, 0);
    // the buffer still holds the first frame: the library neither took nor answered the next one
    REQUIRE(o.taken.size() == 1);
    CHECK(o.taken[0] == first);
    CHECK(o.seen == 3);
    CHECK(o.lost == 0);
}

TEST_CASE("bus monitor: frames to our own, a foreign, a group and an additional address", "[rp2350][bus][monitor]")
{
    std::vector<std::vector<uint8_t>> frames = {
            toIndividual(OwnAddress),         toIndividual(FOREIGN_ADDRESS, TPCI_OTHER), toGroup(GroupAddress, 1),
            toGroup(UNKNOWN_GROUP, 2),        toIndividual(OwnAddress, TPCI_OTHER),
    };
    SECTION("transport layer on and off")
    {
        for (const uint8_t layerStatus: {TL_ON, TL_OFF})
        {
            const Outcome o = playFrames(frames, true, layerStatus);
            REQUIRE(o.frames.size() == frames.size());
            for (size_t i = 0; i < frames.size(); ++i)
            {
                checkEntry(o, i, frames[i], 0);
            }
        }
    }
#ifdef SBLIB_BUS_EXTRA_ADDRESSES
    SECTION("an additional address, set and not set")
    {
        frames.push_back(toIndividual(EXTRA_ADDRESS, TPCI_OTHER));
        const auto set = [] { REQUIRE(bus->setExtraAddress(0, EXTRA_ADDRESS)); };
        for (const bool isSet: {false, true})
        {
            std::function<void()> setup;
            if (isSet)
            {
                setup = set;
            }
            const Outcome o = play(inOrder(frames), true, TL_ON, true, setup);
            REQUIRE(o.frames.size() == frames.size());
            checkEntry(o, frames.size() - 1, frames.back(), 0);
        }
    }
#endif
}

TEST_CASE("bus monitor: an extended frame is stored whole in the long build, cut off in the standard one",
          "[rp2350][bus][monitor]")
{
    const auto frame = extendedToOwn(EXTENDED_APDU_LENGTH);
    const Outcome o = playFrames({frame});
    REQUIRE(o.frames.size() == 1);
    if (frame.size() <= TelegramBufferSize)
    {
        checkEntry(o, 0, frame, 0);
        CHECK(o.frames[0].len == frame.size());
        REQUIRE(o.taken.size() == 1);
        CHECK(o.taken[0] == frame);
    }
    else
    {
        CHECK(o.frames[0].len == TelegramBufferSize);
        CHECK((o.frames[0].status & MONITOR_TRUNCATED_Msk) != 0);
    }
}

TEST_CASE("bus monitor: the start time is the first falling edge of the frame", "[rp2350][bus][monitor]")
{
    const auto frame = toGroup(GroupAddress, 3);
    // different positions of the frame on the time axis, also with a start bit that is not the first edge seen
    for (const uint64_t delay: {FIRST_FRAME_US, FIRST_FRAME_US + SMALL_SHIFT_US, FIRST_FRAME_US + LARGE_SHIFT_US})
    {
        DYNAMIC_SECTION("frame starts " << delay << " us after the start of the run")
        {
            const Outcome o = play({{delay, frame, {}}}, true);
            REQUIRE(o.frames.size() == 1);
            CHECK(o.frames[0].startUs == static_cast<uint32_t>(o.starts[0]));
        }
    }
    SECTION("each frame has its own start")
    {
        const std::vector<std::vector<uint8_t>> frames = {frame, toGroup(GroupAddress, 4), toGroup(GroupAddress, 5)};
        const Outcome o = playFrames(frames);
        REQUIRE(o.frames.size() == frames.size());
        for (size_t i = 0; i < frames.size(); ++i)
        {
            checkEntry(o, i, frames[i], 0);
        }
    }
}

TEST_CASE("bus monitor: a full ring drops the newer frames and counts them, then takes frames again",
          "[rp2350][bus][monitor]")
{
    constexpr uint32_t MORE_FRAMES = 4; // beyond the depth of the ring
    constexpr uint32_t FRAMES = SBLIB_BUS_MONITOR_DEPTH + MORE_FRAMES;
    std::vector<std::vector<uint8_t>> frames;
    for (uint32_t i = 0; i < FRAMES; ++i)
    {
        frames.push_back(toGroup(GroupAddress, static_cast<uint8_t>(i)));
    }
    startBus();
    bus->monitorMode(true);
    Consumer consumer;
    const uint64_t t0 = sim::now();
    uint64_t at = FIRST_FRAME_US;
    std::vector<uint64_t> starts;
    for (const auto& f: frames)
    {
        remoteSend(t0 + at, f);
        starts.push_back(t0 + at);
        at += f.size() * RemoteCharUs + AFTER_FRAME_US;
    }
    runMain(consumer, at + SETTLE_US); // the monitor is not read meanwhile

    CHECK(bus->monitorSeen() == FRAMES);
    CHECK(bus->monitorLost() == MORE_FRAMES);
    const auto kept = readAll();
    REQUIRE(kept.size() == SBLIB_BUS_MONITOR_DEPTH);
    for (uint32_t i = 0; i < SBLIB_BUS_MONITOR_DEPTH; ++i) // the older frames stay, in order
    {
        INFO("entry " << i);
        CHECK(octets(kept[i]) == frames[i]);
        CHECK(kept[i].startUs == static_cast<uint32_t>(starts[i]));
    }
    Bus::MonitorFrame none{};
    CHECK_FALSE(bus->monitorRead(none));

    // taken out: the ring has room again
    const auto after = toGroup(GroupAddress, LAST_VALUE);
    remoteSend(sim::now() + FIRST_FRAME_US, after);
    runMain(consumer, after.size() * RemoteCharUs + SETTLE_US);
    const auto next = readAll();
    REQUIRE(next.size() == 1);
    CHECK(octets(next[0]) == after);
    CHECK(bus->monitorSeen() == FRAMES + 1);
    CHECK(bus->monitorLost() == MORE_FRAMES);
}

TEST_CASE("bus monitor: switching empties the ring and the counters", "[rp2350][bus][monitor]")
{
    const auto frame = toGroup(GroupAddress, 1);
    for (const bool to: {true, false})
    {
        DYNAMIC_SECTION("switch to " << std::boolalpha << to << " while the ring holds frames")
        {
            startBus();
            bus->monitorMode(true);
            Consumer consumer;
            remoteSend(sim::now() + FIRST_FRAME_US, frame);
            remoteSend(sim::now() + FIRST_FRAME_US + frame.size() * RemoteCharUs + AFTER_FRAME_US, frame);
            runMain(consumer, FRAMES_SENT * (frame.size() * RemoteCharUs + AFTER_FRAME_US) + SETTLE_US);
            CHECK(bus->monitorSeen() == FRAMES_SENT);
            bus->monitorMode(to);
            Bus::MonitorFrame none{};
            CHECK_FALSE(bus->monitorRead(none));
            CHECK(bus->monitorSeen() == 0);
            CHECK(bus->monitorLost() == 0);
        }
    }
    SECTION("switching on again does not bring back what was read or dropped")
    {
        startBus();
        bus->monitorMode(true);
        Consumer consumer;
        remoteSend(sim::now() + FIRST_FRAME_US, frame);
        runMain(consumer, frame.size() * RemoteCharUs + SETTLE_US);
        bus->monitorMode(true);
        remoteSend(sim::now() + FIRST_FRAME_US, toGroup(GroupAddress, 2));
        runMain(consumer, frame.size() * RemoteCharUs + SETTLE_US);
        const auto frames = readAll();
        REQUIRE(frames.size() == 1);
        CHECK(octets(frames[0]) == toGroup(GroupAddress, 2));
        CHECK(bus->monitorSeen() == 1);
    }
}

TEST_CASE("bus monitor: switched off, nothing is stored or counted", "[rp2350][bus][monitor]")
{
    const std::vector<std::vector<uint8_t>> frames = {toIndividual(OwnAddress), {SB_BUS_ACK},
                                                      checksumError(toGroup(GroupAddress)), toGroup(GroupAddress, 1)};
    SECTION("never switched on")
    {
        const Outcome o = playFrames(frames, false);
        CHECK(o.frames.empty());
        CHECK(o.seen == 0);
        CHECK(o.lost == 0);
    }
    SECTION("switched off after use")
    {
        startBus();
        bus->monitorMode(true);
        bus->monitorMode(false);
        Consumer consumer;
        remoteSend(sim::now() + FIRST_FRAME_US, frames[0]);
        runMain(consumer, frames[0].size() * RemoteCharUs + SETTLE_US);
        CHECK(readAll().empty());
        CHECK(bus->monitorSeen() == 0);
    }
    // counter-check: the same frames are stored with the monitor on
    CHECK(playFrames(frames, true).frames.size() == frames.size());
}

TEST_CASE("bus monitor: the monitor does not change the normal receive path", "[rp2350][bus][monitor]")
{
    // The same frames with the monitor off and on: the frames passed up and the answers of the library are equal,
    // for correct and faulty frames, a repetition and a buffer that is in use.
    const auto own = toIndividual(OwnAddress);
    const std::vector<std::vector<uint8_t>> frames = {
            own,
            repeated(own),
            toGroup(GroupAddress, 1),
            checksumError(toIndividual(OwnAddress, TPCI_OTHER)),
            toIndividual(FOREIGN_ADDRESS),
            {SB_BUS_ACK},
            toGroup(UNKNOWN_GROUP, 2),
    };
    for (const uint8_t layerStatus: {TL_ON, TL_OFF, MONITORING})
    {
        for (const bool consume: {true, false})
        {
            DYNAMIC_SECTION("layer status " << static_cast<int>(layerStatus) << ", taken " << std::boolalpha << consume)
            {
                const Outcome off = playFrames(frames, false, layerStatus, consume);
                const Outcome on = playFrames(frames, true, layerStatus, consume);
                CHECK(on.taken == off.taken);
                CHECK(on.ownFrames == off.ownFrames);
                CHECK(on.frames.size() == frames.size());
                CHECK(off.frames.empty());
            }
        }
    }
}

TEST_CASE("bus monitor: without the link layer bit the library acknowledges nothing and the monitor sees every frame",
          "[rp2350][bus][monitor]")
{
    // The existing way to a passive device (Bus::handleTelegram(), suppressAck): no BCU_STATUS_LINK_LAYER in the layer
    // status. The monitor adds nothing to it.
    const std::vector<std::vector<uint8_t>> frames = {
            toIndividual(OwnAddress),
            toIndividual(FOREIGN_ADDRESS, TPCI_OTHER),
            toGroup(GroupAddress, 1),
            checksumError(toIndividual(OwnAddress)),
            {SB_BUS_ACK},
            {SB_BUS_NACK},
            {SB_BUS_BUSY},
    };
    const Outcome quiet = playFrames(frames, true, MONITORING);
    CHECK(quiet.ownFrames.empty()); // no ACK, NAK or BUSY, no frame
    REQUIRE(quiet.frames.size() == frames.size());
    for (size_t i = 0; i < frames.size(); ++i)
    {
        checkEntry(quiet, i, frames[i], 0);
    }
    // counter-check: with the link layer bit the same frames to us are acknowledged
    const Outcome normal = playFrames(frames, true, TL_ON);
    CHECK_FALSE(normal.ownFrames.empty());
    CHECK(normal.frames.size() == frames.size());
}

TEST_CASE("bus monitor: frames that this device sends are not stored, the acknowledge of the other device is",
          "[rp2350][bus][monitor]")
{
    startBus();
    bus->monitorMode(true);
    Peer peer;
    peer.attach();
    const auto sent = send(groupWrite());
    const auto chars = runUntilSent(sent.size());
    checkFrame(chars, 0, sent);
    sim::advance(SETTLE_US);
    const auto frames = readAll();
    REQUIRE(frames.size() == 1); // the ACK of the peer, not our frame
    CHECK(octets(frames[0]) == std::vector<uint8_t>{SB_BUS_ACK});
    CHECK(frames[0].status == 0);
    CHECK(bus->monitorSeen() == 1);
}

TEST_CASE("bus monitor: a frame of this device that ends in a collision is stored as received, from our start bit",
          "[rp2350][bus][monitor]")
{
    // The library reads its own octets back only in a collision (Bus::timerInterruptHandler(), SEND_BITS_OF_BYTE) and
    // then goes on receiving the frame of the other device. The entry holds that frame and starts with the start bit
    // of this device (seen on the RX pin 2 us after the pulse on TX, echoDelayUs of startBus()).
    constexpr int64_t START_TOLERANCE_US = 5;
    startBus();
    bus->monitorMode(true);
    Peer peer;
    peer.attach();
    const auto other = remoteGroupWrite(0);
    peer.collideWith.push_back(other);
    Consumer consumer;
    send(groupWrite());
    runMain(consumer, COLLISION_RUN_US);

    const auto data = peer.dataFrames();
    REQUIRE_FALSE(data.empty());
    CHECK(data[0].collided);
    const auto frames = readAll();
    REQUIRE_FALSE(frames.empty());
    CHECK(octets(frames[0]) == other);
    CHECK(frames[0].status == 0);
    const int64_t offsetUs = static_cast<int64_t>(frames[0].startUs) - static_cast<int64_t>(data[0].startUs());
    CHECK(offsetUs >= 0);
    CHECK(offsetUs <= START_TOLERANCE_US);
}

namespace
{

    // the monitor is switched in the middle of a frame, after this many characters
    constexpr size_t SWITCH_AFTER_CHARS = 3;

    // The other device sends the frames at the given times (us after the call); `switches` calls monitorMode() at the
    // given times, from the main program as the hardware simulation runs. Returns what the monitor holds at the end.
    struct Switch
    {
        uint64_t atUs;
        bool on;
    };

    Outcome playWithSwitches(const std::vector<Item>& items, const std::vector<Switch>& switches)
    {
        startBus();
        Consumer consumer;
        const uint64_t t0 = sim::now();
        Outcome o;
        uint64_t end = 0;
        for (const auto& item: items)
        {
            remoteSend(t0 + item.atUs, item.bytes);
            o.starts.push_back(t0 + item.atUs);
            end = std::max(end, item.atUs + item.bytes.size() * RemoteCharUs);
        }
        for (const auto& s: switches)
        {
            sim::atHardware(t0 + s.atUs, [on = s.on]() { bus->monitorMode(on); });
        }
        runMain(consumer, end + SETTLE_US);
        o.frames = readAll();
        o.seen = bus->monitorSeen();
        o.lost = bus->monitorLost();
        return o;
    }

} // namespace

TEST_CASE("bus monitor: switched on in the middle of a frame, that frame is not stored, the next one is",
          "[rp2350][bus][monitor]")
{
    const auto running = toGroup(GroupAddress, 1);
    const auto next = toGroup(GroupAddress, 2);
    const uint64_t nextAt = FIRST_FRAME_US + running.size() * RemoteCharUs + AFTER_FRAME_US;
    const Outcome o = playWithSwitches({{FIRST_FRAME_US, running, {}}, {nextAt, next, {}}},
                                       {{FIRST_FRAME_US + SWITCH_AFTER_CHARS * RemoteCharUs, true}});
    REQUIRE(o.frames.size() == 1);
    CHECK(octets(o.frames[0]) == next);
    CHECK(o.frames[0].status == 0);
    CHECK(o.frames[0].startUs == static_cast<uint32_t>(o.starts[1]));
    CHECK(o.seen == 1);
    CHECK(o.lost == 0);
}

TEST_CASE("bus monitor: switched on between a frame and its acknowledge, the acknowledge is stored",
          "[rp2350][bus][monitor]")
{
    const auto frame = toIndividual(FOREIGN_ADDRESS);
    const uint64_t frameEnd = FIRST_FRAME_US + (frame.size() - 1) * RemoteCharUs + StopEndUs;
    const uint64_t ackAt = frameEnd + AckDelayUs;
    constexpr uint64_t SWITCH_BEFORE_ACK_US = 500;
    const Outcome o = playWithSwitches({{FIRST_FRAME_US, frame, {}}, {ackAt, {SB_BUS_ACK}, {}}},
                                       {{ackAt - SWITCH_BEFORE_ACK_US, true}});
    REQUIRE(o.frames.size() == 1);
    CHECK(octets(o.frames[0]) == std::vector<uint8_t>{SB_BUS_ACK});
    CHECK(o.frames[0].status == 0);
    CHECK(o.frames[0].startUs == static_cast<uint32_t>(o.starts[1]));
    CHECK(o.seen == 1);
}

TEST_CASE("bus monitor: switched off in the middle of a frame and on again at once, that frame is not stored",
          "[rp2350][bus][monitor]")
{
    const auto running = toGroup(GroupAddress, 1);
    const auto next = toGroup(GroupAddress, 2);
    const uint64_t nextAt = FIRST_FRAME_US + running.size() * RemoteCharUs + AFTER_FRAME_US;
    const uint64_t switchAt = FIRST_FRAME_US + SWITCH_AFTER_CHARS * RemoteCharUs;
    // on from the start (first switch at 0), then off and on in the middle of the first frame
    const Outcome o = playWithSwitches({{FIRST_FRAME_US, running, {}}, {nextAt, next, {}}},
                                       {{0, true}, {switchAt, false}, {switchAt, true}});
    REQUIRE(o.frames.size() == 1);
    CHECK(octets(o.frames[0]) == next);
    CHECK(o.frames[0].startUs == static_cast<uint32_t>(o.starts[1]));
    CHECK(o.seen == 1);
    // counter-check: without the switching both frames are stored
    const Outcome both = playWithSwitches({{FIRST_FRAME_US, running, {}}, {nextAt, next, {}}}, {{0, true}});
    CHECK(both.frames.size() == 2);
}

#ifdef SBLIB_BUS_ACK_FILTER
namespace
{
    // Foreign addresses, one for each answer of the acknowledge filter (Bus::setAckFilter); a coupler answers so for
    // the frames it routes (KNX 03_03_03 v02.01.01 2.4.2.4.4, p. 14)
    constexpr uint16_t FOREIGN_NOT_TAKEN = 0x1201; // 1.2.1, no acknowledge
    constexpr uint16_t FOREIGN_TAKEN = 0x1202;     // 1.2.2, ACK: taken like a frame to the own address
    constexpr uint16_t FOREIGN_NACKED = 0x1203;    // 1.2.3, NACK
    constexpr uint16_t FOREIGN_BUSY = 0x1204;      // 1.2.4, BUSY
    constexpr uint8_t DESTINATION_HIGH_INDEX = 3;  // octets 3 and 4: destination address (KNX 03_02_02 2.2.4)
    constexpr uint8_t DESTINATION_LOW_INDEX = 4;
    constexpr uint8_t BITS_PER_OCTET = 8;

    // The filter: the acknowledge by the destination address of the frame
    LinkAcknowledge acknowledgeByDestination(void* context, const uint8_t* frame, const uint16_t length)
    {
        const auto destination =
                static_cast<uint16_t>((frame[DESTINATION_HIGH_INDEX] << BITS_PER_OCTET) | frame[DESTINATION_LOW_INDEX]);
        if (destination == FOREIGN_TAKEN)
        {
            return LinkAcknowledge::Ack;
        }
        if (destination == FOREIGN_NACKED)
        {
            return LinkAcknowledge::Nack;
        }
        if (destination == FOREIGN_BUSY)
        {
            return LinkAcknowledge::Busy;
        }
        return LinkAcknowledge::None;
    }
} // namespace

TEST_CASE("bus monitor: with the acknowledge filter of a coupler every frame is stored, whatever the acknowledge",
          "[rp2350][bus][monitor][ackFilter]")
{
    // The monitor does not change the receive path (Bus::monitorMode): a frame that the filter acknowledges, refuses
    // with NACK or BUSY or leaves without an acknowledge is a frame on the bus as any other one
    const std::vector<std::vector<uint8_t>> frames = {
            toIndividual(OwnAddress),
            toGroup(GroupAddress, 1),
            toIndividual(FOREIGN_NOT_TAKEN, TPCI_OTHER),
            toIndividual(FOREIGN_TAKEN),
            toIndividual(FOREIGN_NACKED, TPCI_OTHER),
            toIndividual(FOREIGN_BUSY),
    };
    const Outcome o = play(inOrder(frames), true, TL_ON, true,
                           [] { bus->setAckFilter(acknowledgeByDestination, nullptr); });
    bus->setAckFilter(nullptr, nullptr);
    REQUIRE(o.frames.size() == frames.size());
    for (size_t i = 0; i < frames.size(); ++i)
    {
        checkEntry(o, i, frames[i], 0);
    }
    CHECK(o.seen == frames.size());
    CHECK(o.lost == 0);
    // the acknowledges of this device are sent as without the monitor and are no entries of it: ACK for the own
    // address, the group of the address table and the frame the filter takes, then NACK and BUSY of the filter
    const std::vector<std::vector<uint8_t>> acknowledges = {
            {SB_BUS_ACK}, {SB_BUS_ACK}, {SB_BUS_ACK}, {SB_BUS_NACK}, {SB_BUS_BUSY}};
    CHECK(o.ownFrames == acknowledges);
    // the frame the filter takes is passed up with the own ones
    const std::vector<std::vector<uint8_t>> taken = {frames[0], frames[1], frames[3]};
    CHECK(o.taken == taken);
}
#endif
