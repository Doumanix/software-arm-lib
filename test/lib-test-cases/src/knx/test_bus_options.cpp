/*
 * The optional hooks of the bus on the line model: result of the sending processes (SBLIB_BUS_SEND_RESULT), the sender
 * address that stays (SBLIB_BUS_SEND_KEEP_SOURCE), additional physical addresses (SBLIB_BUS_EXTRA_ADDRESSES) and the
 * acknowledge filter of a coupler with its receive queue and its hold (SBLIB_BUS_ACK_FILTER)
 *
 * The cases of an option exist only if the library is built with it (preset x64_bus_options). Without the options
 * the file has no case. The bus monitor needs the edge capture time of the RP2350 and is tested in test/rp2350-host.
 * The expected frames are written from the telegram layout (KNX 03_02_02), not taken from the bus.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"

#include <bus_line_model.h>
#include <sblib/eib/bus_const.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

#if defined(SBLIB_BUS_SEND_RESULT) || defined(SBLIB_BUS_SEND_KEEP_SOURCE) || defined(SBLIB_BUS_EXTRA_ADDRESSES) || \
        defined(SBLIB_BUS_ACK_FILTER)

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;

namespace
{
    constexpr uint16_t REMOTE_ADDRESS = 0x1201;      //!< the other device on the line
    constexpr uint16_t FOREIGN_SOURCE = 0x2345;      //!< a sender address that is not the one of the bus
    constexpr uint16_t GROUP_ADDRESS = 0x0A01;       //!< destination of the frames the bus sends
    constexpr uint8_t CONTROL_LOW_PRIORITY = 0xBC;   //!< standard frame, not repeated flag set, low priority
    constexpr uint8_t CONTROL_SYSTEM_PRIORITY = 0xB0; //!< standard frame, system priority
    constexpr uint8_t LENGTH_GROUP_1 = 0xE1;          //!< group address, hop count 6, 1 octet of data
    constexpr uint8_t LENGTH_PHYSICAL_0 = 0x60;       //!< physical address, hop count 6, no data
    constexpr uint8_t GROUP_VALUE_WRITE_HIGH = 0x00;  //!< TPCI/APCI octets of A_GroupValue_Write with the value 1
    constexpr uint8_t GROUP_VALUE_WRITE_LOW = 0x81;
    constexpr uint8_t T_CONNECT = 0x80;               //!< TPCI of a connection request
    constexpr size_t TRANSMISSIONS_WITHOUT_ACK = 4;   //!< first transmission and 3 repetitions (KNX 03_02_02 2.4.2)
    constexpr size_t ONE_TRANSMISSION = 1;            //!< the frame itself, without repetitions
    constexpr uint8_t NO_REPETITIONS = 0;             //!< nak_retry or busy_retry 0 (KNX 03_02_02 2.4.2, p. 40)
    constexpr uint8_t ONE_REPETITION = 1;
    //! The repetitions of a routed frame: up to 3, up to 6 after BUSY (KNX 03_05_01 v01.10.01 4.5.5, p. 93)
    constexpr uint8_t NACK_REPETITIONS = 3;
    constexpr uint8_t BUSY_REPETITIONS = 6;
    constexpr uint64_t QUIET_LIMIT_US = 2000000;      //!< the line must become quiet within this time
    constexpr unsigned BITS_PER_OCTET = 8;

    /** A standard frame from @p source to @p destination, then @p rest and the checksum */
    Data frame(const uint8_t control, const uint16_t source, const uint16_t destination, const Data& rest)
    {
        Data octets = {control, static_cast<uint8_t>(source >> BITS_PER_OCTET), static_cast<uint8_t>(source),
                       static_cast<uint8_t>(destination >> BITS_PER_OCTET), static_cast<uint8_t>(destination)};
        octets.insert(octets.end(), rest.begin(), rest.end());
        return BusLineModel::withChecksum(octets);
    }

    /** The frame the application hands to the bus (without the checksum) from @p source to the group address */
    Data groupWriteWithoutChecksum(const uint16_t source)
    {
        Data octets = frame(CONTROL_LOW_PRIORITY, source, GROUP_ADDRESS,
                            {LENGTH_GROUP_1, GROUP_VALUE_WRITE_HIGH, GROUP_VALUE_WRITE_LOW});
        octets.pop_back();
        return octets;
    }

    /** The frames with data the model decoded so far (the acknowledges are one octet) */
    std::vector<Data> dataFrames(const BusLineModel& model)
    {
        std::vector<Data> result;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() > 1)
            {
                result.push_back(sent.bytes);
            }
        }
        return result;
    }

    /** Number of acknowledge octets the model decoded so far */
    size_t acknowledgeCount(const BusLineModel& model)
    {
        size_t count = 0;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() == 1)
            {
                ++count;
            }
        }
        return count;
    }

    /** The bus of the fixture with a quiet line */
    class Line
    {
    public:
        explicit Line(F& f) :
            bus(*f.bcu->bus),
            model(bus)
        {
            f.downloadTables();
            f.bcu->setOwnAddress(F::OWN_ADDRESS);
            REQUIRE(model.runUntilQuiet(QUIET_LIMIT_US));
        }

        /** Hands @p octets (without checksum) to @p send and runs the line until it is quiet */
        template<typename Send>
        void sendAndRun(const Data& octets, Send send)
        {
            uint8_t buffer[TelegramBufferSize] = {};
            std::memcpy(buffer, octets.data(), octets.size());
            send(buffer, static_cast<unsigned short>(octets.size()));
            REQUIRE(model.runUntilQuiet(QUIET_LIMIT_US));
        }

        /** The other device sends @p octets, the line runs until it is quiet again */
        void transmit(const Data& octets)
        {
            model.clearSent();
            model.transmit(octets);
            REQUIRE(model.runUntilQuiet(QUIET_LIMIT_US));
        }

        Bus& bus;
        BusLineModel model;
    };
} // namespace

