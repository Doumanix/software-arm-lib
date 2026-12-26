/*
 * Tests for PID_MAX_RETRY_COUNT of SYSTEMB on the line: busy_retry and nak_retry of the stored value limit the
 * repetitions of a frame that is not acknowledged (KNX 03_05_01 4.3.3, 03_02_02 2.4.2), from the start and after a
 * write of the property on, never for the frame that is being sent. The other device on the line (BusLineModel)
 * answers with BUSY or not at all, the frames of the bus are counted.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <bus_irq_probe.h>
#include <bus_line_model.h>
#include <iap_emu.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <algorithm>
#include <cstdint>
#include <vector>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int MANUFACTURER = 0x0004;
    constexpr int DEVICE_TYPE = 0x0001;
    constexpr int VERSION = 0x01;
    constexpr uint16_t OWN_ADDRESS = 0x1105;    // 1.1.5
    constexpr uint16_t SOURCE_ADDRESS = 0x1201; // 1.2.1, the other device
    constexpr uint16_t GROUP_ADDRESS = 0x0801;  // 1/0/1
    constexpr uint64_t LINE_LIMIT = 2000000;    // the longest time the line runs until it is quiet, in microseconds
    constexpr int LOOP_LIMIT = 100;             // runs of the loop until the response is sent
    constexpr uint64_t LOOP_STEP = 1000;        // microseconds the line runs after a run of the loop
    constexpr unsigned int CONNECT_FRAME_LENGTH = 7; // T_Connect: standard frame without data, without the checksum

    constexpr uint8_t DEVICE_OBJECT = 0;               // interface object 0 (KNX 03_05_01 4.3)
    constexpr uint8_t MAX_RETRY_COUNT_PID = 52;        // PID_MAX_RETRY_COUNT (KNX 03_05_01 4.3.3)
    constexpr uint8_t BUSY_RETRY_Pos = 4;              // busy_retry in bit 6..4 (4.3.3)
    constexpr uint8_t NO_ANSWER = 0;                   // the other device doesn't acknowledge
    constexpr size_t LINK_REPETITIONS_MAX = 3;         // the bus repeats a frame at most 3 times
    constexpr uint8_t GROUP_VALUE_APDU_LENGTH = 1;     // the octet with the APCI and the 1 bit value
    constexpr uint8_t GROUP_VALUE = 1;                 // the value in the lower bits of the APCI octet
    constexpr unsigned int GROUP_FRAME_LENGTH = 8;     // control, addresses, length, TPCI, APCI, without checksum
    constexpr uint8_t PROPERTY_WRITE_APDU_LENGTH = 6;  // A_PropertyValue_Write of 1 octet (KNX 03_03_07 3.4.4.2)
    constexpr unsigned int PROPERTY_FRAME_LENGTH = 13; // standard frame of that APDU, without the checksum
    constexpr uint8_t ELEMENTS_1_START_1 = 0x10;       // nr_of_elem 1, start index 1 (upper bits)
    constexpr uint8_t START_1_LOW = 0x01;              // start index 1 (lower octet)

    /// PID_MAX_RETRY_COUNT with @p busy and @p nak (KNX 03_05_01 4.3.3)
    constexpr uint8_t maxRetryCount(const uint8_t busy, const uint8_t nak)
    {
        return static_cast<uint8_t>((busy << BUSY_RETRY_Pos) | nak);
    }

    /** Stores @p value as PID_MAX_RETRY_COUNT of @p bcu, without a service (the stored value of a former run) */
    void storeMaxRetryCount(SYSTEMB& bcu, const uint8_t value)
    {
        uint8_t readBack = 0;
        PropertyResponse response{&readBack, 1, 0, 1};
        REQUIRE(bcu.propertyObjects().valueWrite(DEVICE_OBJECT, PID_MAX_RETRY_COUNT, 1, 1, &value, 1, response));
        REQUIRE(readBack == value);
    }

    /** Starts @p bcu with the own address and the link and transport layer */
    void start(SYSTEMB& bcu)
    {
        bcu.begin(MANUFACTURER, DEVICE_TYPE, VERSION);
        bcu.setOwnAddress(OWN_ADDRESS);
        bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    }

    /** The line of the bus of a SYSTEMB with the other device */
    class Line
    {
    public:
        explicit Line(SYSTEMB& bcu) :
            bcu(bcu),
            bus(*bcu.bus),
            model(bus)
        {
            REQUIRE(model.runUntilQuiet(LINE_LIMIT)); // the bus waits for a quiet line after begin()
        }

        /** The bus sends a group value write, the line runs until it is quiet; @return the data frames */
        size_t sendGroupFrame()
        {
            lpduInitStandardFrame(groupFrame, PRIORITY_LOW, OWN_ADDRESS, GROUP_ADDRESS, true, LPDU_HOP_COUNT_DEFAULT,
                                  GROUP_VALUE_APDU_LENGTH);
            setApciCommand(groupFrame, APCI_GROUP_VALUE_WRITE_PDU, GROUP_VALUE);
            model.clearSent();
            bus.sendTelegram(groupFrame, GROUP_FRAME_LENGTH);
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            return dataFrames();
        }

        /**
         * The other device writes @p value into PID_MAX_RETRY_COUNT with a connectionless A_PropertyValue_Write
         * (KNX 03_03_07 3.4.4.2 Figure 48), the device answers. @return the data frames of the response
         */
        size_t writeMaxRetryCount(const uint8_t value)
        {
            uint8_t frame[PROPERTY_FRAME_LENGTH] = {};
            propertyWriteFrame(frame, value, false);
            model.transmit(BusLineModel::withChecksum(BusLineModel::Bytes(frame, frame + PROPERTY_FRAME_LENGTH)));
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            model.clearSent();
            for (int run = 0; (run < LOOP_LIMIT) && !bus.sendingFrame(); run++)
            {
                bcu.loop();
            }
            REQUIRE(bus.sendingFrame());
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            return dataFrames();
        }

        /**
         * The other device opens a connection (T_Connect, KNX 03_03_04) and sends A_PropertyValue_Write of
         * @p value into PID_MAX_RETRY_COUNT as T_Data_Connected with sequence number 0. The device takes the
         * T_Connect with its loop, then it has received the write: the request waits for the next loop of the device.
         */
        void sendConnectedWrite(const uint8_t value)
        {
            uint8_t connect[CONNECT_FRAME_LENGTH] = {};
            lpduInitStandardFrame(connect, PRIORITY_SYSTEM, SOURCE_ADDRESS, OWN_ADDRESS, false, LPDU_HOP_COUNT_DEFAULT,
                                  0);
            connect[LPDU_STANDARD_TPCI_INDEX] = T_CONNECT_PDU;
            model.transmit(BusLineModel::withChecksum(BusLineModel::Bytes(connect, connect + CONNECT_FRAME_LENGTH)));
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            for (int run = 0; (run < LOOP_LIMIT) && bus.telegramReceived(); run++)
            {
                bcu.loop();
                model.run(LOOP_STEP);
            }
            REQUIRE_FALSE(bus.telegramReceived());
            REQUIRE_FALSE(bus.sendingFrame());

            uint8_t frame[PROPERTY_FRAME_LENGTH] = {};
            propertyWriteFrame(frame, value, true);
            model.transmit(BusLineModel::withChecksum(BusLineModel::Bytes(frame, frame + PROPERTY_FRAME_LENGTH)));
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            REQUIRE(bus.telegramReceived());
        }

        /// @return the frames of the bus to the group address, repetitions included
        size_t groupFrames() const { return framesTo(GROUP_ADDRESS, false).size(); }

        /// @return the repetitions of the first T_ACK frame of the bus to the other device
        size_t transportAckRepetitions() const
        {
            const std::vector<const BusLineModel::Frame*> acks = framesTo(SOURCE_ADDRESS, true);
            size_t repetitions = 0;
            while ((repetitions + 1 < acks.size()) && isRepeated(acks[repetitions + 1]->bytes.data()))
            {
                repetitions++;
            }
            return repetitions;
        }

        /// @return the frames of the bus without the acknowledges
        size_t dataFrames() const
        {
            size_t frames = 0;
            for (const BusLineModel::Frame& sent: model.sent())
            {
                if (sent.bytes.size() > 1)
                {
                    frames++;
                }
            }
            return frames;
        }

        BusLineModel* operator->() { return &model; }

    private:
        /**
         * Fills @p frame with the A_PropertyValue_Write of @p value into PID_MAX_RETRY_COUNT from the other device,
         * as T_Data_Connected with sequence number 0 if @p sequenced.
         */
        static void propertyWriteFrame(uint8_t (&frame)[PROPERTY_FRAME_LENGTH], const uint8_t value,
                                       const bool sequenced)
        {
            lpduInitStandardFrame(frame, PRIORITY_LOW, SOURCE_ADDRESS, OWN_ADDRESS, false, LPDU_HOP_COUNT_DEFAULT,
                                  PROPERTY_WRITE_APDU_LENGTH);
            setApciCommand(frame, APCI_PROPERTY_VALUE_WRITE_PDU, 0);
            if (sequenced)
            {
                frame[LPDU_STANDARD_TPCI_INDEX] |= T_SEQUENCED_COMMAND;
            }
            const std::vector<uint8_t> request = {DEVICE_OBJECT, MAX_RETRY_COUNT_PID, ELEMENTS_1_START_1, START_1_LOW,
                                                  value};
            std::copy(request.begin(), request.end(), frame + apciDataIndex(frame));
        }

        /// @return the frames of the bus to @p destination, only the T_ACK frames if @p transportAck
        std::vector<const BusLineModel::Frame*> framesTo(const uint16_t destination, const bool transportAck) const
        {
            std::vector<const BusLineModel::Frame*> frames;
            for (const BusLineModel::Frame& sent: model.sent())
            {
                if ((sent.bytes.size() > 1) && (lpduDestinationAddress(sent.bytes.data()) == destination) &&
                    (transportAck == (sent.bytes[LPDU_STANDARD_TPCI_INDEX] == T_ACK_PDU)))
                {
                    frames.push_back(&sent);
                }
            }
            return frames;
        }

        SYSTEMB& bcu;
        Bus& bus;
        BusLineModel model;
        uint8_t groupFrame[GROUP_FRAME_LENGTH + 1] = {}; // the bus adds the checksum
    };
} // namespace

