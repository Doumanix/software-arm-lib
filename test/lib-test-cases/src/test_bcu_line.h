/**
 * A BCU on the emulated KNX TP1 line (knx_tp1_line.h) for the unit tests of the transport and application layer
 * with standard and L_Data_Extended frames. A remote device sends frames to the BCU and reads its frames from the
 * line. The tests use the public interface of the BCU only.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_LIB_TEST_CASES_TEST_BCU_LINE_H_
#define SBLIB_TEST_LIB_TEST_CASES_TEST_BCU_LINE_H_

#include <cstdint>
#include <vector>
#include <sblib/digital_pin.h>
#include <sblib/io_pin_names.h>
#include <sblib/eib/bcu_const.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/knx_lpdu.h>
#include "knx_tp1_line.h"

using Frame = std::vector<uint8_t>; //!< The octets of a frame without the check octet

namespace bcu_line
{
    constexpr uint16_t OWN_ADDRESS = 0x11C8;    //!< Individual address of the BCU, 1.1.200
    constexpr uint16_t REMOTE_ADDRESS = 0x1102; //!< Individual address of the remote device, 1.1.2

    // BCU1 address table (KNX 03_05_01 v01.10.01 4.16.3, p. 223): UserEepromBCU1::addrTab() points to the own
    // address, the group addresses follow it
    constexpr uint8_t BCU1_GROUP_ADDRESSES_OFFSET = 2; //!< Octets of the own address in front of the group addresses

    constexpr int MANUFACTURER = 0x0004; //!< Manufacturer, device type and version given to begin()
    constexpr int DEVICE_TYPE = 0x2060;
    constexpr int VERSION = 0x01;

    // After begin() the bus waits for 50 bit times of idle line (KNX 03_02_02 v01.03.03 2.3.1, p. 32), the tests
    // wait 10 bit times longer
    constexpr uint64_t STARTUP_MARGIN_BIT_TIMES = 10;
    constexpr uint64_t STARTUP_TIME =
            (KnxTp1Line::IDLE_BIT_TIMES + STARTUP_MARGIN_BIT_TIMES) * KnxTp1Line::TP1_BIT_TIME;

    // A frame on the line has ended when the next character does not start one character time after the last one,
    // well before the time of the acknowledge (KNX 03_02_02 v01.03.03 1.4.1, p. 23)
    constexpr uint64_t FRAME_END_TIME = (KnxTp1Line::CHARACTER_BIT_TIMES + 1) * KnxTp1Line::TP1_BIT_TIME;

    // Time for loop() to process a received frame, shorter than the idle time before the BCU sends
    constexpr uint64_t PROCESSING_BIT_TIMES = 10;
    constexpr uint64_t PROCESSING_TIME = PROCESSING_BIT_TIMES * KnxTp1Line::TP1_BIT_TIME;

    // Longest time the tests wait for a frame of the BCU
    constexpr uint64_t RESPONSE_TIME = 200000;

    // Control field, KNX 03_02_02 v01.03.03 2.2.2 (Figure 28, p. 26): frame type in bit 7 (1 standard,
    // 0 extended), not repeated, system or low priority
    constexpr uint8_t STANDARD_SYSTEM = 0xB0;
    constexpr uint8_t EXTENDED_SYSTEM = 0x30;
    constexpr uint8_t STANDARD_LOW = 0xBC;
    constexpr uint8_t EXTENDED_LOW = 0x3C;

    // Octet 5 of a standard frame: address type in bit 7, hop count in bits 4..6, length in bits 0..3
    // (2.2.4.1, Figure 30, p. 27); CTRLE of an extended frame: address type, hop count, EFF 0000b in bits 0..3
    // (2.2.5.3, Figure 34, p. 29)
    constexpr uint8_t ADDRESS_TYPE_GROUP = 0x80;
    constexpr uint8_t HOP_COUNT_6 = 0x60;

    /**
     * @return True if a frame with this APDU length fits into the telegram buffer as an L_Data_Extended frame,
     *         including the check octet (KNX 03_02_02 v01.03.03 2.2.5.1, p. 29)
     */
    constexpr bool extendedFrameFits(const uint16_t apduLength)
    {
        return LPDU_EXTENDED_HEADER_LENGTH + apduLength + LPDU_CHECKSUM_LENGTH <= TelegramBufferSize;
    }

    /** @return The control field of a standard or extended frame with low or system priority */
    inline uint8_t controlField(const bool extended, const bool lowPriority)
    {
        if (extended)
        {
            if (lowPriority)
            {
                return EXTENDED_LOW;
            }
            return EXTENDED_SYSTEM;
        }
        if (lowPriority)
        {
            return STANDARD_LOW;
        }
        return STANDARD_SYSTEM;
    }

    /**
     * Build a frame without the check octet, hop count 6 (2.2.4.1, Figure 29, p. 27; 2.2.5.1, Figure 33, p. 29).
     *
     * @param extended    - True for an L_Data_Extended frame, false for a standard frame
     * @param lowPriority - True for low priority, false for system priority
     * @param source      - The source address
     * @param destination - The destination address
     * @param group       - True if the destination is a group address
     * @param tpdu        - The TPCI octet and the following octets of the APDU
     */
    inline Frame frame(const bool extended, const bool lowPriority, const uint16_t source, const uint16_t destination,
                       const bool group, const Frame& tpdu)
    {
        const auto apduLength = static_cast<uint8_t>(tpdu.size() - 1);
        uint8_t addressType = 0;
        if (group)
        {
            addressType = ADDRESS_TYPE_GROUP;
        }
        Frame octets = {controlField(extended, lowPriority)};
        if (extended)
        {
            octets.push_back(addressType | HOP_COUNT_6);
        }
        octets.push_back(static_cast<uint8_t>(source >> 8));
        octets.push_back(static_cast<uint8_t>(source & 0xff));
        octets.push_back(static_cast<uint8_t>(destination >> 8));
        octets.push_back(static_cast<uint8_t>(destination & 0xff));
        if (extended)
        {
            octets.push_back(apduLength);
        }
        else
        {
            octets.push_back(static_cast<uint8_t>(addressType | HOP_COUNT_6 | apduLength));
        }
        octets.insert(octets.end(), tpdu.begin(), tpdu.end());
        return octets;
    }

    /** @return A frame from the remote device to the individual address of the BCU */
    inline Frame request(const bool extended, const bool lowPriority, const Frame& tpdu)
    {
        return frame(extended, lowPriority, REMOTE_ADDRESS, OWN_ADDRESS, false, tpdu);
    }

    /** @return A standard frame from the BCU to the remote device */
    inline Frame response(const bool lowPriority, const Frame& tpdu)
    {
        return frame(false, lowPriority, OWN_ADDRESS, REMOTE_ADDRESS, false, tpdu);
    }

    /**
     * @return The longest APDU the telegram buffers hold: 15 for standard frames only, above for extended frames
     *         (KNX 03_02_02 v01.03.03 2.2.5.1, p. 29)
     */
    constexpr uint16_t bufferMaxApduLength()
    {
        if (extendedFrameFits(LPDU_STANDARD_MAX_APDU_LENGTH + 1))
        {
            return TelegramBufferSize - LPDU_EXTENDED_HEADER_LENGTH - LPDU_CHECKSUM_LENGTH;
        }
        return LPDU_STANDARD_MAX_APDU_LENGTH;
    }

    /**
     * @return The response of the BCU with low priority, an L_Data_Extended frame if the APDU does not fit into a
     *         standard frame
     */
    inline Frame responseFrame(const Frame& tpdu)
    {
        const bool extended = tpdu.size() - 1 > LPDU_STANDARD_MAX_APDU_LENGTH;
        return frame(extended, true, OWN_ADDRESS, REMOTE_ADDRESS, false, tpdu);
    }
} // namespace bcu_line