#endif

#ifdef SBLIB_BUS_SEND_RESULT
TEST_CASE("Bus options: the result of a sending process is counted once", "[bus][busOptions][sendResult]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    REQUIRE(bus.sendStatus().count == 0);
    REQUIRE(bus.sendStatus().result == Bus::SendResult::None);
    CHECK(bus.idle());

    // acknowledged: one transmission
    line.model.answerWith(SB_BUS_ACK);
    line.sendAndRun(groupWriteWithoutChecksum(F::OWN_ADDRESS), [&bus](uint8_t* data, unsigned short length)
                    { bus.sendTelegram(data, length); });
    CHECK(bus.sendStatus().count == 1);
    CHECK(bus.sendStatus().result == Bus::SendResult::Acknowledged);
    CHECK(dataFrames(line.model).size() == 1);
    CHECK(bus.idle());

    // no acknowledge: the frame and its repetitions, one more count; the line stays quiet afterwards
    line.model.clearSent();
    line.model.answerWith(0);
    line.sendAndRun(groupWriteWithoutChecksum(F::OWN_ADDRESS), [&bus](uint8_t* data, unsigned short length)
                    { bus.sendTelegram(data, length); });
    CHECK(bus.sendStatus().count == 2);
    CHECK(bus.sendStatus().result == Bus::SendResult::NotAcknowledged);
    CHECK(dataFrames(line.model).size() == TRANSMISSIONS_WITHOUT_ACK);
    CHECK(bus.idle());
}

TEST_CASE("Bus options: begin() with a queued frame counts it as aborted", "[bus][busOptions][sendResult]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    uint8_t buffer[TelegramBufferSize] = {};
    const Data octets = groupWriteWithoutChecksum(F::OWN_ADDRESS);
    std::memcpy(buffer, octets.data(), octets.size());
    bus.sendTelegram(buffer, static_cast<unsigned short>(octets.size()));
    REQUIRE(bus.sendingFrame());
    CHECK(bus.sendStatus().count == 0); // counter-check: queued, not ended
    bus.begin(F::OWN_ADDRESS);
    CHECK(bus.sendStatus().count == 1);
    CHECK(bus.sendStatus().result == Bus::SendResult::Aborted);
    CHECK_FALSE(bus.sendingFrame());
}
#endif