// KNX 03_02_02 2.4.2: after a BUSY the frame is repeated up to busy_retry times, without an acknowledge up to
// nak_retry times; the values come from the stored PID_MAX_RETRY_COUNT at the start, at most 3 each
TEST_CASE("SYSTEMB takes the stored PID_MAX_RETRY_COUNT at the start", "[bus][systemb][max-retry]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;

    SECTION("nak_retry 2")
    {
        storeMaxRetryCount(bcu, maxRetryCount(3, 2));
        start(bcu);
        Line line(bcu);
        line->answerWith(NO_ANSWER);
        CHECK(line.sendGroupFrame() == 1 + 2);
    }

    SECTION("busy_retry 1")
    {
        storeMaxRetryCount(bcu, maxRetryCount(1, 3));
        start(bcu);
        Line line(bcu);
        line->answerWith(SB_BUS_BUSY);
        CHECK(line.sendGroupFrame() == 1 + 1);
    }

    SECTION("nak_retry 7 is limited to 3")
    {
        storeMaxRetryCount(bcu, maxRetryCount(7, 7));
        start(bcu);
        Line line(bcu);
        line->answerWith(NO_ANSWER);
        CHECK(line.sendGroupFrame() == 1 + LINK_REPETITIONS_MAX);
    }
}

