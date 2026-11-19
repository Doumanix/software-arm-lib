/*
 * Tests for the interface of the user EEPROM backends (userEepromBackend.h): flush errors, busy and loop()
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
#include <sblib/eib/userEepromBCU1.h>
#include <sblib/eib/userEepromMirror.h>
#include <sblib/timer.h>
#include <cstring>

namespace
{
    /** RAM only backend, its flush can fail, busy() and loop() are observable. */
    class ProbeBackend final : public UserEepromBackend
    {
    public:
        explicit ProbeBackend(const uint32_t size) : UserEepromBackend(size, new uint8_t[size]()) {}

        void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
        {
            memcpy(buffer, mirror() + offset, length);
        }

        bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
        {
            if (memcmp(mirror() + offset, buffer, length) == 0)
            {
                return false;
            }
            memcpy(mirror() + offset, buffer, length);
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
    };

    /** BCU1 user EEPROM on a @ref ProbeBackend. */
    class ProbeEepromBCU1 final : public UserEepromBCU1
    {
    public:
        explicit ProbeEepromBCU1(ProbeBackend* backend) : UserEepromBCU1(0x100, 256, backend) {}
    };

    /** BCU1 with a @ref ProbeEepromBCU1. */
    class ProbeBcu1 final : public BCU1
    {
    public:
        explicit ProbeBcu1(ProbeBackend* backend) :
            ProbeBcu1(new ProbeEepromBCU1(backend))
        {}

    private:
        explicit ProbeBcu1(UserEepromBCU1* eeprom) :
            BCU1(new UserRamBCU1(), eeprom, new ComObjectsBCU1(this), new AddrTablesBCU1(eeprom))
        {}
    };
}

TEST_CASE("A failed flush of the backend keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(256);
    TestUserEeprom eeprom(0x100, 256, backend);
    eeprom.modified(true);

    backend->failFlush = true;
    CHECK_FALSE(eeprom.writeUserEeprom());
    CHECK(eeprom.isModified());

    backend->failFlush = false;
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    CHECK(backend->flushes == 2);

    CHECK(eeprom.writeUserEeprom()); // nothing to write
    CHECK(backend->flushes == 2);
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

TEST_CASE("The RAM mirror reports a failed flash write", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    UserEepromMirror mirror(256, 256);
    const uint8_t value = 0x5a;
    REQUIRE(mirror.write(0x10, &value, 1));

    SECTION("erasing the sector fails")
    {
        iap_fail_countdown = 1; // the first write erases the sector
        CHECK_FALSE(mirror.flush());
        CHECK(mirror.findValidPage() == nullptr);
    }

    SECTION("programming fails")
    {
        iap_fail_countdown = 2; // erasing the sector works, programming the first chunk fails
        CHECK_FALSE(mirror.flush());
    }

    REQUIRE(iap_fail_countdown == 0);
    CHECK(mirror.flush());
    uint8_t* page = mirror.findValidPage();
    REQUIRE(page != nullptr);
    CHECK(page[0x10] == value);
}

TEST_CASE("BcuDefault::loop() repeats a failed flush of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(256);
    ProbeBcu1 bcu(backend);
    bcu.begin(0x004c, 0x03f2, 0x10);

    const int loops = backend->loops;
    bcu.loop();
    CHECK(backend->loops == loops + 1);

    setMillis(1000);
    bcu.userEeprom->modified(true);
    setMillis(1051); // writeDelayElapsed()
    backend->failFlush = true;
    bcu.loop();
    CHECK(backend->flushes == 1);
    CHECK(bcu.userEeprom->isModified());

    bcu.loop();
    CHECK(backend->flushes == 2);
    CHECK(bcu.userEeprom->isModified());

    backend->failFlush = false;
    bcu.loop();
    CHECK(backend->flushes == 3);
    CHECK_FALSE(bcu.userEeprom->isModified());

    bcu.loop();
    CHECK(backend->flushes == 3);
}