#ifdef SBLIB_BUS_SEND_KEEP_SOURCE
TEST_CASE("Bus options: sendTelegramKeepSource() sends the sender address of the caller",
          "[bus][busOptions][keepSource]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    line.model.answerWith(SB_BUS_ACK);

    line.sendAndRun(groupWriteWithoutChecksum(FOREIGN_SOURCE), [&bus](uint8_t* data, unsigned short length)
                    { bus.sendTelegramKeepSource(data, length); });
    const std::vector<Data> kept = dataFrames(line.model);
    REQUIRE(kept.size() == 1);
    CHECK(kept.front() == frame(CONTROL_LOW_PRIORITY, FOREIGN_SOURCE, GROUP_ADDRESS,
                           {LENGTH_GROUP_1, GROUP_VALUE_WRITE_HIGH, GROUP_VALUE_WRITE_LOW}));

    // counter-check: sendTelegram() writes the own address over the same sender address
    line.model.clearSent();
    line.sendAndRun(groupWriteWithoutChecksum(FOREIGN_SOURCE), [&bus](uint8_t* data, unsigned short length)
                    { bus.sendTelegram(data, length); });
    const std::vector<Data> replaced = dataFrames(line.model);
    REQUIRE(replaced.size() == 1);
    CHECK(replaced.front() == frame(CONTROL_LOW_PRIORITY, F::OWN_ADDRESS, GROUP_ADDRESS,
                               {LENGTH_GROUP_1, GROUP_VALUE_WRITE_HIGH, GROUP_VALUE_WRITE_LOW}));
}
#endif

#if defined(SBLIB_BUS_ACK_FILTER) && defined(SBLIB_BUS_SEND_KEEP_SOURCE)
TEST_CASE("Bus options: the repetitions given with sendTelegramKeepSource() belong to that frame only",
          "[bus][busOptions][keepSource][ackFilter]")
{
    // nak_retry and busy_retry (KNX 03_02_02 v01.03.03 2.4.2, p. 40): a frame is sent once and repeated up to
    // nak_retry times without an acknowledge, busy_retry times after BUSY
    F f;
    Line line(f);
    Bus& bus = line.bus;
    const auto keepSource = [&bus](const uint8_t nackRetries, const uint8_t busyRetries)
    {
        return [&bus, nackRetries, busyRetries](uint8_t* data, unsigned short length)
        { bus.sendTelegramKeepSource(data, length, nackRetries, busyRetries); };
    };
    const auto own = [&bus](uint8_t* data, unsigned short length) { bus.sendTelegram(data, length); };
    const Data routed = groupWriteWithoutChecksum(FOREIGN_SOURCE);
    const Data ownFrame = groupWriteWithoutChecksum(F::OWN_ADDRESS);

    SECTION("no repetitions for the frame, the configured ones for the next frame at once")
    {
        line.model.answerWith(0);
        line.sendAndRun(routed, keepSource(NO_REPETITIONS, NO_REPETITIONS));
        CHECK(dataFrames(line.model).size() == ONE_TRANSMISSION);
        // the own frame right after the end of that frame, with no other call of the bus in between
        line.model.clearSent();
        line.sendAndRun(ownFrame, own);
        CHECK(dataFrames(line.model).size() == TRANSMISSIONS_WITHOUT_ACK);
    }
    SECTION("6 repetitions after BUSY for the frame, the configured 3 for the own frame")
    {
        line.model.answerWith(SB_BUS_BUSY);
        line.sendAndRun(routed, keepSource(NACK_REPETITIONS, BUSY_REPETITIONS));
        CHECK(dataFrames(line.model).size() == ONE_TRANSMISSION + BUSY_REPETITIONS);
        line.model.clearSent();
        line.sendAndRun(ownFrame, own);
        CHECK(dataFrames(line.model).size() == ONE_TRANSMISSION + BUSY_RETRY_DEFAULT);
    }
    SECTION("the numbers of maxSendRetries() stay the configured ones")
    {
        bus.maxSendRetries(ONE_REPETITION);
        line.model.answerWith(0);
        line.sendAndRun(routed, keepSource(NO_REPETITIONS, NO_REPETITIONS));
        CHECK(dataFrames(line.model).size() == ONE_TRANSMISSION);
        line.model.clearSent();
        line.sendAndRun(routed, [&bus](uint8_t* data, unsigned short length)
                        { bus.sendTelegramKeepSource(data, length); });
        CHECK(dataFrames(line.model).size() == ONE_TRANSMISSION + ONE_REPETITION);
        bus.maxSendRetries(NACK_RETRY_DEFAULT);
    }
}
#endif

