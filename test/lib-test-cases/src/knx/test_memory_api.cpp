/*
 * Tests for the modified flag of the user EEPROM
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_user_eeprom.h"

#include <cstdint>
#include <iap_emu.h>

#include <catch.hpp> // If possible, include catch.hpp as last header


static constexpr uint32_t eepromStart = 0x100;
static constexpr uint32_t eepromSize = 1024;

/** Fills the memory with the pattern value = (index + 1) & 0xff through the array operator */
static void fillPattern(Memory& memory)
{
    for (uint32_t i = 0; i < memory.size(); i++)
    {
        memory[memory.startAddr() + i] = static_cast<uint8_t>(i + 1);
    }
}
TEST_CASE("UserEeprom marks modified only if a byte changes", "[memory_api]")
{
    IAP_Init_Flash(0xff);
    TestUserEeprom userEeprom(eepromStart, eepromSize, eepromSize);
    const uint32_t first = userEeprom.startAddr();
    fillPattern(userEeprom); // bytes 1, 2, 3, ...
    userEeprom.modified(false);

    const uint8_t same[] = {3, 4, 5};
    REQUIRE(userEeprom.setUInt8(first, 1));
    REQUIRE(userEeprom.setUInt16(first, 0x0102));
    REQUIRE(userEeprom.setUInt32(first, 0x01020304));
    REQUIRE(userEeprom.write(first + 2, same, sizeof(same)));
    REQUIRE(userEeprom.fill(first + 4, 0, 0));
    REQUIRE_FALSE(userEeprom.isModified());

    SECTION("setUInt8")
    {
        REQUIRE(userEeprom.setUInt8(first, 2));
        REQUIRE(userEeprom.isModified());
    }
    SECTION("setUInt16 changing the low byte")
    {
        REQUIRE(userEeprom.setUInt16(first, 0x0103));
        REQUIRE(userEeprom.isModified());
    }
    SECTION("setUInt32 changing the last byte")
    {
        REQUIRE(userEeprom.setUInt32(first, 0x01020305));
        REQUIRE(userEeprom.isModified());
    }
    SECTION("write changing one byte")
    {
        const uint8_t different[] = {3, 4, 6};
        REQUIRE(userEeprom.write(first + 2, different, sizeof(different)));
        REQUIRE(userEeprom.isModified());
    }
    SECTION("fill changing one byte")
    {
        userEeprom[first + 4] = 9;
        userEeprom[first + 5] = 9;
        userEeprom.modified(false);
        REQUIRE(userEeprom.fill(first + 4, 3, 9)); // the third byte differs
        REQUIRE(userEeprom.isModified());
    }
    SECTION("fill with the current content")
    {
        userEeprom[first + 4] = 9;
        userEeprom[first + 5] = 9;
        userEeprom.modified(false);
        REQUIRE(userEeprom.fill(first + 4, 2, 9));
        REQUIRE_FALSE(userEeprom.isModified());
    }
}

TEST_CASE("UserEeprom keeps the write delay of 50 ms", "[memory_api]")
{
    IAP_Init_Flash(0xff);
    TestUserEeprom userEeprom(eepromStart, eepromSize, eepromSize);
    userEeprom.modified(false);

    REQUIRE(userEeprom.setUInt8(userEeprom.startAddr(), 0x5a));
    REQUIRE(userEeprom.isModified());
    REQUIRE_FALSE(userEeprom.writeDelayElapsed());
}
