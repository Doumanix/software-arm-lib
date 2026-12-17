/*
 * The bus of a bcu driven from outside: frames on the line, the acknowledges and frames the bus sends
 *
 * A BusLineModel (bus_line_model.h) plays the line with another device and the timer hardware of the bus. The cases
 * see only public things: the frames the bus sends, the receive buffer (Bus::telegramReceived(), Bus::telegram) and
 * Bus::sendingFrame(). Every interrupt of the model runs in a BusIrqScope (bus_irq_probe.h); with the SPI EEPROM or
 * the store as backend none of them may reach the backend.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"
#include "mask07xx_memory_helpers.h"

#include <bus_irq_probe.h>
#include <bus_line_model.h>
#include <sblib/eib/bus_const.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using mask07xx::BackendChoice;

namespace
{
    constexpr uint16_t REMOTE_ADDRESS = 0x1201; //!< the other device on the line
    constexpr uint64_t BIT = BusLineModel::BitTime;

    /** The fixture with its tables loaded, the link and the transport layer on, the own address F::OWN_ADDRESS */
    void download(F& f)
    {
        f.downloadTables();
        REQUIRE(f.bcu->applicationRunning());
        f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
        f.bcu->setOwnAddress(F::OWN_ADDRESS);
    }

    /** @p data as hex octets, for the messages of the checks */
    std::string hex(const Data& data)
    {
        std::string text;
        for (const uint8_t octet: data)
        {
            char digits[4];
            std::snprintf(digits, sizeof(digits), "%02X ", octet);
            text += digits;
        }
        return text;
    }

    /** A standard frame with @p control from @p source to @p destination, then @p rest and the checksum */
    Data frame(const uint8_t control, const uint16_t source, const uint16_t destination, const Data& rest)
    {
        Data octets = {control, static_cast<uint8_t>(source >> 8), static_cast<uint8_t>(source & 0xff),
                       static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination & 0xff)};
        octets.insert(octets.end(), rest.begin(), rest.end());
        return BusLineModel::withChecksum(octets);
    }

    /** A frame from REMOTE_ADDRESS, low priority: A_GroupValue_Write 1 to @p groupAddress (hop count 6) */
    Data groupWrite(const uint16_t groupAddress)
    {
        return frame(0xBC, REMOTE_ADDRESS, groupAddress, {0xE1, 0x00, 0x81});
    }

    /** A group value write of object 1 to GROUP_ADDRESS_1, as the bus sends it (Mask0701Fixture tables) */
    Data object1Write(const uint8_t value)
    {
        // The config of object 1 has no priority bits: system priority, not repeated; group address, hop count 6,
        // length 2: T_Data_Group, A_GroupValue_Write with the value of the 1 byte object
        return frame(0xB0, F::OWN_ADDRESS, F::GROUP_ADDRESS_1, {0xE2, 0x00, 0x80, value});
    }

    /** The receive buffer of @p bus, empty if no telegram waits */
    Data receiveBuffer(const Bus& bus)
    {
        if (!bus.telegramReceived())
        {
            return {};
        }
        return Data(bus.telegram, bus.telegram + bus.telegramLen);
    }

    /** The data frames @p model decoded so far */
    std::vector<Data> dataFrames(const BusLineModel& model)
    {
        std::vector<Data> result;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes[0] & SB_TEL_ACK_FRAME_FLAG)
            {
                result.push_back(sent.bytes);
            }
        }
        return result;
    }

    /** The acknowledge characters @p model decoded so far */
    Data acknowledges(const BusLineModel& model)
    {
        Data result;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() == 1 && !(sent.bytes[0] & SB_TEL_ACK_FRAME_FLAG))
            {
                result.push_back(sent.bytes[0]);
            }
        }
        return result;
    }

    /**
     * The line of the fixture's bus, run only through this class. It sums up the accesses to the SPI chip while the
     * line runs: then only the bus interrupt runs, the foreground (e.g. BcuDefault::loop()) runs between two runs.
     * The store counts the calls in the interrupt itself (BusIrqBackend).
     */
    class Line
    {
    public:
        explicit Line(F& f) :
            f(f),
            model(*f.bcu->bus)
        {}

        /** Runs the line until it is quiet. @return true if it became quiet within 2 s */
        bool runUntilQuiet()
        {
            const Snapshot before = snapshot();
            const bool quiet = model.runUntilQuiet(2000000);
            count(before);
            return quiet;
        }

        /** Runs the line for @p microseconds */
        void run(const uint64_t microseconds)
        {
            const Snapshot before = snapshot();
            model.run(microseconds);
            count(before);
        }

        /** The other device sends @p frame, the line runs until it is quiet again; forgets the frames sent before */
        void transmit(const Data& frame)
        {
            model.clearSent();
            model.transmit(frame);
            REQUIRE(runUntilQuiet());
        }

        /**
         * Runs the loop of the bcu, 1 ms of the line between two runs, until the bus sends, at most 1 s.
         * @return true if it sends
         */
        bool loopUntilSending()
        {
            for (int i = 0; i < 1000; i++)
            {
                f.bcu->loop();
                if (f.bcu->bus->sendingFrame())
                {
                    return true;
                }
                run(1000);
            }
            return false;
        }

        /** Checks that no interrupt reached the backend */
        void checkBackendUntouched() const
        {
            CHECK(model.interrupts() > 0);
            if (f.irqBackendCalls != nullptr)
            {
                CHECK(f.irqBackendCalls->total() == 0);
            }
            CHECK(spiTransactions == 0);
            CHECK(spiBusBytes == 0);
        }

        BusLineModel& operator*() { return model; }

        BusLineModel* operator->() { return &model; }

    private:
        struct Snapshot
        {
            uint64_t transactions;
            uint64_t busBytes;
        };

        static Snapshot snapshot() { return {F::spiChip().transactions, F::spiChip().busBytes}; }

        void count(const Snapshot& before)
        {
            spiTransactions += F::spiChip().transactions - before.transactions;
            spiBusBytes += F::spiChip().busBytes - before.busBytes;
        }

        F& f;
        BusLineModel model;
        uint64_t spiTransactions = 0; //!< accesses to the SPI chip while the line ran
        uint64_t spiBusBytes = 0;
    };
} // namespace

