/*
 * The response of a confirmed restart (A_Restart with Erase Code 01h) is sent before the device disconnects
 *
 * A BusLineModel plays the other device and the bus timer. The restart request comes over the line as a connected
 * request. The device acknowledges it (T_ACK) and answers (A_Restart_Response), then it disconnects (T_Disconnect)
 * and restarts (KNX 03_05_02 3.7.1.2, 03_03_04). The end of the T_ACK is moved to the three places of one run of
 * the loop that matter: before the transport layer sends, after its check and before the check of the bus (the
 * programming button block of BcuBase::loop() reads layerStatus() there), and after the check of the bus.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <bus_line_model.h>
#include <iap_emu.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/mask0701.h>
#include <sblib/usr_callback.h>
#include <sblib/eib/systemb.h>
#include <sblib/timer.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int MANUFACTURER = 0x0004;
    constexpr int DEVICE_TYPE = 0x0001;
    constexpr int VERSION = 0x01;
    constexpr uint16_t OWN_ADDRESS = 0x1105;     // 1.1.5
    constexpr uint16_t PARTNER_ADDRESS = 0x1201; // 1.2.1, the other device
    constexpr uint64_t LINE_LIMIT = 2000000;     // the longest time the line runs until it is quiet, in microseconds
    constexpr uint64_t LOOP_STEP = 1000;         // microseconds the line runs after a run of the loop
    constexpr int LOOP_LIMIT = 2000;             // runs of the loop until the restart, 2 s
    constexpr int PROG_PIN_TEST = PIO2_0;        // a valid pin, BcuBase treats the pin value 0 as "none"

    constexpr uint8_t CONTROL_SYSTEM = 0xB0;
    constexpr uint8_t TPCI_INDEX = LPDU_STANDARD_TPCI_INDEX; // octet of the TPCI in a standard frame (03_02_02 2.2.4)
    constexpr uint8_t APCI_LOW_INDEX = TPCI_INDEX + 1; // the lower APCI bits follow the TPCI octet (03_03_07 Table 1)
    constexpr uint8_t HOP_COUNT_6 = 0x60;           // hop count 6 in bit 6..4 of the length octet (03_02_02 2.2.4)
    constexpr uint8_t SEQUENCE_NUMBER_Pos = 2;      // sequence number in bit 5..2 of the TPCI (03_03_04 Figure 3)
    constexpr uint8_t DEVICE_DESCRIPTOR_APCI_HIGH = 0x03; // A_DeviceDescriptor_Read, upper APCI bits (03_03_07 Table 1)
    constexpr uint8_t DEVICE_DESCRIPTOR_READ_TYPE_0 = 0x00; // descriptor type 0 (03_03_07 3.4.2.1)
    constexpr uint8_t T_CONNECT = 0x80;
    constexpr uint8_t T_DISCONNECT = 0x81;
    constexpr uint8_t T_ACK_PDU = 0xC2;
    constexpr uint8_t TPCI_ACK_MASK = 0xC3;         // the bits of the TPCI that tell T_ACK
    constexpr uint8_t TPCI_DATA_CONNECTED = 0x40;   // T_Data_Connected, sequence number 0
    constexpr uint8_t TPCI_DATA_CONNECTED_MASK = 0xC0;
    constexpr uint8_t APCI_RESTART_HIGH = 0x03;     // upper APCI bits of A_Restart and its response
    constexpr uint8_t APCI_RESTART_BASIC = 0x80;    // A_Restart of type 0, without an answer
    constexpr uint8_t APCI_RESTART_MASTER = 0x81;   // A_Restart of type 1, the Master Reset
    constexpr uint8_t APCI_RESTART_RESPONSE = 0xA1; // A_Restart_Response
    constexpr uint8_t ERASE_CODE_CONFIRMED_RESTART = 0x01;
    constexpr uint8_t CHANNEL_NUMBER_0 = 0x00;
    constexpr uint8_t MASTER_RESET_APDU_LENGTH = 3; // APCI low octet, Erase Code, Channel Number (03_05_02 Figure 29)
    constexpr uint8_t NO_ANSWER = 0;                // the other device doesn't acknowledge

    /** The length octet: hop count 6 and the  apduLength octets behind the TPCI octet (03_02_02 2.2.4) */
    constexpr uint8_t lengthOctet(const uint8_t apduLength)
    {
        return static_cast<uint8_t>(HOP_COUNT_6 | apduLength);
    }

    /** TPCI of T_Data_Connected with the sequence number @p sequence, the upper APCI bits @p apciHigh */
    constexpr uint8_t dataConnected(const uint8_t sequence, const uint8_t apciHigh)
    {
        return static_cast<uint8_t>(TPCI_DATA_CONNECTED | (sequence << SEQUENCE_NUMBER_Pos) | apciHigh);
    }

    using Data = std::vector<uint8_t>;
    using Frames = std::vector<std::string>;

    /** A bcu that runs @ref inWindow where BcuBase::loop() reads layerStatus() (public and virtual, the others stay) */
    template<class Bcu>
    class ProbeBcu : public Bcu
    {
    public:
        /** Called once in the next programming button block of the loop, between the transport layer and the bus */
        uint8_t& layerStatus() override
        {
            if (inWindow)
            {
                const std::function<void()> action = inWindow;
                inWindow = nullptr;
                action();
            }
            return Bcu::layerStatus();
        }

        std::function<void()> inWindow;
    };

    /** Thrown by @ref ResetStop */
    struct ResetReached
    {};

    /**
     * Stops the device at the reset: BcuDefault::softSystemReset() calls the callback with UsrCallbackType::reset
     * directly before the reset, the host test can't run the reset itself. The restart is that call.
     */
    class ResetStop : public UsrCallback
    {
    public:
        void Notify(const UsrCallbackType type) override
        {
            if (type == UsrCallbackType::reset)
            {
                restartTime = millis();
                throw ResetReached();
            }
        }

        unsigned int restartTime = 0;
    };

    /** A standard frame with the priority system from @p source to @p destination, the rest as given, the checksum */
    Data frame(const uint16_t source, const uint16_t destination, const Data& rest)
    {
        Data octets = {CONTROL_SYSTEM, static_cast<uint8_t>(source >> 8), static_cast<uint8_t>(source & 0xff),
                       static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination & 0xff)};
        octets.insert(octets.end(), rest.begin(), rest.end());
        return BusLineModel::withChecksum(octets);
    }

    /** The request of the other device: A_Restart of type @p apciLow, T_Data_Connected with @p sequence if connected */
    Data restartRequest(const uint8_t apciLow, const uint8_t sequence, const bool connected = true)
    {
        uint8_t tpci = APCI_RESTART_HIGH;
        if (connected)
        {
            tpci = dataConnected(sequence, APCI_RESTART_HIGH);
        }
        if (apciLow == APCI_RESTART_MASTER)
        {
            // the Erase Code and the Channel Number follow the APCI (03_05_02 3.7.1.2.3.1)
            return frame(PARTNER_ADDRESS, OWN_ADDRESS, {lengthOctet(MASTER_RESET_APDU_LENGTH), tpci, apciLow,
                                                        ERASE_CODE_CONFIRMED_RESTART, CHANNEL_NUMBER_0});
        }
        return frame(PARTNER_ADDRESS, OWN_ADDRESS, {lengthOctet(1), tpci, apciLow});
    }

    /** A control frame (T_Connect, T_Disconnect) from the other device */
    Data controlFrame(const uint8_t tpci)
    {
        return frame(PARTNER_ADDRESS, OWN_ADDRESS, {lengthOctet(0), tpci});
    }

    /** A_DeviceDescriptor_Read of type 0 from the other device, T_Data_Connected with @p sequence */
    Data descriptorRead(const uint8_t sequence)
    {
        return frame(PARTNER_ADDRESS, OWN_ADDRESS,
                     {lengthOctet(1), dataConnected(sequence, DEVICE_DESCRIPTOR_APCI_HIGH),
                      DEVICE_DESCRIPTOR_READ_TYPE_0});
    }

    /** Names the data frame of the bus: ACK, RESPONSE, DISCONNECT or OTHER */
    std::string nameOf(const BusLineModel::Frame& sent)
    {
        const uint8_t tpci = sent.bytes[TPCI_INDEX];
        if (tpci == T_DISCONNECT)
        {
            return "DISCONNECT";
        }
        if ((tpci & TPCI_ACK_MASK) == T_ACK_PDU)
        {
            return "ACK";
        }
        if (((tpci & TPCI_DATA_CONNECTED_MASK) == TPCI_DATA_CONNECTED) &&
            (sent.bytes[APCI_LOW_INDEX] == APCI_RESTART_RESPONSE))
        {
            return "RESPONSE";
        }
        return "OTHER";
    }

    /** The data frames of the bus since the last clearSent(), a repetition of a frame counted once */
    Frames sentFrames(const BusLineModel& model)
    {
        Frames names;
        for (const BusLineModel::Frame& sent: model.sent())
        {
            if (sent.bytes.size() > 1)
            {
                const std::string name = nameOf(sent);
                if (names.empty() || names.back() != name)
                {
                    names.push_back(name);
                }
            }
        }
        return names;
    }

    /** When the end of the T_ACK of the request happens */
    enum class AckEnd
    {
        BeforeTransportLayer, //!< before the run of the loop
        InWindow,             //!< after the check of the transport layer, before the check of the bus
        AfterBusCheck         //!< after the run of the loop
    };

    /** The device with its line and the other device, connected, the request not yet taken */
    template<class Bcu>
    struct Setup
    {
        Setup()
        {
            IAP_Init_Flash(0xff);
            bcu.begin(MANUFACTURER, DEVICE_TYPE, VERSION);
            bcu.setOwnAddress(OWN_ADDRESS);
            bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
            bcu.setProgPin(PROG_PIN_TEST);
            bcu.setUsrCallback(&resetStop);
            line = std::make_unique<BusLineModel>(*bcu.bus);
            REQUIRE(line->runUntilQuiet(LINE_LIMIT)); // the bus waits for a quiet line after begin()
            line->answerWith(SB_BUS_ACK);
            line->transmit(controlFrame(T_CONNECT));
            REQUIRE(line->runUntilQuiet(LINE_LIMIT));
            takeReceived();
            line->clearSent();
        }

        /** Runs the loop until the received telegram is processed */
        void takeReceived()
        {
            for (int run = 0; (run < LOOP_LIMIT) && bcu.bus->telegramReceived(); run++)
            {
                bcu.loop();
                line->run(LOOP_STEP);
            }
            REQUIRE_FALSE(bcu.bus->telegramReceived());
        }

        /** The other device sends @p request; one run of the loop takes it, the end of the T_ACK happens at @p end */
        void request(const Data& request, const AckEnd end)
        {
            line->transmit(request);
            REQUIRE(line->runUntilQuiet(LINE_LIMIT));
            REQUIRE(bcu.bus->telegramReceived());
            // the run that takes the request starts the T_ACK; the following run is the one of the cases
            bcu.loop();
            line->clearSent();
            runWithAckEnd(end);
        }

        /** One run of the loop with the end of the T_ACK at @p end */
        void runWithAckEnd(const AckEnd end)
        {
            std::function<void()> endAck = [this]() { REQUIRE(line->runUntilQuiet(LINE_LIMIT)); };
            if (end == AckEnd::BeforeTransportLayer)
            {
                endAck();
            }
            else if (end == AckEnd::InWindow)
            {
                bcu.inWindow = endAck;
            }
            bcu.loop();
            bcu.inWindow = nullptr;
            busSendingAfterLoop = bcu.bus->sendingFrame();
            if (end == AckEnd::AfterBusCheck)
            {
                endAck();
            }
        }

        /** Runs the loop and the line until the restart, at most 2 s. @return whether the device restarted */
        bool runUntilRestart()
        {
            try
            {
                for (int run = 0; run < LOOP_LIMIT; run++)
                {
                    bcu.loop();
                    line->run(LOOP_STEP);
                }
            }
            catch (const ResetReached&)
            {
                restarts++;
            }
            return restarts > 0;
        }

        ~Setup() { bcu.setUsrCallback(nullptr); }

        bool busSendingAfterLoop = false; //!< the bus was sending when the run of the loop ended
        ResetStop resetStop;
        int restarts = 0; //!< the device reached the reset
        ProbeBcu<Bcu> bcu;
        std::unique_ptr<BusLineModel> line;
    };
} // namespace