// KNX 03_05_01 4.3.3: a write of PID_MAX_RETRY_COUNT sets the repetitions, from the next frame on: the response to
// the write is the next frame
TEST_CASE("SYSTEMB takes a written PID_MAX_RETRY_COUNT for the next frame", "[bus][systemb][max-retry]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    storeMaxRetryCount(bcu, maxRetryCount(3, 3));
    start(bcu);
    Line line(bcu);
    line->answerWith(NO_ANSWER);

    CHECK(line.writeMaxRetryCount(maxRetryCount(1, 2)) == 1 + 2);
    CHECK(line.sendGroupFrame() == 1 + 2);

    line->answerWith(SB_BUS_BUSY);
    CHECK(line.writeMaxRetryCount(maxRetryCount(2, 1)) == 1 + 2);
}

// New repetitions never apply to the frame that is being sent: it keeps the repetitions it started with, the next
// frame takes the new ones. The write of PID_MAX_RETRY_COUNT comes over the line as a connected request; the bus
// sends the T_ACK of it while the device serves it.
TEST_CASE("SYSTEMB keeps the repetitions of the frame that is being sent", "[bus][systemb][max-retry]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    storeMaxRetryCount(bcu, maxRetryCount(3, 3));
    start(bcu);
    Line line(bcu);
    line->answerWith(NO_ANSWER);

    line.sendConnectedWrite(maxRetryCount(0, 0));
    line->clearSent();
    bcu.loop();                                 // serves the write and starts the T_ACK
    REQUIRE_FALSE(bcu.bus->telegramReceived()); // this run of the loop has served the request
    REQUIRE(bcu.bus->sendingFrame());
    REQUIRE(line->runUntilQuiet(LINE_LIMIT));
    CHECK(line.transportAckRepetitions() == LINK_REPETITIONS_MAX);

    // the response to the write and the next group frame take the new repetitions
    line->answerWith(SB_BUS_ACK);
    for (int run = 0; run < LOOP_LIMIT; run++)
    {
        bcu.loop();
        line->run(LOOP_STEP);
    }
    REQUIRE(line->runUntilQuiet(LINE_LIMIT));
    line->answerWith(NO_ANSWER);
    line.sendGroupFrame();
    CHECK(line.groupFrames() == 1);
}