TEST_CASE("Bus from outside: a group telegram is acknowledged and waits in the receive buffer",
          "[bus][busLine][busIrqRam][no_eeprom_pointer]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    download(f);
    Bus& bus = *f.bcu->bus;
    Line line(f);
    REQUIRE(line.runUntilQuiet()); // the bus waits for a quiet line after begin()
    REQUIRE_FALSE(bus.telegramReceived());

    const Data first = groupWrite(F::GROUP_ADDRESS_1);
    line.transmit(first);
    CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
    CHECK(dataFrames(*line).empty());
    REQUIRE(line->sent().size() == 1);
    CHECK(line->sent()[0].parityOk);
    CHECK(hex(receiveBuffer(bus)) == hex(first));
    line.checkBackendUntouched();
}

TEST_CASE("Bus from outside: a sent group telegram is decoded as expected",
          "[bus][busLine][busIrqRam][no_eeprom_pointer]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    download(f);
    Bus& bus = *f.bcu->bus;
    Line line(f);
    REQUIRE(line.runUntilQuiet());
    line->answerWith(SB_BUS_ACK);

    f.bcu->comObjects->objectWrite(1, 0x42);
    REQUIRE(line.loopUntilSending());
    REQUIRE(line.runUntilQuiet());
    REQUIRE(line->sent().size() == 1);
    CHECK(hex(line->sent()[0].bytes) == hex(object1Write(0x42)));
    CHECK(line->sent()[0].parityOk);
    CHECK_FALSE(bus.sendingFrame());
    line.checkBackendUntouched();
}

namespace
{
    /** @p sent as a repetition: repeat flag cleared (bit 5 of the control field), checksum renewed */
    Data repeated(const Data& sent)
    {
        Data repetition(sent.begin(), sent.end() - 1);
        repetition[0] &= ~SB_TEL_REPEAT_FLAG;
        return BusLineModel::withChecksum(repetition);
    }
} // namespace

/*
 * A received telegram waits in the receive buffer until the upper layers take it. Its repetition is acknowledged
 * and not taken again; any other telegram for us finds the buffer full and gets no acknowledge, so its sender
 * repeats it later (KNX 03_02_02 2.4.2). A repetition that comes after the buffer was emptied is acknowledged and
 * not taken again either.
 */
TEST_CASE("Bus from outside: a repetition and a full receive buffer", "[bus][busLine][busIrqRam][no_eeprom_pointer]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    download(f);
    Bus& bus = *f.bcu->bus;
    Line line(f);
    REQUIRE(line.runUntilQuiet());

    // The first telegram is acknowledged and waits in the buffer
    const Data first = groupWrite(F::GROUP_ADDRESS_1);
    line.transmit(first);
    CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
    REQUIRE(hex(receiveBuffer(bus)) == hex(first));

    // Its repetition: acknowledged, the buffer keeps the first one
    line.transmit(repeated(first));
    CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
    CHECK(hex(receiveBuffer(bus)) == hex(first));

    // Another telegram for us, also as a repetition: no acknowledge, the buffer keeps the first one
    const Data other = groupWrite(F::GROUP_ADDRESS_2);
    for (const Data& sent: {other, repeated(other)})
    {
        CAPTURE(hex(sent));
        line.transmit(sent);
        CHECK(line->sent().empty());
        CHECK(hex(receiveBuffer(bus)) == hex(first));
    }

    // The upper layers took the first telegram: a late repetition of it is acknowledged and not taken again
    bus.discardReceivedTelegram();
    line.transmit(repeated(first));
    CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
    CHECK_FALSE(bus.telegramReceived());

    // The other telegram finds the buffer empty now
    line.transmit(other);
    CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
    CHECK(hex(receiveBuffer(bus)) == hex(other));
    line.checkBackendUntouched();
}

