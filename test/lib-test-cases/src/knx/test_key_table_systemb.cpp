/*
 * Tests of the key table of System B with the user EEPROM in RAM: the keys of A_Key_Write (KNX 03_03_07 3.5.8) stay
 * after a restart.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "load_state_helpers.h"
#include <iap_emu.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <memory>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace loadStateHelpers;

namespace
{
    // The access levels 0 to 2 have a key, the level 3 is the free access without a key (03_03_07 3.5.8 Figure 88,
    // 06 Profiles 4.2 row 12: 4 levels).
    constexpr uint8_t KEY_LEVELS = 3;
    constexpr uint32_t KEY_DEFAULT = 0xFFFFFFFF; //!< ex-factory value of a key (03_05_02 3.7.1.2.3.2.3 note 15)
    constexpr uint32_t KEYS[KEY_LEVELS] = {0x12345678, 0x9ABCDEF0, 0x0F1E2D3C};

    /** The key of the level @p level in the key table of the user EEPROM */
    uint32_t storedKey(const SYSTEMB& bcu, const uint8_t level)
    {
        return static_cast<const UserEepromSYSTEMB*>(bcu.userEeprom)->accessKey(level);
    }

    /** A System B with the user EEPROM in RAM and the flash */
    std::unique_ptr<SystemBTest> startSystemB()
    {
        auto bcu = std::make_unique<SystemBTest>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        return bcu;
    }

    /** A_Key_Write of the keys KEYS to the levels 0 to 2, each is answered with its level */
    void writeKeys(SystemBTest& bcu)
    {
        for (uint8_t level = 0; level < KEY_LEVELS; level++)
        {
            REQUIRE(keyWrite(bcu, level, KEYS[level]) == level);
        }
    }

    /** Checks that each level holds the key @p keys[level] */
    void checkKeys(const SYSTEMB& bcu, const uint32_t (&keys)[KEY_LEVELS])
    {
        for (uint8_t level = 0; level < KEY_LEVELS; level++)
        {
            INFO("level " << static_cast<int>(level));
            CHECK(storedKey(bcu, level) == keys[level]);
        }
    }

    constexpr uint32_t DEFAULT_KEYS[KEY_LEVELS] = {KEY_DEFAULT, KEY_DEFAULT, KEY_DEFAULT};
} // namespace

// KNX 03_03_07 3.5.8: the device stores the indicated key. The key table is in the user EEPROM: the flush writes it to
// the flash and the device reads it again after a restart. A new device has no key, like after a Master Reset.
TEST_CASE("SYSTEM B keeps the keys of A_Key_Write after a restart", "[userEeprom][key-write][systemB]")
{
    IAP_Init_Flash(0xff);
    std::unique_ptr<SystemBTest> bcu = startSystemB();
    checkKeys(*bcu, DEFAULT_KEYS);
    writeKeys(*bcu);

    REQUIRE(bcu->flushUserMemory(UsrCallbackType::flash));
    bcu.reset();
    bcu = startSystemB();
    checkKeys(*bcu, KEYS);
}
