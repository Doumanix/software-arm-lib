/*
 * Tests for the setters of the BCU1 user EEPROM (userEepromBCU1.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <cstdint>
#include <iap_emu.h>
#include <sblib/eib/userEepromBCU1.h>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // Addresses of the system fields of the BCU1 user EEPROM (userEepromBCU1.h:83-103)
    constexpr uint32_t ManufacturerHAddress = 0x0103;
    constexpr uint32_t ManufacturerLAddress = 0x0104;
    constexpr uint32_t DeviceTypeHAddress = 0x0105;
    constexpr uint32_t DeviceTypeLAddress = 0x0106;
    constexpr uint32_t VersionAddress = 0x0107;
    constexpr uint32_t AppPeiTypeAddress = 0x0109;
    constexpr uint32_t PortADDRAddress = 0x010C;
    constexpr uint32_t RunErrorAddress = 0x010D;
    constexpr uint32_t OwnAddressAddress = 0x0117; //!< the own address in the address table, high byte first

    /** @return all bytes of @p eeprom */
    std::vector<uint8_t> content(const UserEepromBCU1& eeprom)
    {
        std::vector<uint8_t> bytes(eeprom.size());
        REQUIRE(eeprom.read(eeprom.startAddr(), bytes.data(), eeprom.size()));
        return bytes;
    }

    /** @return @p before with @p value at @p address of @p eeprom */
    std::vector<uint8_t> changed(const UserEepromBCU1& eeprom, std::vector<uint8_t> before, const uint32_t address,
                                 const uint8_t value)
    {
        before[address - eeprom.startAddr()] = value;
        return before;
    }
}

TEST_CASE("UserEepromBCU1 setManufacturerH writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setManufacturerH(0x12));
    CHECK(content(eeprom) == changed(eeprom, before, ManufacturerHAddress, 0x12));
    CHECK(eeprom.manufacturerH() == 0x12);
}

TEST_CASE("UserEepromBCU1 setManufacturerL writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setManufacturerL(0x34));
    CHECK(content(eeprom) == changed(eeprom, before, ManufacturerLAddress, 0x34));
    CHECK(eeprom.manufacturerL() == 0x34);
}

TEST_CASE("UserEepromBCU1 setDeviceTypeH writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setDeviceTypeH(0x56));
    CHECK(content(eeprom) == changed(eeprom, before, DeviceTypeHAddress, 0x56));
    CHECK(eeprom.deviceTypeH() == 0x56);
}

TEST_CASE("UserEepromBCU1 setDeviceTypeL writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setDeviceTypeL(0x78));
    CHECK(content(eeprom) == changed(eeprom, before, DeviceTypeLAddress, 0x78));
    CHECK(eeprom.deviceTypeL() == 0x78);
}

TEST_CASE("UserEepromBCU1 setVersion writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setVersion(0x9A));
    CHECK(content(eeprom) == changed(eeprom, before, VersionAddress, 0x9A));
    CHECK(eeprom.version() == 0x9A);
}

TEST_CASE("UserEepromBCU1 setAppPeiType writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setAppPeiType(0x5A));
    CHECK(content(eeprom) == changed(eeprom, before, AppPeiTypeAddress, 0x5A));
    CHECK(eeprom.appPeiType() == 0x5A);
}

TEST_CASE("UserEepromBCU1 setPortADDR writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setPortADDR(0xBC));
    CHECK(content(eeprom) == changed(eeprom, before, PortADDRAddress, 0xBC));
    CHECK(eeprom.portADDR() == 0xBC);
}

TEST_CASE("UserEepromBCU1 setRunError writes only its byte", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setRunError(0xDE));
    CHECK(content(eeprom) == changed(eeprom, before, RunErrorAddress, 0xDE));
    CHECK(eeprom.runError() == 0xDE);
}

TEST_CASE("UserEepromBCU1 setOwnAddressInAddrTable writes the two bytes high byte first", "[userEepromBCU1]")
{
    IAP_Init_Flash(0xFF);
    UserEepromBCU1 eeprom;
    const std::vector<uint8_t> before = content(eeprom);
    CHECK(eeprom.setOwnAddressInAddrTable(0x11C3));
    const std::vector<uint8_t> highByte = changed(eeprom, before, OwnAddressAddress, 0x11);
    CHECK(content(eeprom) == changed(eeprom, highByte, OwnAddressAddress + 1, 0xC3));
    CHECK(eeprom.physicalAddress() == 0x11C3);
}