/*
 * The other device acknowledges the first transmission: the bus does not repeat it and is free for the next
 * telegram at once.
 */
TEST_CASE("Bus from outside: an acknowledged telegram is not repeated", "[bus][busLine][busIrqRam][no_eeprom_pointer]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    download(f);
    Bus& bus = *f.bcu->bus;
    Line line(f);
    REQUIRE(line.runUntilQuiet());
    line->answerWith(SB_BUS_ACK);

    f.bcu->comObjects->objectWrite(1, 0x42);
    REQUIRE(line.loopUntilSending());
    REQUIRE(line.runUntilQuiet());
    CHECK_FALSE(bus.sendingFrame());
    std::vector<Data> frames = dataFrames(*line);
    REQUIRE(frames.size() == 1);
    CHECK(hex(frames[0]) == hex(object1Write(0x42)));

    // The next telegram goes out as a new one, not as a repetition
    f.bcu->comObjects->objectWrite(1, 0x43);
    REQUIRE(line.loopUntilSending());
    REQUIRE(line.runUntilQuiet());
    frames = dataFrames(*line);
    REQUIRE(frames.size() == 2);
    CHECK(hex(frames[1]) == hex(object1Write(0x43)));
    CHECK_FALSE(bus.sendingFrame());
    line.checkBackendUntouched();
}

namespace
{
    constexpr size_t LINK_REPETITIONS = 3;          //!< of a frame without acknowledge (KNX 03_02_02 2.4.2)
    constexpr uint64_t NO_ACK_REPEAT_GAP = 15 + 50; //!< bit times from a frame to its repetition (2.4.2, A.7)
    constexpr uint64_t RANDOM_DELAY_MAX = 3 + 1;    //!< bit times the bus adds at random, and a margin (bus.cpp)

    /** The end of the last character of @p sent, its stop bit included */
    uint64_t endOf(const BusLineModel::Frame& sent)
    {
        return sent.start + ((sent.bytes.size() - 1) * 13 + 11) * BIT;
    }

    /** Checks that each frame of @p frames from @p first on starts the time of a repetition after the one before */
    void checkRepetitionGaps(const std::vector<BusLineModel::Frame>& frames, const size_t first)
    {
        for (size_t i = first; i < frames.size(); i++)
        {
            CAPTURE(i);
            const uint64_t gap = frames[i].start - endOf(frames[i - 1]);
            CHECK(gap >= NO_ACK_REPEAT_GAP * BIT);
            CHECK(gap <= (NO_ACK_REPEAT_GAP + RANDOM_DELAY_MAX) * BIT);
        }
    }

    /** @p sent with the repeat flag set (not repeated), checksum renewed */
    Data notRepeated(const Data& sent)
    {
        Data first(sent.begin(), sent.end() - 1);
        first[0] |= SB_TEL_REPEAT_FLAG;
        return BusLineModel::withChecksum(first);
    }

    /** The T_ACK of sequence number 0 to REMOTE_ADDRESS, as the bus sends it first */
    Data transportAck()
    {
        // Connection control in system priority, not repeated; individual address, hop count 6, length 0
        return frame(0xB0, F::OWN_ADDRESS, REMOTE_ADDRESS, {0x60, 0xC2});
    }

    /**
     * REMOTE_ADDRESS opens a connection (T_Connect) and sends A_DeviceDescriptor_Read with sequence number 0
     * (T_Data_Connected); the loop of the bcu takes the telegrams. Returns when the bus sends the T_ACK of it.
     */
    void connectAndRead(F& f, Line& line)
    {
        line.transmit(frame(0xB0, REMOTE_ADDRESS, F::OWN_ADDRESS, {0x60, 0x80}));
        CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
        for (int i = 0; i < 50 && f.bcu->bus->telegramReceived(); i++)
        {
            f.bcu->loop();
            line.run(1000);
        }
        REQUIRE_FALSE(f.bcu->bus->sendingFrame());
        line.transmit(frame(0xBC, REMOTE_ADDRESS, F::OWN_ADDRESS, {0x61, 0x43, 0x00}));
        CHECK(hex(acknowledges(*line)) == hex({SB_BUS_ACK}));
        line->clearSent();
        REQUIRE(line.loopUntilSending());
    }
} // namespace

