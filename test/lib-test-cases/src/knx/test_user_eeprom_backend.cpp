/*
 * Tests for the flush errors of the user EEPROM and the interface of its backends (userEepromBackend.h)
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <catch.hpp> // If possible, include catch.hpp as last header

#include "test_user_eeprom.h"
#include <iap_emu.h>
#include <sblib/eib/bcu1.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userEepromBackend.h>
#include <sblib/timer.h>
#include <cstring>

namespace
{
    /** RAM only backend, its flush can fail, busy() and loop() are observable. */
    class ProbeBackend final : public UserEepromBackend
    {
    public:
        explicit ProbeBackend(const uint32_t size) : UserEepromBackend(size), bytes(new uint8_t[size]()) {}

        void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
        {
            memcpy(buffer, bytes + offset, length);
        }

        bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
        {
            if (memcmp(bytes + offset, buffer, length) == 0)
            {
                return false;
            }
            memcpy(bytes + offset, buffer, length);
            return true;
        }

        bool flush() override
        {
            flushes++;
            return !failFlush;
        }

        void reload() override {}

        [[nodiscard]] bool busy() const override { return isBusy; }

        void loop() override { loops++; }

        bool failFlush = false; //!< flush() fails
        bool isBusy = false;    //!< returned by busy()
        int flushes = 0;        //!< calls of flush()
        int loops = 0;          //!< calls of loop()

    private:
        uint8_t* const bytes;
    };
}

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

TEST_CASE("BcuDefault::loop() repeats a failed flush of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    BCU1 bcu;
    bcu.begin(0x004c, 0x03f2, 0x10);
    REQUIRE(bcu.userEeprom->backend() == nullptr); // the BCU1 keeps the RAM mirror

    setMillis(1000);
    REQUIRE(bcu.userEeprom->setUInt8(0x1f0, 0x5a));
    setMillis(1051); // writeDelayElapsed()
    const int programs = iap_calls[I_RAM2FLASH];

    iap_fail_countdown = 2; // erasing works, programming fails
    bcu.loop();
    CHECK(iap_fail_countdown == 0);
    CHECK(bcu.userEeprom->isModified());

    bcu.loop();
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2);
    CHECK_FALSE(bcu.userEeprom->isModified());

    bcu.loop();
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2);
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

TEST_CASE("System B keeps the RAM mirror of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    CHECK(eeprom.backend() == nullptr);
    REQUIRE(eeprom.userEepromData != nullptr);
    REQUIRE(eeprom.setUInt8(eeprom.startAddr() + 0x10, 0x5a));
    CHECK(eeprom.userEepromData[0x10] == 0x5a); // the pointer interface of System B works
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
        REQUIRE(bcu.userEeprom->setUInt8(0x1f0, 0x00));
        bcu.userEeprom->readUserEeprom();
        CHECK(bcu.userEeprom->getUInt8(0x1f0) == 0x5a);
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
