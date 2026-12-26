/*
 * Tests for the end of the allocation range of the SYSTEM B user EEPROM: a segment up to the end keeps all its octets
 * when the user EEPROM is saved and read back.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/systemb/store.h>
#include <iap_emu.h>
#include <cstdint>
#include <catch.hpp>

namespace
{
    constexpr uint32_t ADDR_TABLE = 0;
    constexpr uint8_t LAST_OCTET_VALUE = 0xA5; //!< not 0, the mark of a valid copy in the flash (UserEeprom)
} // namespace

TEST_CASE("SYSTEM B keeps the last octet of a segment up to the allocation end when it saves",
          "[systemb][userEeprom][allocationEnd]")
{
    IAP_Init_Flash(0xff);
    {
        UserEepromSYSTEMB eeprom;
        SystemBStore& store = eeprom.store();
        const uint32_t lastOctet = UserEepromSYSTEMB::ALLOCATION_END - 1;
        REQUIRE(store.setTableAddr(ADDR_TABLE, static_cast<uint16_t>(UserEepromSYSTEMB::ALLOCATION_START)));
        REQUIRE(store.setAllocationSize(ADDR_TABLE,
                                        UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START));
        REQUIRE(store.write(lastOctet, &LAST_OCTET_VALUE, 1));
        REQUIRE(eeprom.writeUserEeprom());
        delete[] eeprom.mirror();
    }

    UserEepromSYSTEMB restored;
    CHECK(restored.getUInt8(UserEepromSYSTEMB::ALLOCATION_END - 1) == LAST_OCTET_VALUE);
    delete[] restored.mirror();
}