#ifdef SBLIB_BUS_EXTRA_ADDRESSES
TEST_CASE("Bus options: a frame to an additional physical address is acknowledged and taken",
          "[bus][busOptions][extraAddresses]")
{
    constexpr uint16_t EXTRA_ADDRESS = 0x1234;
    constexpr uint16_t OTHER_ADDRESS = 0x1235;
    F f;
    Line line(f);
    Bus& bus = line.bus;
    const Data toExtra = frame(CONTROL_SYSTEM_PRIORITY, REMOTE_ADDRESS, EXTRA_ADDRESS, {LENGTH_PHYSICAL_0, T_CONNECT});
    const Data toOther = frame(CONTROL_SYSTEM_PRIORITY, REMOTE_ADDRESS, OTHER_ADDRESS, {LENGTH_PHYSICAL_0, T_CONNECT});

    // before the address is set: not for us
    line.transmit(toExtra);
    CHECK(acknowledgeCount(line.model) == 0);
    CHECK_FALSE(bus.telegramReceived());

    REQUIRE(bus.setExtraAddress(0, EXTRA_ADDRESS));
    line.transmit(toExtra);
    CHECK(acknowledgeCount(line.model) == 1);
    REQUIRE(bus.telegramReceived());
    CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == toExtra);
    bus.discardReceivedTelegram();

    // counter-check: another address is still not ours
    line.transmit(toOther);
    CHECK(acknowledgeCount(line.model) == 0);
    CHECK_FALSE(bus.telegramReceived());

    // a free place matches nothing again
    REQUIRE(bus.setExtraAddress(0, 0));
    line.transmit(toExtra);
    CHECK(acknowledgeCount(line.model) == 0);

    // the place after the last one does not exist
    CHECK_FALSE(bus.setExtraAddress(SBLIB_BUS_EXTRA_ADDRESSES, EXTRA_ADDRESS));
}
#endif

#ifdef SBLIB_BUS_ACK_FILTER
namespace
{
    // The acknowledge characters of TP1 (KNX 03_02_02 v01.03.03 2.2.7 Figure 37, p. 32)
    constexpr uint8_t TP1_ACK = 0xCC;
    constexpr uint8_t TP1_NAK = 0x0C;
    constexpr uint8_t TP1_BUSY = 0xC0;
    constexpr uint16_t BROADCAST_ADDRESS = 0x0000;  //!< broadcast frame (KNX 03_03_03 v02.01.01 2.2.3, p. 8)
    constexpr uint8_t CHECKSUM_BIT_Msk = 0x01;      //!< a bit of the check octet, inverted for a faulty frame
    //! repeat flag of the control field, 0 in a repeated frame (KNX 03_02_02 v01.03.03 2.2.2 Figure 28, p. 26)
    constexpr uint8_t CONTROL_NOT_REPEATED_Msk = 0x20;

    /** The answer the filter gives and what it was asked */
    struct FilterProbe
    {
        LinkAcknowledge answer = LinkAcknowledge::None; //!< returned on every call
        unsigned calls = 0;                             //!< number of calls
        Data lastFrame;                                 //!< the frame of the last call
    };

    /** The filter of the tests: counts the calls, keeps the frame and gives the answer of the probe */
    LinkAcknowledge probeFilter(void* context, const uint8_t* frame, const uint16_t length)
    {
        auto* probe = static_cast<FilterProbe*>(context);
        ++probe->calls;
        probe->lastFrame.assign(frame, frame + length);
        return probe->answer;
    }

    /** The acknowledge characters the model decoded so far, in their order */
    Data acknowledges(const BusLineModel& model)
    {
        Data result;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() == 1)
            {
                result.push_back(sent.bytes.front());
            }
        }
        return result;
    }

    /** A group value write from the other device to @p destination, with its checksum */
    Data groupWrite(const uint16_t destination)
    {
        return frame(CONTROL_LOW_PRIORITY, REMOTE_ADDRESS, destination,
                     {LENGTH_GROUP_1, GROUP_VALUE_WRITE_HIGH, GROUP_VALUE_WRITE_LOW});
    }
} // namespace