/**
 * A BCU of type Device, started with begin() on an idle emulated line.
 */
template<class Device>
struct BcuOnLine
{
    BcuOnLine() :
        line(*device.bus)
    {
        device.setOwnAddress(bcu_line::OWN_ADDRESS);
        device.begin(bcu_line::MANUFACTURER, bcu_line::DEVICE_TYPE, bcu_line::VERSION);
        run(bcu_line::STARTUP_TIME);
        // begin() connects the bus output to the line only after its first PWM cycle
        line.clearSentCharacters();
    }

    /**
     * Leave the emulated RX pin and timer16_1 as found. The line drives the pin and the timer; other tests (e.g. the
     * transport layer tests in test_prot_tlayer4.cpp) drive the bus with the pin and the timer as they find them.
     */
    ~BcuOnLine()
    {
        digitalWrite(PIN_EIB_RX, rxPinFound);
        _LPC_TMR16B1 = timerFound;
    }

    BcuOnLine(const BcuOnLine&) = delete;
    BcuOnLine& operator=(const BcuOnLine&) = delete;

    /**
     * Let the time run on the line and call loop() of the BCU.
     *
     * @param microseconds - The time to run
     */
    void run(const uint64_t microseconds)
    {
        const uint64_t end = line.now() + microseconds;
        while (line.now() < end)
        {
            line.run(KnxTp1Line::TP1_BIT_TIME);
            device.loop();
        }
    }

