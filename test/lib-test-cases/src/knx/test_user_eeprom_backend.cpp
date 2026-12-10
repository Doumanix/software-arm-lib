/*
 * Tests for the flush errors of the user EEPROM and the interface of its backends (userEepromBackend.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_user_eeprom.h"
#include "probe_backend.h"
#include <iap_emu.h>
#include <sblib/eib/userEepromBackend.h>
#include <sblib/timer.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // The user EEPROM of a BCU1 (userEepromBCU1.h): 0x100 - 0x1ff, its RAM mirror takes 256 bytes of the flash
    constexpr uint32_t EepromStart = 0x100;
    constexpr uint32_t EepromSize = 256;
    constexpr uint32_t MirrorFlashSize = 256;

    constexpr uint32_t TestOffset = 0x10;                       //!< a byte of the user EEPROM, as an offset
    constexpr uint32_t TestAddress = EepromStart + TestOffset; //!< the same byte, as an address
    constexpr uint8_t TestValue = 0x5a;

    constexpr uint32_t ModifiedAt = 100;  //!< millis() of the change
    constexpr uint32_t WriteDelayMs = 50; //!< UserEeprom::modified() delays the write by it (userEeprom.cpp)
}

TEST_CASE("A failed flush of the backend keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, backend);
    CHECK(eeprom.userEepromData == nullptr);
    CHECK(eeprom.setUInt8(TestAddress, TestValue));
    CHECK(eeprom.isModified());
    CHECK(eeprom.getUInt8(TestAddress) == TestValue);

    backend->failFlush = true;
    CHECK_FALSE(eeprom.writeUserEeprom());
    CHECK(eeprom.isModified());

    backend->failFlush = false;
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    CHECK(backend->flushes == 2);

    CHECK(eeprom.writeUserEeprom()); // nothing to write
    CHECK(backend->flushes == 2);

    CHECK(eeprom.setUInt8(TestAddress, TestValue)); // unchanged
    CHECK_FALSE(eeprom.isModified());
}

TEST_CASE("A user EEPROM with a backend doesn't read the flash sector of the RAM mirror", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    TestUserEeprom mirror(EepromStart, EepromSize, MirrorFlashSize);
    REQUIRE(mirror.setUInt8(TestAddress, TestValue));
    REQUIRE(mirror.writeUserEeprom());

    ProbeBackend backend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, &backend);
    CHECK(eeprom.getUInt8(TestAddress) == 0); // the content of the backend, not the page in the flash
    CHECK_FALSE(eeprom.isModified());
}

TEST_CASE("A busy backend delays the write of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, backend);
    setMillis(ModifiedAt);
    eeprom.modified(true);
    setMillis(ModifiedAt + WriteDelayMs + 1);

    backend->isBusy = true;
    CHECK_FALSE(eeprom.writeDelayElapsed());
    backend->isBusy = false;
    CHECK(eeprom.writeDelayElapsed());
}

TEST_CASE("A failed flash write of the RAM mirror keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    CHECK(eeprom.backend() == nullptr);
    REQUIRE(eeprom.setUInt8(TestAddress, TestValue));

    SECTION("erasing the sector fails")
    {
        iap_fail_countdown = 1; // the first write erases the sector
        CHECK_FALSE(eeprom.writeUserEeprom());
        TestUserEeprom restarted(EepromStart, EepromSize, MirrorFlashSize); // reads the flash again
        CHECK(restarted.getUInt8(TestAddress) == 0); // no valid page in the flash
    }

    SECTION("programming fails")
    {
        iap_fail_countdown = 2; // erasing the sector works, programming the first chunk fails
        CHECK_FALSE(eeprom.writeUserEeprom());
    }

    REQUIRE(iap_fail_countdown == 0);
    CHECK(eeprom.isModified());
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    TestUserEeprom restarted(EepromStart, EepromSize, MirrorFlashSize); // reads the valid page of the flash
    CHECK(restarted.getUInt8(TestAddress) == TestValue);
}
