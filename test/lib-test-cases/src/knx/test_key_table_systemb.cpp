/*
 * Tests of the key table of System B with the user EEPROM in RAM: the keys of A_Key_Write (KNX 03_03_07 3.5.8) stay
 * after a restart, and the Master Reset sets them to their default as 03_05_02 3.7.1.2.3.2.3 demands.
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
        return static_cast<const UserEepromSYSTEMB*>(bcu.userEeprom)->store().accessKey(level);
    }

    /** A System B with the user EEPROM in RAM and the flash */
    std::unique_ptr<SYSTEMB> startSystemB()
    {
        auto bcu = std::make_unique<SYSTEMB>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        return bcu;
    }

    /** A_Key_Write of the keys KEYS to the levels 0 to 2, each is answered with its level */
    void writeKeys(SYSTEMB& bcu)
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
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    checkKeys(*bcu, DEFAULT_KEYS);
    writeKeys(*bcu);

    flushFromLoop(*bcu);
    REQUIRE_FALSE(bcu->userEeprom->isModified()); // written to the flash
    bcu.reset();
    bcu = startSystemB();
    checkKeys(*bcu, KEYS);
}

// KNX 03_05_02 3.7.1.2.3.2.3: the Confirmed Restart (01h) does not change the keys. "Reset to default" (02h) and "Reset
// to default without IA" (07h) set the keys of the level of the Management Client and of the higher levels to their
// default; the client always has the level 0 at System B (06 Profiles 4.2 note 10), so all keys get FFFFFFFFh.
TEST_CASE("SYSTEM B Master Reset and the keys of A_Key_Write", "[userEeprom][key-write][master-reset][systemB]")
{
    IAP_Init_Flash(0xff);
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    writeKeys(*bcu);
    // the Master Reset resets the keys in softSystemReset(), the callback stops it before the reset itself
    ResetStop resetStop;
    bcu->setUsrCallback(&resetStop);

    SECTION("01h Confirmed Restart")
    {
        REQUIRE(bcu->masterResetErase(T_MASTERRESET_CONFIRMED_RESTART, 0) == T_RESTART_NO_ERROR);
        CHECK_THROWS_AS(bcu->softSystemReset(), ResetReached);
        checkKeys(*bcu, KEYS);
    }

    SECTION("02h Reset to default and 07h Reset to default without IA")
    {
        const uint8_t eraseCode = GENERATE(T_MASTERRESET_FACTORY_RESET, T_MASTERRESET_FACTORY_WO_IA);
        CAPTURE(eraseCode);
        REQUIRE(bcu->masterResetErase(eraseCode, 0) == T_RESTART_NO_ERROR);
        CHECK_THROWS_AS(bcu->softSystemReset(), ResetReached);
        checkKeys(*bcu, DEFAULT_KEYS);
    }

    bcu->setUsrCallback(nullptr);
}
