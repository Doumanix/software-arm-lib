/*
 * Tests for the flush errors of the user EEPROM and the interface of its backends (userEepromBackend.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <catch.hpp> // If possible, include catch.hpp as last header

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "test_user_eeprom.h"
#include "probe_backend.h"
#include "write_failure_reset.h"
#include "../fatal_error_throws.h"
#include <iap_emu.h>
#include <protocol.h> // grants access to private and protected members of the bcu classes
#include <sblib/eib/bcu1.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userEepromBackend.h>
#include <sblib/timer.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

TEST_CASE("A failed flush of the backend keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(256);
    TestUserEeprom eeprom(0x100, 256, backend);
    CHECK(eeprom.userEepromData == nullptr);
    CHECK(eeprom.setUInt8(0x110, 0x5a));
    CHECK(eeprom.isModified());
    CHECK(eeprom.getUInt8(0x110) == 0x5a);

    backend->failFlush = true;
    CHECK_FALSE(eeprom.writeUserEeprom());
    CHECK(eeprom.isModified());

    backend->failFlush = false;
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    CHECK(backend->flushes == 2);

    CHECK(eeprom.writeUserEeprom()); // nothing to write
    CHECK(backend->flushes == 2);

    CHECK(eeprom.setUInt8(0x110, 0x5a)); // unchanged
    CHECK_FALSE(eeprom.isModified());
}

TEST_CASE("A busy backend delays the write of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(256);
    TestUserEeprom eeprom(0x100, 256, backend);
    setMillis(100);
    eeprom.modified(true);
    setMillis(151);

    backend->isBusy = true;
    CHECK_FALSE(eeprom.writeDelayElapsed());
    backend->isBusy = false;
    CHECK(eeprom.writeDelayElapsed());
}

TEST_CASE("A failed flash write of the RAM mirror keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    TestUserEeprom eeprom(0x100, 256, 256);
    CHECK(eeprom.backend() == nullptr);
    REQUIRE(eeprom.setUInt8(0x110, 0x5a));

    SECTION("erasing the sector fails")
    {
        iap_fail_countdown = 1; // the first write erases the sector
        CHECK_FALSE(eeprom.writeUserEeprom());
        CHECK(eeprom.findValidPage() == nullptr);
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
    uint8_t* page = eeprom.findValidPage();
    REQUIRE(page != nullptr);
    CHECK(page[0x10] == 0x5a);
}

TEST_CASE("BCU2::loop() gives the backend of the user EEPROM a step", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(UserEepromMASK0701::SIZE);
    MASK0701 bcu(backend);
    REQUIRE(bcu.userEeprom->backend() == backend);
    bcu.begin(0x004c, 0x03f2, 0x10);

    const int loops = backend->loops;
    bcu.loop();
    bcu.loop();
    CHECK(backend->loops == loops + 2);
}

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
TEST_CASE("Property values have no pointer into a user EEPROM without the RAM mirror", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    MASK0701 bcu(new ProbeBackend(UserEepromMASK0701::SIZE));
    constexpr auto TEST_PROPERTY = static_cast<PropertyID>(0xF0); // not in the property tables
    const PropertyDef eepromValue = {TEST_PROPERTY, PDT_GENERIC_02 | PC_POINTER, PPT_USER_EEPROM + 0x10};
    const PropertyDef eepromField = {TEST_PROPERTY, PDT_GENERIC_02 | PC_POINTER, PPT_USER_EEPROM_FIELD + 0x370};
    const PropertyDef constantValue = {TEST_PROPERTY, PDT_GENERIC_02, 0x1234};

    CHECK_THROWS(eepromValue.valuePointer(&bcu));
    CHECK_THROWS(eepromField.valuePointer(&bcu));
    CHECK_NOTHROW(constantValue.valuePointer(&bcu));

    MASK0701 mirrorBcu;
    CHECK(eepromValue.valuePointer(&mirrorBcu) == mirrorBcu.userEeprom->userEepromData + 0x10);
}
#endif

namespace
{
    /** BCU1 that calls the flush of end() and softSystemReset() alone, Bus::end() waits for the bus on the host. */
    class StopBcu1 final : public BCU1
    {
    public:
        using BcuDefault::flushUserMemoryBeforeStop;
    };

    /** BCU1 after begin() with a changed byte in the user EEPROM; the flash is erased before the BCU1 is made. */
    void prepareStop(BCU1& bcu)
    {
        bcu.begin(0x004c, 0x03f2, 0x10);
        bcu.userEeprom->writeUserEeprom();
        REQUIRE(bcu.userEeprom->setUInt8(0x1f0, 0x5a));
        REQUIRE(bcu.userEeprom->isModified());
    }

    /** The changed byte is in the flash. */
    void checkWritten(BCU1& bcu)
    {
        CHECK(iap_fail_countdown == 0);
        CHECK_FALSE(bcu.userEeprom->isModified());
        const UserEepromBCU1 restarted; // reads the flash like a restart
        CHECK(restarted.getUInt8(0x1f0) == 0x5a);
    }
}

TEST_CASE("Before a stop the user EEPROM is written a second time if it fails", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    StopBcu1 bcu;
    prepareStop(bcu);
    iap_fail_countdown = 1; // programming the next page fails once

    SECTION("end()")
    {
        bcu.flushUserMemoryBeforeStop(UsrCallbackType::bcu_end);
        checkWritten(bcu);
    }

    SECTION("softSystemReset()")
    {
        bcu.flushUserMemoryBeforeStop(UsrCallbackType::reset);
        checkWritten(bcu);
    }
}

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
TEST_CASE("Before a stop fatalError() follows if writing the user EEPROM fails twice", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    StopBcu1 bcu;
    prepareStop(bcu);
    const int programs = iap_calls[I_RAM2FLASH];
    iap_fail_all = true;

    CHECK_THROWS(bcu.flushUserMemoryBeforeStop(UsrCallbackType::reset));
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2); // tried twice

    iap_fail_all = false;
    CHECK(bcu.userEeprom->isModified());
}
#endif