TEST_CASE("Bus options: the acknowledge filter tells the acknowledge of a foreign frame",
          "[bus][busOptions][ackFilter]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    const Data foreign = groupWrite(GROUP_ADDRESS);

    // counter-check: without a filter a group address outside the address table is not ours
    line.transmit(foreign);
    CHECK(acknowledges(line.model).empty());
    CHECK_FALSE(bus.telegramReceived());

    bus.setAckFilter(probeFilter, &probe);
    // no acknowledge: the frame is not taken
    line.transmit(foreign);
    CHECK(probe.calls == 1);
    CHECK(probe.lastFrame == foreign);
    CHECK(acknowledges(line.model).empty());
    CHECK_FALSE(bus.telegramReceived());

    // ACK: acknowledged and taken as a frame to the own address
    probe.answer = LinkAcknowledge::Ack;
    line.transmit(foreign);
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    REQUIRE(bus.telegramReceived());
    CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == foreign);
    bus.discardReceivedTelegram();

    // NACK and BUSY are sent, the frame is not taken
    probe.answer = LinkAcknowledge::Nack;
    line.transmit(foreign);
    CHECK(acknowledges(line.model) == Data{TP1_NAK});
    CHECK_FALSE(bus.telegramReceived());

    probe.answer = LinkAcknowledge::Busy;
    line.transmit(foreign);
    CHECK(acknowledges(line.model) == Data{TP1_BUSY});
    CHECK_FALSE(bus.telegramReceived());

    // without the filter again: not ours
    bus.setAckFilter(nullptr, nullptr);
    line.transmit(foreign);
    CHECK(acknowledges(line.model).empty());
    CHECK(probe.calls == 4);
}

TEST_CASE("Bus options: the acknowledge filter is not asked for a group frame that the bus takes itself",
          "[bus][busOptions][ackFilter]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    probe.answer = LinkAcknowledge::Nack;
    bus.setAckFilter(probeFilter, &probe);

    for (const Data& taken: {groupWrite(F::GROUP_ADDRESS_1), groupWrite(BROADCAST_ADDRESS)})
    {
        line.transmit(taken);
        CHECK(acknowledges(line.model) == Data{TP1_ACK});
        REQUIRE(bus.telegramReceived());
        CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == taken);
        bus.discardReceivedTelegram();
    }
    CHECK(probe.calls == 0);
}

TEST_CASE("Bus options: the acknowledge filter may refuse a frame to the own address",
          "[bus][busOptions][ackFilter]")
{
    // PHYS_IACK 3: all frames in point-to-point communication mode are negatively acknowledged, "the Coupler shall
    // be protected too" (KNX 03_05_01 v01.10.01 4.5.5, p. 93)
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    bus.setAckFilter(probeFilter, &probe);
    const Data toOwn = frame(CONTROL_SYSTEM_PRIORITY, REMOTE_ADDRESS, F::OWN_ADDRESS, {LENGTH_PHYSICAL_0, T_CONNECT});

    // NACK and BUSY of the filter are sent, the frame is not taken
    probe.answer = LinkAcknowledge::Nack;
    line.transmit(toOwn);
    CHECK(probe.calls == 1);
    CHECK(probe.lastFrame == toOwn);
    CHECK(acknowledges(line.model) == Data{TP1_NAK});
    CHECK_FALSE(bus.telegramReceived());
    probe.answer = LinkAcknowledge::Busy;
    line.transmit(toOwn);
    CHECK(acknowledges(line.model) == Data{TP1_BUSY});
    CHECK_FALSE(bus.telegramReceived());

    // no acknowledge and ACK of the filter: taken and acknowledged as without the filter
    for (const LinkAcknowledge answer: {LinkAcknowledge::None, LinkAcknowledge::Ack})
    {
        probe.answer = answer;
        line.transmit(toOwn);
        CHECK(acknowledges(line.model) == Data{TP1_ACK});
        REQUIRE(bus.telegramReceived());
        CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == toOwn);
        bus.discardReceivedTelegram();
    }
    CHECK(probe.calls == 4);
}