// The confirmed restart is answered wherever the end of the T_ACK falls: T_ACK, A_Restart_Response, T_Disconnect
TEMPLATE_TEST_CASE("A confirmed restart is answered before the device disconnects", "[restart][bus][systemb]",
                   SYSTEMB, MASK0701)
{
    const AckEnd end = GENERATE(AckEnd::BeforeTransportLayer, AckEnd::InWindow, AckEnd::AfterBusCheck);
    CAPTURE(static_cast<int>(end));
    Setup<TestType> s;

    s.request(restartRequest(APCI_RESTART_MASTER, 0), end);
    if (end == AckEnd::AfterBusCheck)
    {
        REQUIRE(s.busSendingAfterLoop); // the check of the bus returned: the T_ACK was still going
    }
    REQUIRE(s.runUntilRestart());

    const Frames expected = {"ACK", "RESPONSE", "DISCONNECT"};
    CHECK(sentFrames(*s.line) == expected);
    CHECK(s.restarts == 1);
}

// The device restarts although the other device doesn't acknowledge the response on the line
TEMPLATE_TEST_CASE("A confirmed restart happens without an acknowledge of the response", "[restart][bus][systemb]",
                   SYSTEMB, MASK0701)
{
    const AckEnd end = GENERATE(AckEnd::BeforeTransportLayer, AckEnd::InWindow, AckEnd::AfterBusCheck);
    CAPTURE(static_cast<int>(end));
    Setup<TestType> s;

    const unsigned int start = millis();
    s.request(restartRequest(APCI_RESTART_MASTER, 0), end);
    s.line->answerWith(NO_ANSWER); // the T_ACK is acknowledged, the frames after it are not
    REQUIRE(s.runUntilRestart());
    INFO("time from the request to the restart: " << (s.resetStop.restartTime - start) << " ms");

    const Frames frames = sentFrames(*s.line);
    REQUIRE(frames.size() >= 2);
    CHECK(frames[0] == "ACK");
    CHECK(frames[1] == "RESPONSE");
    CHECK(s.restarts == 1);
    CHECK((s.resetStop.restartTime - start) < 1000);
}

