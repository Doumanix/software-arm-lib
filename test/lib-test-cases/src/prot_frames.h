/*
 * Frames of a protocol test on the BCU under test (protocol.h): the BCU receives a frame from 10.0.1, a test step reads
 * the frame that the BCU sends back. The frames are system priority with hop count 6, from and to the individual
 * addresses 10.0.0 (the BCU) and 10.0.1 (the test). The TPDU counts from the TPCI octet on.
 * runProtocolScenario() runs the test steps of a test case on an initialized BCU.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_PROT_FRAMES_H_
#define TEST_LIB_TEST_CASES_PROT_FRAMES_H_

#include <protocol.h>
#include <bus_irq_probe.h>
#include <sblib/eib/bus_const.h>
#include <cstdint>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace protFrames
{
    using Frame = std::vector<uint8_t>;

    constexpr uint8_t STANDARD_FRAME_LENGTH_MAX = 15; //!< the length field of a standard frame has 4 bit

    /**
     * @brief Frame from 10.0.1 to 10.0.0, system priority, hop count 6.
     * @param extended True for an L_Data_Extended frame, false for a standard frame
     * @param tpdu     TPCI octet and the following APDU octets
     */
    inline Frame request(const bool extended, const Frame& tpdu)
    {
        Frame frame;
        const auto apduLength = static_cast<uint8_t>(tpdu.size() - 1);
        if (extended)
        {
            frame = {0x30, 0x60, 0xA0, 0x01, 0xA0, 0x00, apduLength};
        }
        else
        {
            frame = {0xB0, 0xA0, 0x01, 0xA0, 0x00, static_cast<uint8_t>(0x60 | apduLength)};
        }
        frame.insert(frame.end(), tpdu.begin(), tpdu.end());
        return frame;
    }

    /**
     * @brief Expected frame from 10.0.0 to 10.0.1, system priority, hop count 6.
     * @param extended True for an L_Data_Extended frame, false for a standard frame
     * @param tpdu     TPCI octet and the following APDU octets
     */
    inline Frame response(const bool extended, const Frame& tpdu)
    {
        Frame frame;
        const auto apduLength = static_cast<uint8_t>(tpdu.size() - 1);
        if (extended)
        {
            frame = {0x30, 0x60, 0xA0, 0x00, 0xA0, 0x01, apduLength};
        }
        else
        {
            frame = {0xB0, 0xA0, 0x00, 0xA0, 0x01, static_cast<uint8_t>(0x60 | apduLength)};
        }
        frame.insert(frame.end(), tpdu.begin(), tpdu.end());
        return frame;
    }

    /// @return true if a TPDU of @p tpdu needs an L_Data_Extended frame
    inline bool needsExtendedFrame(const Frame& tpdu)
    {
        return (tpdu.size() - 1) > STANDARD_FRAME_LENGTH_MAX;
    }

    /**
     * @brief Let the BCU under test receive a frame, the checksum is added.
     * @param frame Frame without the checksum
     */
    inline void receive(Frame frame)
    {
        Bus* bus = bcuUnderTest->bus;
        uint8_t checksum = 0xff;
        for (const uint8_t octet : frame)
        {
            checksum ^= octet;
        }
        frame.push_back(checksum);
        REQUIRE(frame.size() <= TelegramBufferSize);

        LPC_TMR16B1->IR = 0x00;
        memcpy(bus->telegram, frame.data(), frame.size());
        bus->telegramLen = static_cast<TelegramLength>(frame.size());
        bcuUnderTest->processTelegram(bus->telegram, bus->telegramLen);
        REQUIRE(bus->telegramLen == 0);
    }

    /**
     * @brief The frame the bus of the BCU under test sends next. Sending finishes with an acknowledge.
     * @return The frame without the checksum, empty if the bus sends nothing
     */
    inline Frame sent()
    {
        Bus* bus = bcuUnderTest->bus;
        LPC_TMR16B1->IR = 0x00;
        if (bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
        {
            busTimerInterrupt(*bus);
        }
        if (bus->sendCurTelegram == nullptr)
        {
            return {};
        }

        const Frame frame(bus->sendCurTelegram, bus->sendCurTelegram + telegramSize(bus->sendCurTelegram));

        // the same as _handleBusSendingInterrupt() in protocol.cpp
        if (bus->state == Bus::SEND_START_BIT)
        {
            _LPC_TMR16B1.TC += 10;
            bus->state = Bus::SEND_END_OF_TX;
            busTimerInterrupt(*bus);
            if (bus->state == Bus::SEND_WAIT_FOR_RX_ACK_WINDOW)
            {
                bus->telegram[0] = bus->currentByte = SB_BUS_ACK;
                bus->telegramLen = 1;
                bus->state = Bus::RECV_WAIT_FOR_STARTBIT_OR_TELEND;
                bus->nextByteIndex = 1;
                bus->parity = 1;
                _LPC_TMR16B1.IR = 0;
                busTimerInterrupt(*bus);
                bus->telegramLen = 0;
                LPC_TMR16B1->IR = 0x00;
            }
        }
        REQUIRE(((bus->state == Bus::IDLE) || (bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)));
        REQUIRE(bus->sendCurTelegram == nullptr);
        return frame;
    }

    /**
     * @brief Open a connection and send one T_Data_Connected with sequence number 0.
     * @param extended True for L_Data_Extended frames, false for standard frames
     * @param tpdu     TPCI octet (APCI bits only) and the following APDU octets
     * @return The response of the BCU under test, empty if there is none
     */
    inline Frame connectedRequest(const bool extended, Frame tpdu)
    {
        receive(request(extended, {0x80})); // T_Connect
        CHECK(sent().empty());

        tpdu[0] |= 0x40; // T_Data_Connected, sequence number 0
        receive(request(extended, tpdu));
        CHECK(sent() == Frame({0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2})); // T_ACK, sequence number 0
        bcuUnderTest->loop();
        return sent();
    }

    constexpr uint8_t TPCI_ACK_SEQUENCE_0 = 0xC2;
    constexpr uint8_t TPCI_DISCONNECT = 0x81;

    /**
     * @brief Opens a connection, sends one T_Data_Connected with sequence number 0, acknowledges the response and
     *        closes the connection, so a test step can send several requests one after the other.
     * @param tpdu TPCI octet (APCI bits only) and the following APDU octets
     * @return The response of the BCU under test, empty if there is none; the frame format follows the length
     */
    inline Frame connectedExchange(const Frame& tpdu)
    {
        const bool extended = needsExtendedFrame(tpdu);
        const Frame answer = connectedRequest(extended, tpdu);
        if (!answer.empty())
        {
            receive(request(false, {TPCI_ACK_SEQUENCE_0}));
        }
        receive(request(false, {TPCI_DISCONNECT}));
        bcuUnderTest->loop();
        CHECK(sent().empty());
        return answer;
    }

    namespace scenarioState
    {
        inline void (*steps)() = nullptr;                //!< the test steps of the running scenario
        constexpr uint16_t OWN_ADDRESS = 0xA000;         //!< the individual address of the BCU under test
        constexpr uint16_t MANUFACTURER = 0x0004;        //!< the mask data of the test case
        constexpr uint16_t DEVICE_TYPE = 0x2060;
        constexpr uint8_t VERSION = 0x01;

        inline void runSteps([[maybe_unused]] void* state, [[maybe_unused]] const unsigned int param)
        {
            steps();
        }

        inline void setUp(Telegram* tel, const uint16_t telCount)
        {
            bcuUnderTest->setOwnAddress(OWN_ADDRESS);
            telegramPreparation(bcuUnderTest, tel, telCount);
        }
    } // namespace scenarioState

    /**
     * @brief Runs test steps on an initialized BCU of the given type, one scenario of the protocol tests.
     * @param bcuType BCU type
     * @param name    Name of the test case
     * @param testSteps  Test steps, they use @ref bcuUnderTest
     */
    inline void runProtocolScenario(const BcuType bcuType, const char* name, void (*testSteps)())
    {
        Telegram telegrams[] = {{LOOP, 0, 0, 0, scenarioState::runSteps, {}}, {END, 0, 0, 0, nullptr, {0}}};
        Test_Case testCase = {name,
                              scenarioState::MANUFACTURER,
                              scenarioState::DEVICE_TYPE,
                              scenarioState::VERSION,
                              0,       // powerOnDelay
                              nullptr, // eepromSetup
                              scenarioState::setUp,
                              nullptr,
                              nullptr,
                              nullptr,
                              telegrams};
        scenarioState::steps = testSteps;
        executeTest(bcuType, &testCase);
        scenarioState::steps = nullptr;
    }
} // namespace protFrames

#endif /* TEST_LIB_TEST_CASES_PROT_FRAMES_H_ */