TEST_CASE("Bus options: a faulty frame that the acknowledge filter acknowledges gets a NAK",
          "[bus][busOptions][ackFilter]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    probe.answer = LinkAcknowledge::Ack;
    bus.setAckFilter(probeFilter, &probe);
    Data faulty = groupWrite(GROUP_ADDRESS);
    faulty.back() ^= CHECKSUM_BIT_Msk;

    // KNX 03_02_02 v01.03.03 2.4.2, p. 39: an addressed frame that is not correct gets a NAK and is not passed on
    line.transmit(faulty);
    CHECK(acknowledges(line.model) == Data{TP1_NAK});
    CHECK_FALSE(bus.telegramReceived());

    // counter-check: not addressed, no acknowledge at all (same page)
    probe.answer = LinkAcknowledge::None;
    line.transmit(faulty);
    CHECK(acknowledges(line.model).empty());
    CHECK_FALSE(bus.telegramReceived());
}

TEST_CASE("Bus options: the receive queue takes SBLIB_BUS_RX_QUEUE_SIZE frames in their order",
          "[bus][busOptions][ackFilter][rxQueue]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    probe.answer = LinkAcknowledge::Ack;
    bus.setAckFilter(probeFilter, &probe);

    // frames to different group addresses outside the address table, none is handled meanwhile
    std::vector<Data> frames;
    for (uint16_t place = 0; place <= SBLIB_BUS_RX_QUEUE_SIZE; ++place)
    {
        frames.push_back(groupWrite(static_cast<uint16_t>(GROUP_ADDRESS + place)));
    }
    for (uint16_t place = 0; place < SBLIB_BUS_RX_QUEUE_SIZE; ++place)
    {
        line.transmit(frames[place]);
        CHECK(acknowledges(line.model) == Data{TP1_ACK});
    }
    // the queue is full: no acknowledge (KNX 03_02_02 v01.03.03 2.4.2, p. 39), the frame is not taken
    line.transmit(frames.back());
    CHECK(acknowledges(line.model).empty());

    // the oldest frame comes first, the one without acknowledge is not in the queue
    for (uint16_t place = 0; place < SBLIB_BUS_RX_QUEUE_SIZE; ++place)
    {
        REQUIRE(bus.telegramReceived());
        CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == frames[place]);
        bus.discardReceivedTelegram();
    }
    CHECK_FALSE(bus.telegramReceived());

    // counter-check: with a free place the same frame is acknowledged and taken
    line.transmit(frames.back());
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    REQUIRE(bus.telegramReceived());
    CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == frames.back());
}

TEST_CASE("Bus options: the receive queue keeps the order when its places wrap around",
          "[bus][busOptions][ackFilter][rxQueue]")
{
    constexpr uint16_t TAKEN_FIRST = 2; //!< frames handled before the next ones come, so the oldest is not in place 0
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    probe.answer = LinkAcknowledge::Ack;
    bus.setAckFilter(probeFilter, &probe);

    std::vector<Data> frames;
    for (uint16_t place = 0; place < SBLIB_BUS_RX_QUEUE_SIZE + TAKEN_FIRST; ++place)
    {
        frames.push_back(groupWrite(static_cast<uint16_t>(GROUP_ADDRESS + place)));
    }
    // fill the queue, take two out, then two more: they go to the places behind the end of the ring
    for (uint16_t place = 0; place < SBLIB_BUS_RX_QUEUE_SIZE; ++place)
    {
        line.transmit(frames[place]);
        CHECK(acknowledges(line.model) == Data{TP1_ACK});
    }
    for (uint16_t place = 0; place < TAKEN_FIRST; ++place)
    {
        REQUIRE(bus.telegramReceived());
        CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == frames[place]);
        bus.discardReceivedTelegram();
    }
    for (uint16_t place = SBLIB_BUS_RX_QUEUE_SIZE; place < frames.size(); ++place)
    {
        line.transmit(frames[place]);
        CHECK(acknowledges(line.model) == Data{TP1_ACK});
    }

    // all of them in the order they came
    for (uint16_t place = TAKEN_FIRST; place < frames.size(); ++place)
    {
        REQUIRE(bus.telegramReceived());
        CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == frames[place]);
        bus.discardReceivedTelegram();
    }
    CHECK_FALSE(bus.telegramReceived());
}