// The other device disconnects first: the restart comes anyway
TEMPLATE_TEST_CASE("A confirmed restart happens if the other device disconnects first", "[restart][bus][systemb]",
                   SYSTEMB, MASK0701)
{
    const AckEnd end = GENERATE(AckEnd::BeforeTransportLayer, AckEnd::InWindow, AckEnd::AfterBusCheck);
    CAPTURE(static_cast<int>(end));
    Setup<TestType> s;

    s.request(restartRequest(APCI_RESTART_MASTER, 0), end);
    s.line->transmit(controlFrame(T_DISCONNECT));
    REQUIRE(s.line->runUntilQuiet(LINE_LIMIT));
    REQUIRE(s.runUntilRestart());

    // the transport layer sends the waiting response before it takes the T_Disconnect of the other device, the
    // device then answers with its own T_Disconnect
    const Frames expected = {"ACK", "RESPONSE", "DISCONNECT"};
    CHECK(sentFrames(*s.line) == expected);
    CHECK(s.restarts == 1);
}

// The response of the former request is not acknowledged by the other device, it waits in the first buffer: the
// response to the restart waits in the second buffer. The transport layer sends it only after the T_ACK of the former
// response (state OPEN_WAIT), so the device disconnects without it. That is a known limit and as it was before: only
// the restart is certain. It comes at the latest when its timeout is over.
TEMPLATE_TEST_CASE("A confirmed restart happens if the former response is not acknowledged", "[restart][bus][systemb]",
                   SYSTEMB, MASK0701)
{
    const AckEnd end = GENERATE(AckEnd::BeforeTransportLayer, AckEnd::InWindow, AckEnd::AfterBusCheck);
    CAPTURE(static_cast<int>(end));
    Setup<TestType> s;

    // A_DeviceDescriptor_Read, sequence 0: T_ACK and response, the other device does not send a T_ACK
    s.line->transmit(descriptorRead(0));
    REQUIRE(s.line->runUntilQuiet(LINE_LIMIT));
    for (int run = 0; run < 20; run++)
    {
        s.bcu.loop();
        s.line->run(LOOP_STEP);
    }
    REQUIRE(s.line->runUntilQuiet(LINE_LIMIT));

    const unsigned int start = millis();
    s.request(restartRequest(APCI_RESTART_MASTER, 1), end);
    REQUIRE(s.runUntilRestart());
    INFO("time from the request to the restart: " << (s.resetStop.restartTime - start) << " ms");
    CHECK(s.restarts == 1);
    CHECK((s.resetStop.restartTime - start) < 1000);

    // T_ACK of the restart request and T_Disconnect, no A_Restart_Response (known limit, see above)
    const Frames expected = {"ACK", "DISCONNECT"};
    CHECK(sentFrames(*s.line) == expected);
}

// The restart without an answer (type 0) and the connectionless request behave as before
TEMPLATE_TEST_CASE("A basic restart is acknowledged, then the device disconnects", "[restart][bus][systemb]",
                   SYSTEMB, MASK0701)
{
    const AckEnd end = GENERATE(AckEnd::BeforeTransportLayer, AckEnd::InWindow, AckEnd::AfterBusCheck);
    CAPTURE(static_cast<int>(end));
    Setup<TestType> s;

    s.request(restartRequest(APCI_RESTART_BASIC, 0), end);
    REQUIRE(s.runUntilRestart());

    const Frames expected = {"ACK", "DISCONNECT"};
    CHECK(sentFrames(*s.line) == expected);
    CHECK(s.restarts == 1);
}

TEMPLATE_TEST_CASE("A connectionless basic restart sends nothing", "[restart][bus][systemb]", SYSTEMB, MASK0701)
{
    Setup<TestType> s;
    s.line->transmit(restartRequest(APCI_RESTART_BASIC, 0, false));
    REQUIRE(s.line->runUntilQuiet(LINE_LIMIT));
    s.line->clearSent();
    REQUIRE(s.runUntilRestart());
    CHECK(s.restarts == 1);
}
