/*
 * Tests for the setters of the BCU2 user EEPROM (userEepromBCU2.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <cstdint>
#include <iap_emu.h>
#include <sblib/eib/userEepromBCU2.h>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // Addresses of the table pointers of the BCU2 user EEPROM, low byte first (userEepromBCU2.h:237-238)
    constexpr uint32_t AddrTabAddrAddress = 0x0478;
    constexpr uint32_t AssocTabAddrAddress = 0x047A;
}

TEST_CASE("UserEepromBCU2 writes the table addresses at the BCU2 addresses", "[userEepromBCU2]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU2 eeprom;

    REQUIRE(eeprom.setAddrTabAddr(0x1234));
    REQUIRE(eeprom.setAssocTabAddr(0x5678));

    std::vector<uint8_t> bytes(4);
    REQUIRE(eeprom.read(AddrTabAddrAddress, bytes.data(), 2));
    REQUIRE(eeprom.read(AssocTabAddrAddress, bytes.data() + 2, 2));
    CHECK(bytes == std::vector<uint8_t> {0x34, 0x12, 0x78, 0x56});
    CHECK(eeprom.addrTabAddr() == 0x1234);
    CHECK(eeprom.assocTabAddr() == 0x5678);
}