TEST_CASE("Bus options: the receive queue does not take the repetition of the frame taken last",
          "[bus][busOptions][ackFilter][rxQueue]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    FilterProbe probe;
    probe.answer = LinkAcknowledge::Ack;
    bus.setAckFilter(probeFilter, &probe);
    const Data first = groupWrite(GROUP_ADDRESS);
    Data repetition = first;
    repetition.front() &= static_cast<uint8_t>(~CONTROL_NOT_REPEATED_Msk);
    repetition = BusLineModel::withChecksum(Data(repetition.begin(), repetition.end() - 1));

    line.transmit(first);
    line.transmit(repetition);
    // the repetition is acknowledged (the sender would repeat it again) but is not a frame of its own
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    REQUIRE(bus.telegramReceived());
    CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == first);
    bus.discardReceivedTelegram();
    CHECK_FALSE(bus.telegramReceived());

    // also when the frame was handled meanwhile
    line.transmit(repetition);
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    CHECK_FALSE(bus.telegramReceived());

    // counter-check: a repeated frame with other octets is a new one
    Data other = groupWrite(static_cast<uint16_t>(GROUP_ADDRESS + 1));
    other.front() &= static_cast<uint8_t>(~CONTROL_NOT_REPEATED_Msk);
    other = BusLineModel::withChecksum(Data(other.begin(), other.end() - 1));
    line.transmit(other);
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    REQUIRE(bus.telegramReceived());
    CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == other);
}
#endif

#ifdef SBLIB_BUS_ACK_FILTER
TEST_CASE("Bus options: a held frame waits for its release before the upper layers see it",
          "[bus][busOptions][ackFilter][rxHold]")
{
    F f;
    Line line(f);
    Bus& bus = line.bus;
    f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    FilterProbe probe;
    probe.answer = LinkAcknowledge::Ack;
    bus.setAckFilter(probeFilter, &probe);
    const Data foreign = groupWrite(GROUP_ADDRESS);
    const Data toOwn = frame(CONTROL_SYSTEM_PRIORITY, REMOTE_ADDRESS, F::OWN_ADDRESS, {LENGTH_PHYSICAL_0, T_CONNECT});

    // counter-check: without the hold a frame is passed at once
    line.transmit(foreign);
    CHECK(bus.telegramReceived());
    CHECK_FALSE(bus.telegramHeld());
    bus.discardReceivedTelegram();

    bus.holdReceivedTelegrams(true);
    // a frame taken only on the ACK of the filter: held, not one for the own device, the BCU does not take it
    line.transmit(foreign);
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    REQUIRE(bus.telegramHeld());
    CHECK_FALSE(bus.telegramReceived());
    CHECK_FALSE(bus.telegramForOwnDevice());
    CHECK(Data(bus.telegram, bus.telegram + bus.telegramLen) == foreign);
    f.bcu->loop();
    CHECK(bus.telegramHeld());
    bus.discardReceivedTelegram();
    CHECK_FALSE(bus.telegramHeld());

    // a frame to the own address (KNX 03_02_02 v01.03.03 2.4.2, p. 39): held as well, for the own device
    line.transmit(toOwn);
    REQUIRE(bus.telegramHeld());
    CHECK(bus.telegramForOwnDevice());
    f.bcu->loop();
    CHECK(bus.telegramHeld());
    // released, the BCU takes it and discards it
    bus.releaseReceivedTelegram();
    CHECK_FALSE(bus.telegramHeld());
    REQUIRE(bus.telegramReceived());
    f.bcu->loop();
    CHECK_FALSE(bus.telegramReceived());

    // hold off again: the next frame is passed at once. The loop of the BCU may have paused the bus (memory write),
    // it waits for 50 quiet bit times before it receives again (state INIT of Bus)
    REQUIRE(line.model.runUntilQuiet(QUIET_LIMIT_US));
    bus.holdReceivedTelegrams(false);
    line.transmit(foreign);
    CHECK(acknowledges(line.model) == Data{TP1_ACK});
    CHECK(bus.telegramReceived());
    CHECK_FALSE(bus.telegramHeld());
}
#endif
