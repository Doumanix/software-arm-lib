/**
 * Bus under test on the emulated KNX TP1 line (knx_tp1_line.h) for the unit tests of Bus (test_bus_receive.cpp,
 * test_bus_send.cpp). The tests use the public interface of Bus only.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_LIB_TEST_CASES_TEST_BUS_H_
#define SBLIB_TEST_LIB_TEST_CASES_TEST_BUS_H_

#include "knx_tp1_line.h"

#include <sblib/bits.h>
#include <sblib/digital_pin.h>
#include <sblib/io_pin_names.h>
#include <sblib/utils.h>
#include <sblib/eib/bcu_const.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/bus.h>
#include <sblib/eib/callback_bus.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/knx_tpdu.h>

#include <cstdint>
#include <vector>

/**
 * Frames, addresses and helpers shared by the unit tests of Bus (KNX 03_02_02 v01.03.03: standard frame 2.2.4.1,
 * Figure 30, p. 27; L_Data_Extended frame 2.2.5.1, Figure 33, p. 29).
 */
namespace bus_line
{
    using Frame = std::vector<uint8_t>;      //!< The octets of a frame without the check octet
    using LineOctets = std::vector<uint8_t>; //!< The octets of a frame and its check octet, as on the line

    constexpr uint16_t OWN_ADDRESS = 0x1203; //!< Individual address of the bus under test, 1.2.3
    constexpr uint16_t GROUP = 0x0064;       //!< Group address 0/0/100, the bus has no address table
    /** Layer status of a bus with link and transport layer */
    constexpr uint8_t LAYERS_WITH_TRANSPORT_LAYER = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;

    /** Control field of a standard frame: not repeated, data frame, low priority (2.2.2, Figure 28, p. 26) */
    constexpr uint8_t STANDARD_CONTROL = SB_TEL_LONG_FRAME_FLAG | SB_TEL_REPEAT_FLAG | SB_TEL_ACK_FRAME_FLAG |
                                         SB_TEL_PRIO_FLAG;
    /** Control field of an L_Data_Extended frame: frame type bit 7 cleared, otherwise as STANDARD_CONTROL */
    constexpr uint8_t EXTENDED_CONTROL = STANDARD_CONTROL & ~SB_TEL_LONG_FRAME_FLAG;

    // Octet 5 of a standard frame and extended control field CTRLE (octet 1) of an extended frame: address type
    // in bit 7, hop count in bits 4..6, length (standard) or extended frame format EFF (extended) in bits 0..3
    // (2.2.4.1, Figure 30, p. 27; 2.2.5.3, Figure 34, p. 29)
    constexpr uint8_t ADDRESS_TYPE_GROUP = T_GROUP_ADDRESS_FLAG_Msk; //!< Address type: group address
    constexpr uint8_t ADDRESS_TYPE_PHYSICAL = 0;                     //!< Address type: individual address
    constexpr uint8_t HOP_COUNT_Pos = 4;                             //!< Position of the hop count
    constexpr uint8_t HOP_COUNT_6 = 6 << HOP_COUNT_Pos;              //!< Hop count 6

    constexpr uint8_t TPCI = T_GROUP_PDU;    //!< TPCI octet of T_Data_Group, not evaluated by the bus
    constexpr uint8_t EMPTY_APDU_LENGTH = 0; //!< No octet behind the TPCI octet, the shortest frame
    constexpr uint8_t SHORT_APDU_LENGTH = 1; //!< One data octet behind the TPCI octet

    /** Length field 255 of an extended frame is an escape code (2.2.5.6, p. 30) */
    constexpr uint8_t LENGTH_FIELD_ESCAPE = 255;

    /** The check octet is the inverted XOR of all octets before it (2.2.4.6, p. 28): the XOR starts with all bits 1 */
    constexpr uint8_t CHECK_OCTET_START = 0xff;

    /** Data octets of an extended frame that fills the telegram buffer */
    constexpr uint16_t EXTENDED_DATA_OCTETS_FILLING_BUFFER =
            TelegramBufferSize - LPDU_EXTENDED_HEADER_LENGTH - LPDU_CHECKSUM_LENGTH;

    /**
     * @param octets - The octets of a frame
     * @param count  - The number of octets before the check octet
     * @return The check octet of the octets
     */
    inline uint8_t checkOctet(const uint8_t* octets, const uint16_t count)
    {
        uint8_t checksum = CHECK_OCTET_START;
        for (uint16_t i = 0; i < count; ++i)
        {
            checksum ^= octets[i];
        }
        return checksum;
    }

