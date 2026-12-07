/*
 * Tests of BcuDefault: the step of the backend of the user EEPROM in loop(), the flush of the user memory before a stop
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "probe_backend.h"
#include "../fatal_error_throws.h"
#include <iap_emu.h>
#include <sblib/eib/bcu1.h>
#include <sblib/eib/mask0701.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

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

namespace
{
    /**
     * BCU1 after begin() with a changed byte in the user EEPROM; the flash is erased before the BCU1 is made.
     * The bus is stopped without a flush (BcuBase::stopImmediately()): the host emulates no bus interrupt that brings
     * the bus to IDLE, Bus::end() in BcuBase::end() and BcuBase::softSystemReset() would wait for it forever.
     */
    void prepareStop(BCU1& bcu)
    {
        bcu.begin(0x004c, 0x03f2, 0x10);
        bcu.userEeprom->writeUserEeprom();
        REQUIRE(bcu.userEeprom->setUInt8(0x1f0, 0x5a));
        REQUIRE(bcu.userEeprom->isModified());
        bcu.stopImmediately();
        REQUIRE(bcu.userEeprom->isModified()); // stopImmediately() doesn't flush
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
    BCU1 bcu;
    prepareStop(bcu);
    iap_fail_countdown = 1; // programming the next page fails once

    SECTION("end()")
    {
        bcu.end();
        checkWritten(bcu);
    }

    SECTION("softSystemReset()")
    {
        bcu.softSystemReset();
        checkWritten(bcu);
    }
}

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
TEST_CASE("Before a stop fatalError() follows if writing the user EEPROM fails twice", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    BCU1 bcu;
    prepareStop(bcu);
    const int programs = iap_calls[I_RAM2FLASH];
    iap_fail_all = true;

    CHECK_THROWS(bcu.softSystemReset());
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2); // tried twice

    iap_fail_all = false;
    CHECK(bcu.userEeprom->isModified());
}
#endif
