/*
 * The optional hooks of the bus on the line model: result of the sending processes (SBLIB_BUS_SEND_RESULT), the sender
 * address that stays (SBLIB_BUS_SEND_KEEP_SOURCE) and additional physical addresses (SBLIB_BUS_EXTRA_ADDRESSES)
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

#if defined(SBLIB_BUS_SEND_RESULT) || defined(SBLIB_BUS_SEND_KEEP_SOURCE) || defined(SBLIB_BUS_EXTRA_ADDRESSES)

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