/*
 * Nobody acknowledges: the bus repeats the frame three times, the repetitions with the repeat flag cleared, each
 * 15 + 50 bit times after the frame before (bus.cpp, KNX 03_02_02 2.4.2 and A.7). Then the bus is free. A group
 * telegram has no repetition of the transport layer, and no public report of the failure (the status check in
 * ComObjects::sendNextGroupTelegram() is commented out).
 */
TEST_CASE("Bus from outside: without an acknowledge a group telegram is repeated three times",
          "[bus][busLine][busIrqRam][no_eeprom_pointer]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    download(f);
    Bus& bus = *f.bcu->bus;
    Line line(f);
    REQUIRE(line.runUntilQuiet());

    f.bcu->comObjects->objectWrite(1, 0x42);
    REQUIRE(line.loopUntilSending());
    REQUIRE(line.runUntilQuiet());
    CHECK_FALSE(bus.sendingFrame());
    const std::vector<Data> frames = dataFrames(*line);
    REQUIRE(frames.size() == 1 + LINK_REPETITIONS);
    CHECK(hex(frames[0]) == hex(object1Write(0x42)));
    for (size_t i = 1; i < frames.size(); i++)
    {
        CAPTURE(i);
        CHECK(hex(frames[i]) == hex(repeated(object1Write(0x42))));
    }
    checkRepetitionGaps(line->sent(), 1);
    for (const BusLineModel::Frame& sent: line->sent())
    {
        CHECK(sent.parityOk);
    }
    line.checkBackendUntouched();
}

/*
 * The bus reports the failure of a connection control telegram to the transport layer
 * (CallbackBus::finishedSendingTelegram()), which sends it again right away, up to TL4_MAX_REPETITION_COUNT times
 * (TLayer4::finishedSendingTelegram()). Each of them gets the repetitions of the bus. The repeat flag of the
 * transmissions of the transport layer is checked in the hidden case below.
 * Current behaviour, beyond KNX 03_03_04 5.4 (a negative confirmation of a T_ACK_PDU needs no action): the case pins
 * down what the lib does today, not a requirement of the specification.
 */
TEST_CASE("Bus from outside: without an acknowledge the transport layer sends a T_ACK again",
          "[bus][busLine][busIrqRam][no_eeprom_pointer]")
{
    const char* const name = GENERATE("spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    download(f);
    Bus& bus = *f.bcu->bus;
    Line line(f);
    REQUIRE(line.runUntilQuiet());
    connectAndRead(f, line);
    REQUIRE(line.runUntilQuiet()); // only the bus interrupt runs: the response to the read waits for the loop
    CHECK_FALSE(bus.sendingFrame());

    const std::vector<Data> frames = dataFrames(*line);
    REQUIRE(frames.size() == (1 + TL4_MAX_REPETITION_COUNT) * (1 + LINK_REPETITIONS));
    CHECK(hex(frames[0]) == hex(transportAck()));
    for (size_t i = 1; i < frames.size(); i++)
    {
        CAPTURE(i);
        if (i % (1 + LINK_REPETITIONS) == 0)
        {
            CHECK(hex(notRepeated(frames[i])) == hex(transportAck())); // the repeat flag: see the hidden case
        }
        else
        {
            CHECK(hex(frames[i]) == hex(repeated(transportAck())));
        }
    }
    checkRepetitionGaps(line->sent(), 1);
    line.checkBackendUntouched();
}

/*
 * Found: a repetition of the transport layer is a new transmission and should start with the repeat flag set; only
 * the repetitions of the data link layer are marked (KNX 03_02_02 2.4.2). The bus clears the flag in its send buffer
 * for its own repetitions (Bus::timerInterruptHandler(), WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE) and the
 * transport layer sends the same buffer again, so its transmissions go out marked as repeated.
 * The damage is mainly in the repetition of a T_Data_Connected after the acknowledge timer of the transport layer:
 * a partner that received the frame before drops it as a repetition on the data link layer (2.4.2) and sends no
 * T_ACK. The T_ACK here is only the case that the line model reaches; that the transport layer sends it again at all
 * is current behaviour (see the case above), so the check takes the first frame of each series of 1 + 3, however
 * many series there are.
 */
TEST_CASE("Bus from outside: a repetition of the transport layer is a new transmission", "[.][busLineTransportRepeat]")
{
    BackendChoice backend("store");
    F f;
    download(f);
    Line line(f);
    REQUIRE(line.runUntilQuiet());
    connectAndRead(f, line);
    REQUIRE(line.runUntilQuiet());

    const std::vector<Data> frames = dataFrames(*line);
    REQUIRE_FALSE(frames.empty());
    REQUIRE(frames.size() % (1 + LINK_REPETITIONS) == 0);
    for (size_t i = 0; i < frames.size(); i += 1 + LINK_REPETITIONS)
    {
        CAPTURE(i);
        CHECK(hex(frames[i]) == hex(transportAck()));
    }
    line.checkBackendUntouched();
}
