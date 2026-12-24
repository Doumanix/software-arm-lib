/*
 *  test_knx_lpdu_individual_address_broadcast.cpp - Unit tests of lpduIsIndividualAddressBroadcast() (knx_lpdu.h) and
 *  the APDU lengths of A_IndividualAddress_Write and _Read (apci.h). A T_Data_Broadcast-PDU goes to 0000h with the
 *  address type group and the TPCI bits 7..2 = 000000b (KNX 03_03_04 v01.02.03 Figure 3, page 6); the frames are
 *  standard frames (KNX 03_02_02 2.2.4) and extended frames (2.2.5).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>

#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // A_IndividualAddress_Read 1.1.2 -> 0000h, priority system, group, hop count 6, APDU length 1, TPCI 00h with the
    // APCI 0100000000b (KNX 03_03_07 v02.01.01 3.2.3 Figure 10)
    constexpr uint8_t STANDARD_READ[] = {0xB0, 0x11, 0x02, 0x00, 0x00, 0xE1, 0x01, 0x00};
    // the same with a sequence number 1 in the TPCI bits 5..2 (44h): a numbered PDU, not T_Data_Broadcast
    constexpr uint8_t STANDARD_READ_NUMBERED[] = {0xB0, 0x11, 0x02, 0x00, 0x00, 0xE1, 0x45, 0x00};
    // the same with the address type individual: T_Data_Individual to 0.0.0
    constexpr uint8_t STANDARD_READ_INDIVIDUAL[] = {0xB0, 0x11, 0x02, 0x00, 0x00, 0x61, 0x01, 0x00};
    // the same to the group address 0/0/1: T_Data_Group
    constexpr uint8_t STANDARD_READ_GROUP[] = {0xB0, 0x11, 0x02, 0x00, 0x01, 0xE1, 0x01, 0x00};
    // A_IndividualAddress_Read as an extended frame: CTRLE with group and hop count 6, APDU length 1
    constexpr uint8_t EXTENDED_READ[] = {0x30, 0xE0, 0x11, 0x02, 0x00, 0x00, 0x01, 0x01, 0x00};
    // the same with the TPCI bit 7 set (81h, a control PDU)
    constexpr uint8_t EXTENDED_READ_CONTROL[] = {0x30, 0xE0, 0x11, 0x02, 0x00, 0x00, 0x01, 0x81, 0x00};

    // APDU lengths behind the TPCI octet: Write octets 7 to 9, Read octet 7 (Figures 9 and 10)
    constexpr uint8_t WRITE_APDU_LENGTH = 3;
    constexpr uint8_t READ_APDU_LENGTH = 1;
} // namespace

TEST_CASE("lpduIsIndividualAddressBroadcast: T_Data_Broadcast only", "[SBLIB][KNX][LPDU]")
{
    REQUIRE(lpduIsIndividualAddressBroadcast(STANDARD_READ));
    REQUIRE(lpduIsIndividualAddressBroadcast(EXTENDED_READ));
    REQUIRE_FALSE(lpduIsIndividualAddressBroadcast(STANDARD_READ_NUMBERED));
    REQUIRE_FALSE(lpduIsIndividualAddressBroadcast(STANDARD_READ_INDIVIDUAL));
    REQUIRE_FALSE(lpduIsIndividualAddressBroadcast(STANDARD_READ_GROUP));
    REQUIRE_FALSE(lpduIsIndividualAddressBroadcast(EXTENDED_READ_CONTROL));
}

TEST_CASE("APDU lengths of A_IndividualAddress_Write and _Read", "[SBLIB][KNX][APCI]")
{
    REQUIRE(APCI_INDIVIDUAL_ADDRESS_WRITE_APDU_LENGTH == WRITE_APDU_LENGTH);
    REQUIRE(APCI_INDIVIDUAL_ADDRESS_READ_APDU_LENGTH == READ_APDU_LENGTH);
}