    /**
     * A remote device sends a frame to the BCU, the check octet is added (KNX 03_02_02 v01.03.03 2.2.4.1, p. 27).
     *
     * @param frame - The frame without the check octet
     * @return True if the BCU acknowledged the frame
     */
    bool receive(const Frame& frame)
    {
        Frame octets(frame);
        uint8_t check = 0xff;
        for (const uint8_t octet: frame)
        {
            check ^= octet;
        }
        octets.push_back(check);

        line.clearSentCharacters();
        line.sendFrameAndRun(octets.data(), static_cast<uint16_t>(octets.size()));
        const auto sent = line.sentCharacters();
        line.clearSentCharacters();
        // loop() processes the received frame. The BCU sends a frame only after 50 bit times of idle line
        // (KNX 03_02_02 v01.03.03 2.3.1, p. 32), so nothing is sent while it runs.
        run(bcu_line::PROCESSING_TIME);
        return (sent.size() == 1) && (sent[0].value == SB_BUS_ACK);
    }

    /**
     * Run until the BCU has sent a frame and acknowledge it as the remote device.
     *
     * @return The frame without the check octet, empty if the BCU sent nothing within @ref bcu_line::RESPONSE_TIME
     */
    Frame sentFrame()
    {
        const uint64_t end = line.now() + bcu_line::RESPONSE_TIME;
        std::vector<LineCharacter> sent;
        while (line.now() < end)
        {
            run(KnxTp1Line::TP1_BIT_TIME);
            sent = line.sentCharacters();
            if (!sent.empty() && (line.now() > sent.back().start + bcu_line::FRAME_END_TIME))
            {
                break;
            }
        }
        if (sent.empty())
        {
            return {};
        }

        line.acknowledge(SB_BUS_ACK);
        line.clearSentCharacters();

        Frame frame;
        uint8_t check = 0xff;
        for (const auto& character: sent)
        {
            frame.push_back(character.value);
            check ^= character.value;
        }
        if (check != 0)
        {
            return {0xff}; // a wrong check octet does not match any expected frame
        }
        frame.pop_back();
        return frame;
    }

    const bool rxPinFound = digitalRead(PIN_EIB_RX); //!< The emulated RX pin before the line was set up
    const LPC_TMR_TypeDef timerFound = _LPC_TMR16B1; //!< The emulated timer16_1 before the line was set up
    Device device;                                   //!< The BCU under test, it creates the bus
    KnxTp1Line line;                                 //!< The line of the bus of the BCU
};

#endif /* SBLIB_TEST_LIB_TEST_CASES_TEST_BCU_LINE_H_ */