    /** @return The octets of a frame and its check octet, as sent on the line */
    inline LineOctets withCheckOctet(const Frame& octets)
    {
        LineOctets characters = octets;
        characters.push_back(checkOctet(octets.data(), static_cast<uint16_t>(octets.size())));
        return characters;
    }

    /** Append an address, the high octet first */
    inline void appendAddress(Frame& octets, const uint16_t address)
    {
        octets.push_back(HIGH_BYTE(address));
        octets.push_back(lowByte(address));
    }

    /** Append the TPCI octet and the data octets 0, 1, 2, ... */
    inline void appendTpdu(Frame& octets, const uint16_t dataOctets)
    {
        octets.push_back(TPCI);
        for (uint16_t i = 0; i < dataOctets; ++i)
        {
            octets.push_back(static_cast<uint8_t>(i));
        }
    }

    /**
     * @return A standard frame without the check octet, hop count 6 (2.2.4.1, Figure 30, p. 27)
     * @param source      - The source address
     * @param destination - The destination address
     * @param addressType - ADDRESS_TYPE_GROUP or ADDRESS_TYPE_PHYSICAL
     * @param lengthField - The length field in bits 0..3 of octet 5
     * @param dataOctets  - The number of data octets behind the TPCI octet
     */
    inline Frame standardFrame(const uint16_t source, const uint16_t destination, const uint8_t addressType,
                               const uint8_t lengthField, const uint16_t dataOctets)
    {
        Frame octets = {STANDARD_CONTROL};
        appendAddress(octets, source);
        appendAddress(octets, destination);
        octets.push_back(addressType | HOP_COUNT_6 | lengthField);
        appendTpdu(octets, dataOctets);
        return octets;
    }

    /**
     * @return An L_Data_Extended frame without the check octet, hop count 6 (2.2.5.1, Figure 33, p. 29)
     * @param source      - The source address
     * @param destination - The destination address
     * @param addressType - ADDRESS_TYPE_GROUP or ADDRESS_TYPE_PHYSICAL
     * @param eff         - The extended frame format in bits 0..3 of CTRLE
     * @param lengthField - The length field (octet 6)
     * @param dataOctets  - The number of data octets behind the TPCI octet
     */
    inline Frame extendedFrame(const uint16_t source, const uint16_t destination, const uint8_t addressType,
                               const uint8_t eff, const uint8_t lengthField, const uint16_t dataOctets)
    {
        Frame octets = {EXTENDED_CONTROL, static_cast<uint8_t>(addressType | HOP_COUNT_6 | eff)};
        appendAddress(octets, source);
        appendAddress(octets, destination);
        octets.push_back(lengthField);
        appendTpdu(octets, dataOctets);
        return octets;
    }
} // namespace bus_line

/**
 * Callback of the bus under test: provides the layer status and records the end of sending.
 */
class BusTestCallback : public CallbackBus
{
public:
    void finishedSendingTelegram(bool successful) override;
    [[nodiscard]] uint8_t getLayerStatus() const override;

    uint8_t layerStatus = bus_line::LAYERS_WITH_TRANSPORT_LAYER; //!< Layer status returned to the bus
    uint16_t finishedCount = 0;  //!< Number of calls of finishedSendingTelegram()
    bool lastSuccessful = false; //!< Parameter of the last call of finishedSendingTelegram()
};

/**
 * A bus on timer16_1 without address table, started with Bus::begin() on an idle emulated line.
 */
struct BusOnLine
{
    /**
     * @param ownAddress  - The physical address of the bus
     * @param layerStatus - The layer status the callback returns
     */
    BusOnLine(uint16_t ownAddress, uint8_t layerStatus);

    /**
     * Leave the emulated RX pin and timer16_1 as found. The line drives the pin and the timer; other tests (e.g. the
     * transport layer tests in test_prot_tlayer4.cpp) drive the bus with the pin and the timer as they find them.
     */
    ~BusOnLine();

    BusOnLine(const BusOnLine&) = delete;
    BusOnLine& operator=(const BusOnLine&) = delete;

    const bool rxPinFound = digitalRead(PIN_EIB_RX); //!< The emulated RX pin before the line was set up
    const LPC_TMR_TypeDef timerFound = _LPC_TMR16B1; //!< The emulated timer16_1 before the line was set up
    BusTestCallback callback;                        //!< Callback of the bus
    Bus bus;                                         //!< The bus under test
    KnxTp1Line line;                                 //!< The line of the bus
};

#endif /* SBLIB_TEST_LIB_TEST_CASES_TEST_BUS_H_ */
