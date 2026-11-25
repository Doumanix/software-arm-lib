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

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "test_user_eeprom.h"
#include <iap_emu.h>
#include <protocol.h> // grants access to private and protected members of the bcu classes
#include <sblib/eib/bcu1.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userEepromBackend.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/timer.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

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

    setMillis(1051 + BcuDefault::FLUSH_RETRY_MS - 1);
    bcu.loop(); // waits
    CHECK(iap_calls[I_RAM2FLASH] == programs + 1);

    setMillis(1051 + BcuDefault::FLUSH_RETRY_MS);
    bcu.loop();
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2);
    CHECK_FALSE(bcu.userEeprom->isModified());

    bcu.loop();
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2);
}

namespace
{
    /** Times of the flushes of @p backend, while loop() runs every 10 ms until @p end. */
    std::vector<uint32_t> flushTimes(BcuDefault& bcu, const ProbeBackend& backend, const uint32_t end)
    {
        std::vector<uint32_t> times;
        while (millis() < end)
        {
            const int flushes = backend.flushes;
            bcu.loop();
            if (backend.flushes != flushes)
            {
                times.push_back(millis());
            }
            setMillis(millis() + 10);
        }
        return times;
    }

    /** Differences between the times */
    std::vector<uint32_t> waits(const std::vector<uint32_t>& times)
    {
        std::vector<uint32_t> result;
        for (size_t i = 1; i < times.size(); i++)
        {
            result.push_back(times[i] - times[i - 1]);
        }
        return result;
    }

    constexpr uint32_t EXTENSION_START = 0x6000;
}

TEST_CASE("BcuDefault::loop() waits longer after every failed flush, up to 64 s", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(UserEepromMASK0701::SIZE);
    MASK0701 bcu(backend);
    bcu.begin(0x004c, 0x03f2, 0x10);
    REQUIRE(bcu.flushUserMemory(UsrCallbackType::flash)); // begin() changed the user EEPROM
    setMillis(10000);

    backend->failFlush = true;
    REQUIRE(bcu.userEeprom->setUInt8(0x4000, 0x5a));
    std::vector<uint32_t> times = flushTimes(bcu, *backend, 80000);
    REQUIRE(times.size() == 7);
    CHECK(times[0] == 10060); // the write delay of 50 ms elapsed
    CHECK(waits(times) == std::vector<uint32_t> {1000, 2000, 4000, 8000, 16000, 32000});
    CHECK(bcu.userEeprom->isModified());

    SECTION("a success resets the wait")
    {
        backend->failFlush = false;
        times = flushTimes(bcu, *backend, 200000);
        CHECK(times == std::vector<uint32_t> {73060 + 64000});
        CHECK_FALSE(bcu.userEeprom->isModified());

        backend->failFlush = true;
        REQUIRE(bcu.userEeprom->setUInt8(0x4000, 0xa5));
        times = flushTimes(bcu, *backend, 204000);
        CHECK(times == std::vector<uint32_t> {200060, 201060, 203060});
    }

    SECTION("after 8 failures in a row no attempt until a change, the change stays in RAM")
    {
        times = flushTimes(bcu, *backend, 680000); // 10 minutes
        CHECK(times == std::vector<uint32_t> {137060});
        CHECK(bcu.flushGivenUp());
        CHECK(bcu.userEeprom->flushHeld());
        CHECK(bcu.userEeprom->isModified());
        CHECK(bcu.userEeprom->getUInt8(0x4000) == 0x5a);

        REQUIRE(bcu.userEeprom->setUInt8(0x4000, 0x5a)); // unchanged
        times = flushTimes(bcu, *backend, 690000);
        CHECK(times.empty());

        REQUIRE(bcu.userEeprom->setUInt8(0x4001, 0x11)); // a change starts a new series
        times = flushTimes(bcu, *backend, 694000);
        CHECK(times == std::vector<uint32_t> {690060, 691060, 693060});
        CHECK_FALSE(bcu.flushGivenUp());
    }

    SECTION("a change marked with modified(true) starts a new series")
    {
        times = flushTimes(bcu, *backend, 680000);
        REQUIRE(bcu.flushGivenUp());
        bcu.userEeprom->modified(true); // a Memory_Write doesn't get here any more, it is rejected
        times = flushTimes(bcu, *backend, 682000);
        CHECK(times == std::vector<uint32_t> {680060, 681060});
    }

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
    SECTION("before a stop it still tries twice, then fatalError()")
    {
        times = flushTimes(bcu, *backend, 680000);
        REQUIRE(bcu.flushGivenUp());
        const int flushes = backend->flushes;
        CHECK_THROWS(bcu.flushUserMemoryBeforeStop(UsrCallbackType::reset));
        CHECK(backend->flushes == flushes + 2);
    }
#endif
}

TEST_CASE("After a restart BcuDefault::loop() tries a failing flush again", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(UserEepromMASK0701::SIZE);
    backend->failFlush = true;
    setMillis(10000);
    {
        MASK0701 bcu(backend);
        bcu.begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu.userEeprom->setUInt8(0x4000, 0x5a));
        const std::vector<uint32_t> times = flushTimes(bcu, *backend, 680000);
        CHECK(times.size() == BcuDefault::FLUSH_ATTEMPTS);
        REQUIRE(bcu.flushGivenUp());
    }

    MASK0701 restarted(backend); // the state of the attempts is in RAM
    restarted.begin(0x004c, 0x03f2, 0x10);
    CHECK_FALSE(restarted.flushGivenUp());
    REQUIRE(restarted.userEeprom->setUInt8(0x4000, 0x77));
    const std::vector<uint32_t> times = flushTimes(restarted, *backend, 682000);
    CHECK(times == std::vector<uint32_t> {680060, 681060});
}

TEST_CASE("The extension of the user memory shares the wait after a failed flush", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(UserEepromMASK0701::SIZE);
    auto* extensionBackend = new ProbeBackend(256);
    auto* extension = new UserMemoryExtension(EXTENSION_START, 256, extensionBackend);
    MASK0701 bcu(backend);
    bcu.begin(0x004c, 0x03f2, 0x10);
    bcu.setUserMemoryExtension(extension);
    REQUIRE(bcu.flushUserMemory(UsrCallbackType::flash));
    setMillis(10000);

    SECTION("a change of the extension alone")
    {
        extensionBackend->failFlush = true;
        REQUIRE(extension->setUInt8(EXTENSION_START, 0x5a));
        const std::vector<uint32_t> times = flushTimes(bcu, *extensionBackend, 50000);
        CHECK(waits(times) == std::vector<uint32_t> {1000, 2000, 4000, 8000, 16000});
        CHECK(backend->flushes == 1); // the user EEPROM waits for the extension, it wasn't flushed
        CHECK_FALSE(bcu.userEeprom->isModified());
    }

    SECTION("a failure of the extension delays the flush of a later change of the user EEPROM")
    {
        extensionBackend->failFlush = true;
        REQUIRE(extension->setUInt8(EXTENSION_START, 0x5a));
        std::vector<uint32_t> times = flushTimes(bcu, *extensionBackend, 10100);
        REQUIRE(times == std::vector<uint32_t> {10060});

        extensionBackend->failFlush = false;
        REQUIRE(bcu.userEeprom->setUInt8(0x4000, 0x5a)); // its write delay ends at 10150
        times = flushTimes(bcu, *backend, 12000);
        CHECK(times == std::vector<uint32_t> {11060});
        CHECK_FALSE(bcu.userEeprom->isModified());
        CHECK_FALSE(extension->isModified());
    }

    SECTION("after giving up, a change of the extension starts a new series, also with an unwritten user EEPROM")
    {
        extensionBackend->failFlush = true;
        REQUIRE(extension->setUInt8(EXTENSION_START, 0x5a));
        REQUIRE(bcu.userEeprom->setUInt8(0x4000, 0x5a));
        std::vector<uint32_t> times = flushTimes(bcu, *extensionBackend, 680000);
        CHECK(times.size() == BcuDefault::FLUSH_ATTEMPTS);
        REQUIRE(bcu.flushGivenUp());
        CHECK(extension->flushHeld());
        CHECK(bcu.userEeprom->flushHeld()); // it waits for the extension, it wasn't written

        REQUIRE(extension->setUInt8(EXTENSION_START, 0x5a)); // unchanged
        times = flushTimes(bcu, *extensionBackend, 690000);
        CHECK(times.empty());

        REQUIRE(extension->setUInt8(EXTENSION_START + 1, 0x11));
        CHECK_FALSE(extension->flushHeld());
        times = flushTimes(bcu, *extensionBackend, 694000);
        CHECK(times == std::vector<uint32_t> {690060, 691060, 693060});

        extensionBackend->failFlush = false;
        times = flushTimes(bcu, *backend, 698000);
        CHECK(times == std::vector<uint32_t> {697060}); // the next attempt writes both
        CHECK_FALSE(extension->isModified());
        CHECK_FALSE(bcu.userEeprom->isModified());
    }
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

namespace
{
    /** Runs loop() every 10 ms until millis() reaches @p end */
    void loopUntil(BcuDefault& bcu, const uint32_t end)
    {
        while (millis() < end)
        {
            bcu.loop();
            setMillis(millis() + 10);
        }
    }

    /** Memory_Write of one byte to @p address, without the transport layer */
    bool memoryWrite(BcuDefault& bcu, const int address, uint8_t value)
    {
        return bcu.processApciMemoryWritePDU(address, &value, 1);
    }
}

TEST_CASE("BCU1: after the flush gave up, a Memory_Write to the user EEPROM fails and changes nothing",
          "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    setMillis(1000);
    {
        BCU1 bcu;
        bcu.begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu.userEeprom->backend() == nullptr); // the BCU1 keeps the RAM mirror
        REQUIRE(memoryWrite(bcu, 0x1f0, 0x5a));

        iap_fail_all = true;
        loopUntil(bcu, 1100);
        REQUIRE(bcu.flushFailures == 1);
        CHECK(memoryWrite(bcu, 0x1f1, 0x5b)); // up to 7 failures the write succeeds, a later attempt may work
        loopUntil(bcu, 600000);
        REQUIRE(bcu.flushGivenUp());
        CHECK(bcu.userEeprom->getUInt8(0x1f1) == 0x5b);

        const int calls = iap_calls[I_ERASE] + iap_calls[I_RAM2FLASH];
        CHECK_FALSE(memoryWrite(bcu, 0x1f2, 0x77));
        CHECK(bcu.userEeprom->getUInt8(0x1f2) != 0x77);
        CHECK(bcu.userEeprom->flushHeld());
        CHECK(bcu.flushFailures == BcuDefault::FLUSH_ATTEMPTS);
        loopUntil(bcu, 700000);
        CHECK(iap_calls[I_ERASE] + iap_calls[I_RAM2FLASH] == calls); // no new series
        iap_fail_all = false;
        CHECK_FALSE(memoryWrite(bcu, 0x1f2, 0x77)); // also with a working flash, until a restart
    }

    BCU1 restarted;
    restarted.begin(0x004c, 0x03f2, 0x10);
    CHECK_FALSE(restarted.flushGivenUp());
    CHECK(memoryWrite(restarted, 0x1f2, 0x77));
    loopUntil(restarted, 701000);
    CHECK_FALSE(restarted.userEeprom->isModified());
}

TEST_CASE("MASK0701: after the flush gave up, a Memory_Write to the user EEPROM is answered as failed",
          "[poc][flushGivenUp]")
{
    using F = Mask0701Fixture;
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    mask07xx::flush(f);
    f.bcu->setUsrCallback(&flushes);
    const uint32_t address = F::USER_EEPROM_FIRST + 0x20;
    CHECK(mask07xx::memoryWriteResponseCount(f, address, {0xA5}) == 1);

    const uint32_t start = millis();
    if (F::spiBackend())
    {
        F::spiChip().ignoreWriteEnable = true;
        CHECK(mask07xx::memoryWriteResponseCount(f, address + 1, {0x5A}) == 0); // fails in this write (failed())
        F::spiChip().ignoreWriteEnable = false;
    }
    else
    {
        iap_fail_all = true;
        std::vector<uint32_t> times = mask07xx::loopUntil(f, flushes, start + 1000);
        REQUIRE(times.size() == 1);
        const uint8_t answered = mask07xx::memoryWriteResponseCount(f, address + 1, {0x5A});
        if (F::storeBackend())
        {
            CHECK(answered == 0); // the store failed (failed())
        }
        else
        {
            CHECK(answered == 1); // RAM mirror and UserEepromFlash: a temporary failure stays invisible
        }
    }
    std::vector<uint32_t> times = mask07xx::loopUntil(f, flushes, start + 600000);
    REQUIRE(f.bcu->flushGivenUp());

    const uint8_t before = f.bcu->userEeprom->getUInt8(address + 2);
    const bool modified = f.bcu->userEeprom->isModified();
    CHECK(mask07xx::memoryWriteResponseCount(f, address + 2, {static_cast<uint8_t>(before ^ 0xFF)}) == 0);
    CHECK(f.bcu->userEeprom->getUInt8(address + 2) == before);
    CHECK(f.bcu->userEeprom->isModified() == modified);

    // starts in the user EEPROM and ends behind it: the part in the user EEPROM is rejected as well
    const uint32_t last = f.bcu->userEeprom->endAddr();
    const uint8_t lastBytes[2] = {f.bcu->userEeprom->getUInt8(last - 1), f.bcu->userEeprom->getUInt8(last)};
    CHECK(mask07xx::memoryWriteResponseCount(
                  f, last - 1, {static_cast<uint8_t>(lastBytes[0] ^ 0xFF), static_cast<uint8_t>(lastBytes[1] ^ 0xFF),
                                0x11, 0x22}) == 0);
    CHECK(f.bcu->userEeprom->getUInt8(last - 1) == lastBytes[0]);
    CHECK(f.bcu->userEeprom->getUInt8(last) == lastBytes[1]);
    CHECK(f.bcu->userEeprom->isModified() == modified);
    CHECK(f.bcu->userEeprom->flushHeld());
    CHECK(f.bcu->flushFailures == BcuDefault::FLUSH_ATTEMPTS);
    times = mask07xx::loopUntil(f, flushes, start + 700000);
    CHECK(times.empty()); // no new series
    CHECK(mask07xx::memoryWriteResponseCount(f, F::OBJECT_RAM, {0x42}) == 1); // the user RAM isn't persistent
    iap_fail_all = false;
    f.bcu->setUsrCallback(nullptr);

    f.restart();
    CHECK_FALSE(f.bcu->flushGivenUp());
    CHECK(mask07xx::memoryWriteResponseCount(f, address + 2, {0x33}) == 1);
    mask07xx::flush(f);
    CHECK(F::flashByte(address + 2) == 0x33);
}

TEST_CASE("BCU2: after the flush gave up, a Memory_Write to the extension or the user EEPROM fails",
          "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(UserEepromMASK0701::SIZE);
    auto* extensionBackend = new ProbeBackend(256);
    setMillis(10000);
    {
        MASK0701 bcu(backend);
        bcu.begin(0x004c, 0x03f2, 0x10);
        auto* extension = new UserMemoryExtension(EXTENSION_START, 256, extensionBackend);
        bcu.setUserMemoryExtension(extension);
        REQUIRE(bcu.flushUserMemory(UsrCallbackType::flash));

        SECTION("only the extension failed")
        {
            extensionBackend->failFlush = true;
            REQUIRE(memoryWrite(bcu, EXTENSION_START, 0x5a));
            REQUIRE(memoryWrite(bcu, 0x4000, 0x5a));
            std::vector<uint32_t> times = flushTimes(bcu, *extensionBackend, 10100);
            REQUIRE(times.size() == 1);
            CHECK(memoryWrite(bcu, EXTENSION_START + 1, 0x11)); // up to 7 failures the writes succeed
            CHECK(memoryWrite(bcu, 0x4001, 0x11));
            times = flushTimes(bcu, *extensionBackend, 680000);
            REQUIRE(bcu.flushGivenUp());
            CHECK(backend->flushes == 1); // the user EEPROM waits for the extension, it was never written
        }

        SECTION("only the user EEPROM failed")
        {
            backend->failFlush = true;
            REQUIRE(memoryWrite(bcu, 0x4000, 0x5a));
            const std::vector<uint32_t> times = flushTimes(bcu, *backend, 680000);
            REQUIRE(times.size() == BcuDefault::FLUSH_ATTEMPTS);
            REQUIRE(bcu.flushGivenUp());
        }

        const int flushes = backend->flushes + extensionBackend->flushes;
        CHECK_FALSE(memoryWrite(bcu, EXTENSION_START + 2, 0x22));
        CHECK(extension->getUInt8(EXTENSION_START + 2) != 0x22);
        CHECK_FALSE(memoryWrite(bcu, 0x4002, 0x22));
        CHECK(bcu.userEeprom->getUInt8(0x4002) != 0x22);
        CHECK(bcu.userEeprom->flushHeld());
        CHECK(bcu.flushFailures == BcuDefault::FLUSH_ATTEMPTS);
        CHECK(flushTimes(bcu, *backend, 690000).empty()); // no new series
        CHECK(backend->flushes + extensionBackend->flushes == flushes);
    }

    backend->failFlush = false;
    extensionBackend->failFlush = false;
    MASK0701 restarted(backend); // the state of the attempts is in RAM
    restarted.begin(0x004c, 0x03f2, 0x10);
    restarted.setUserMemoryExtension(new UserMemoryExtension(EXTENSION_START, 256, extensionBackend));
    CHECK_FALSE(restarted.flushGivenUp());
    CHECK(memoryWrite(restarted, EXTENSION_START + 2, 0x22));
    CHECK(memoryWrite(restarted, 0x4002, 0x22));
    CHECK(flushTimes(restarted, *backend, 691000).size() == 1);
    CHECK_FALSE(restarted.userEeprom->isModified());
    CHECK_FALSE(restarted.userMemoryExtension()->isModified());
}

namespace
{
    /** Ends the failures of the flash also when a REQUIRE ends the test early, the next tests need a working flash */
    struct FlashFailureReset
    {
        ~FlashFailureReset()
        {
            iap_fail_all = false;
            Mask0701Fixture::spiChip().ignoreWriteEnable = false;
        }
    };

    /** Gives up the flush of the user EEPROM of @p f like the Memory_Write test above, starts at millis() */
    void giveUpFlush(Mask0701Fixture& f, mask07xx::FlushTimes& flushes)
    {
        const uint32_t start = millis();
        if (Mask0701Fixture::spiBackend())
        {
            Mask0701Fixture::spiChip().ignoreWriteEnable = true;
            f.bcu->userEeprom->setUInt8(Mask0701Fixture::USER_EEPROM_FIRST + 0x30, 0x5A); // fails (failed())
            Mask0701Fixture::spiChip().ignoreWriteEnable = false;
        }
        else
        {
            iap_fail_all = true;
            f.bcu->userEeprom->setUInt8(Mask0701Fixture::USER_EEPROM_FIRST + 0x30, 0x5A);
        }
        mask07xx::loopUntil(f, flushes, start + 600000);
        REQUIRE(f.bcu->flushGivenUp());
    }

    /** A_PropertyValue_Write like Mask0701Fixture::propertyWrite(), for any BCU2 (one element at start index 1) */
    Mask0701Fixture::ReadResult propertyWrite(BCU2& bcu, const uint8_t objectIdx, const uint8_t propertyId,
                                              const std::vector<uint8_t>& data)
    {
        uint8_t telegram[32] = {};
        uint8_t sendBuffer[32] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[8] = objectIdx;
        telegram[9] = propertyId;
        telegram[10] = 1 << 4;
        telegram[11] = 1;
        REQUIRE(13 + data.size() <= std::min<size_t>(sizeof(telegram), TelegramBufferSize));
        std::copy(data.begin(), data.end(), &telegram[12]);
        std::memcpy(const_cast<uint8_t*>(bcu.bus->telegram), telegram,
                    std::min<size_t>(sizeof(telegram), TelegramBufferSize));
        bcu.bus->telegramLen = static_cast<uint8_t>(13 + data.size());
        REQUIRE(bcu.processApci(APCI_PROPERTY_VALUE_WRITE_PDU, telegram, bcu.bus->telegramLen, sendBuffer));
        bcu.bus->telegramLen = 0;
        const uint8_t dataLength = (sendBuffer[5] & 0x0f) - 5;
        return {static_cast<uint8_t>(sendBuffer[10] >> 4),
                std::vector<uint8_t>(&sendBuffer[12], &sendBuffer[12 + dataLength])};
    }

    /** The stored bytes of the property @p propertyId in the user EEPROM */
    std::vector<uint8_t> eepromValue(BCU2& bcu, const int objectIdx, const PropertyID propertyId)
    {
        const PropertyDef* def = bcu.properties->propertyDef(objectIdx, propertyId);
        REQUIRE(def != nullptr);
        REQUIRE(def->valueMemory(&bcu) == bcu.userEeprom);
        std::vector<uint8_t> value(def->size());
        REQUIRE(def->readValue(&bcu, 0, value.data(), static_cast<uint32_t>(value.size())));
        return value;
    }
}

TEST_CASE("MASK0701: after the flush gave up, a PropertyValue_Write to the user EEPROM is answered as not writable",
          "[poc][flushGivenUp]")
{
    const FlashFailureReset reset;
    using F = Mask0701Fixture;
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    mask07xx::flush(f);
    f.bcu->setUsrCallback(&flushes);
    CHECK(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x12, 0x34}).count == 1);
    CHECK(eepromValue(*f.bcu, OT_DEVICE, PID_SERVICE_CONTROL) == std::vector<uint8_t>{0x34, 0x12});

    if (!F::spiBackend() && !F::storeBackend())
    {
        iap_fail_all = true;
        const uint32_t start = millis();
        REQUIRE(mask07xx::loopUntil(f, flushes, start + 1000).size() == 1);
        REQUIRE(f.bcu->flushFailures == 1);
        // RAM mirror and UserEepromFlash: a temporary failure stays invisible
        CHECK(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x23, 0x45}).count == 1);
        CHECK(eepromValue(*f.bcu, OT_DEVICE, PID_SERVICE_CONTROL) == std::vector<uint8_t>{0x45, 0x23});
    }
    giveUpFlush(f, flushes);

    const std::vector<uint8_t> before = eepromValue(*f.bcu, OT_DEVICE, PID_SERVICE_CONTROL);
    const bool modified = f.bcu->userEeprom->isModified();
    CHECK(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x56, 0x78}).count == 0);
    CHECK(eepromValue(*f.bcu, OT_DEVICE, PID_SERVICE_CONTROL) == before);
    CHECK(f.bcu->userEeprom->isModified() == modified);
    CHECK(f.bcu->userEeprom->flushHeld());
    CHECK(f.bcu->flushFailures == BcuDefault::FLUSH_ATTEMPTS);
    CHECK(mask07xx::loopUntil(f, flushes, millis() + 100000).empty()); // no new series

    // a property in the user RAM stays writable
    const std::vector<uint8_t> custom = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const F::ReadResult ram = f.propertyWrite(OT_APPLICATION, PID_ABB_CUSTOM, custom);
    CHECK(ram.count == 1);
    CHECK(ram.data == custom);
    CHECK(f.propertyRead(OT_APPLICATION, PID_ABB_CUSTOM).data == custom);
    CHECK(f.bcu->userEeprom->isModified() == modified);
    iap_fail_all = false;
    f.bcu->setUsrCallback(nullptr);

    f.restart();
    CHECK_FALSE(f.bcu->flushGivenUp());
    CHECK(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x56, 0x78}).count == 1);
    mask07xx::flush(f);
    f.restart();
    CHECK(eepromValue(*f.bcu, OT_DEVICE, PID_SERVICE_CONTROL) == std::vector<uint8_t>{0x78, 0x56});
}

TEST_CASE("SYSTEM B: after the flush gave up, a PropertyValue_Write to the user EEPROM is answered as not writable",
          "[userEeprom][backend]")
{
    const FlashFailureReset reset;
    IAP_Init_Flash(0xff);
    setMillis(1000);
    {
        SYSTEMB bcu;
        bcu.begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu.userEeprom->backend() == nullptr); // System B keeps the RAM mirror
        CHECK(propertyWrite(bcu, OT_DEVICE, PID_SERVICE_CONTROL, {0x12, 0x34}).count == 1);

        iap_fail_all = true;
        loopUntil(bcu, 1100);
        REQUIRE(bcu.flushFailures == 1);
        CHECK(propertyWrite(bcu, OT_DEVICE, PID_SERVICE_CONTROL, {0x23, 0x45}).count == 1); // a temporary failure
        loopUntil(bcu, 600000);
        REQUIRE(bcu.flushGivenUp());
        CHECK(eepromValue(bcu, OT_DEVICE, PID_SERVICE_CONTROL) == std::vector<uint8_t>{0x45, 0x23});

        const int calls = iap_calls[I_ERASE] + iap_calls[I_RAM2FLASH];
        CHECK(propertyWrite(bcu, OT_DEVICE, PID_SERVICE_CONTROL, {0x56, 0x78}).count == 0);
        // a converted property of the device object takes another way to the user EEPROM
        const std::vector<uint8_t> retry = eepromValue(bcu, OT_DEVICE, PID_MAX_RETRY_COUNT);
        CHECK(propertyWrite(bcu, OT_DEVICE, PID_MAX_RETRY_COUNT, {static_cast<uint8_t>(retry[0] ^ 0x11)}).count == 0);
        CHECK(eepromValue(bcu, OT_DEVICE, PID_MAX_RETRY_COUNT) == retry);
        CHECK(eepromValue(bcu, OT_DEVICE, PID_SERVICE_CONTROL) == std::vector<uint8_t>{0x45, 0x23});
        CHECK(bcu.userEeprom->flushHeld());
        CHECK(bcu.flushFailures == BcuDefault::FLUSH_ATTEMPTS);
        loopUntil(bcu, 700000);
        CHECK(iap_calls[I_ERASE] + iap_calls[I_RAM2FLASH] == calls); // no new series

        // the device control is a shadow byte in the RAM
        const uint8_t control = bcu.userRam->deviceControl() ^ DEVCTRL_OWN_ADDRESS_IN_USE;
        CHECK(propertyWrite(bcu, OT_DEVICE, PID_DEVICE_CONTROL, {control}).count == 1);
        CHECK(bcu.userRam->deviceControl() == control);
        CHECK(bcu.userEeprom->flushHeld());
        iap_fail_all = false;
    }

    SYSTEMB restarted;
    restarted.begin(0x004c, 0x03f2, 0x10);
    CHECK_FALSE(restarted.flushGivenUp());
    CHECK(propertyWrite(restarted, OT_DEVICE, PID_SERVICE_CONTROL, {0x56, 0x78}).count == 1);
    loopUntil(restarted, 701000);
    CHECK_FALSE(restarted.userEeprom->isModified());
}

namespace
{
    /** A_PropertyValue_Read of one element at start index 1, for any BCU2: the data of the response */
    std::vector<uint8_t> propertyRead(BCU2& bcu, const uint8_t objectIdx, const uint8_t propertyId)
    {
        uint8_t telegram[32] = {};
        uint8_t sendBuffer[32] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[8] = objectIdx;
        telegram[9] = propertyId;
        telegram[10] = 1 << 4;
        telegram[11] = 1;
        REQUIRE(bcu.processApci(APCI_PROPERTY_VALUE_READ_PDU, telegram, 12, sendBuffer));
        const uint8_t dataLength = (sendBuffer[5] & 0x0f) - 5;
        return std::vector<uint8_t>(&sendBuffer[12], &sendBuffer[12 + dataLength]);
    }

    /** Load state in the response to a load event (DMP_LoadStateMachineWrite_RCo_IO) */
    int loadEvent(BCU2& bcu, const uint8_t objectIdx, const std::vector<uint8_t>& data)
    {
        const Mask0701Fixture::ReadResult response = propertyWrite(bcu, objectIdx, PID_LOAD_STATE_CONTROL, data);
        REQUIRE(response.count == 1);
        REQUIRE(response.data.size() == 1);
        return response.data[0];
    }

    /** Additional Load Control with the segment control record (AllocAbsTaskSeg) of a table at @p address */
    std::vector<uint8_t> taskSegmentIo(const uint16_t address)
    {
        std::vector<uint8_t> data = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
        data[1] = ST_ALLOC_ABS_TASK_SEG;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 0] = HIGH_BYTE(address);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = lowByte(address);
        return data;
    }

    /** All bytes of the user EEPROM, through the Memory API */
    std::vector<uint8_t> userEepromBytes(const UserEeprom& eeprom)
    {
        std::vector<uint8_t> bytes(eeprom.size());
        REQUIRE(eeprom.read(eeprom.startAddr(), bytes.data(), eeprom.size()));
        return bytes;
    }

    /** Download of the table @p objectIdx at @p table like ETS, every step succeeds */
    void download(BCU2& bcu, const uint8_t objectIdx, const uint16_t table)
    {
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        CHECK(loadEvent(bcu, objectIdx, taskSegmentIo(table)) == LS_LOADING);
        CHECK(memoryWrite(bcu, table, 0x01));
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    }

    /**
     * The download of download() after the flush gave up: every load event is answered with Error, the Memory_Write
     * fails, the user EEPROM and the state of the flush stay unchanged, a read shows the stored load state.
     */
    void checkDownloadRejected(BCU2& bcu, const uint8_t objectIdx, const uint16_t table)
    {
        REQUIRE(bcu.flushGivenUp());
        const std::vector<uint8_t> before = userEepromBytes(*bcu.userEeprom);
        const bool modified = bcu.userEeprom->isModified();
        const uint8_t stored = bcu.userEeprom->loadState(objectIdx);
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_ERROR);
        CHECK(loadEvent(bcu, objectIdx, taskSegmentIo(table ^ 0x0100)) == LS_ERROR);
        CHECK_FALSE(memoryWrite(bcu, table, 0x02));
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_ERROR);
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_UNLOAD)) == LS_ERROR);
        CHECK(propertyRead(bcu, objectIdx, PID_LOAD_STATE_CONTROL) == std::vector<uint8_t>{stored});
        CHECK(userEepromBytes(*bcu.userEeprom) == before);
        CHECK(bcu.userEeprom->isModified() == modified);
        CHECK(bcu.userEeprom->flushHeld());
        CHECK(bcu.flushFailures == BcuDefault::FLUSH_ATTEMPTS);
    }
}

TEST_CASE("MASK0701: after the flush gave up, a load event is answered with Error and changes nothing",
          "[poc][flushGivenUp]")
{
    const FlashFailureReset reset;
    using F = Mask0701Fixture;
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    // on the page of the load states: with UserEepromFlash a change of the page fails while the flash fails
    const auto table = static_cast<uint16_t>(F::USER_EEPROM_FIRST + 0x40);
    download(*f.bcu, OT_ADDR_TABLE, table);
    mask07xx::flush(f);
    f.bcu->setUsrCallback(&flushes);

    if (!F::spiBackend() && !F::storeBackend())
    {
        iap_fail_all = true;
        const uint32_t start = millis();
        f.bcu->userEeprom->setUInt8(F::USER_EEPROM_FIRST + 0x30, 0x5A);
        REQUIRE(mask07xx::loopUntil(f, flushes, start + 1000).size() == 1);
        REQUIRE(f.bcu->flushFailures == 1);
        download(*f.bcu, OT_ADDR_TABLE, table); // RAM mirror and UserEepromFlash: as without a failure
    }
    giveUpFlush(f, flushes);

    checkDownloadRejected(*f.bcu, OT_ADDR_TABLE, table);
    CHECK(mask07xx::loopUntil(f, flushes, millis() + 100000).empty()); // no new series

    // the same through the memory mapped Load State Machine (DMP_LoadStateMachineWrite_RCo_Mem, deprecated)
    const std::vector<uint8_t> before = userEepromBytes(*f.bcu->userEeprom);
    const uint8_t stored = f.bcu->userEeprom->loadState(OT_ADDR_TABLE);
    std::vector<uint8_t> loadControl(DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_LENGTH, 0);
    loadControl[0] = (OT_ADDR_TABLE << 4) | LC_START_LOADING;
    CHECK(mask07xx::memoryWriteResponseCount(f, MASK0701::LOAD_CONTROL_ADDR, loadControl) == 0);
    loadControl[0] = (OT_ADDR_TABLE << 4) | LC_ADDITIONAL_LOAD_CONTROLS;
    loadControl[1] = ST_ALLOC_ABS_TASK_SEG;
    loadControl[DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_PAYLOAD_OFFSET] = 0x41; // table at 0x4100
    CHECK(mask07xx::memoryWriteResponseCount(f, MASK0701::LOAD_CONTROL_ADDR, loadControl) == 0);
    loadControl[0] = (OT_ADDR_TABLE << 4) | LC_UNLOAD;
    CHECK(mask07xx::memoryWriteResponseCount(f, MASK0701::LOAD_CONTROL_ADDR, loadControl) == 0);
    CHECK(f.memoryRead(MASK0701::LOAD_STATE_ADDR + OT_ADDR_TABLE, 1).data == std::vector<uint8_t>{stored});
    CHECK(userEepromBytes(*f.bcu->userEeprom) == before);
    CHECK(f.bcu->userEeprom->flushHeld());
    CHECK(mask07xx::loopUntil(f, flushes, millis() + 100000).empty());
    iap_fail_all = false;
    f.bcu->setUsrCallback(nullptr);

    f.restart();
    CHECK_FALSE(f.bcu->flushGivenUp());
    CHECK(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    download(*f.bcu, OT_ADDR_TABLE, table);
    f.loadControlMem(OT_ADDR_TABLE, LC_UNLOAD);
    CHECK(f.memoryRead(MASK0701::LOAD_STATE_ADDR + OT_ADDR_TABLE, 1).data == std::vector<uint8_t>{LS_UNLOADED});
}

TEST_CASE("BCU2 and SYSTEM B: after the flush gave up, a load event is answered with Error and changes nothing",
          "[userEeprom][backend]")
{
    const FlashFailureReset reset;
    IAP_Init_Flash(0xff);
    setMillis(1000);
    const bool systemB = GENERATE(false, true);
    auto make = [systemB]() -> std::unique_ptr<BCU2> {
        if (systemB)
        {
            return std::make_unique<SYSTEMB>();
        }
        return std::make_unique<BCU2>();
    };
    std::unique_ptr<BCU2> bcu = make();
    bcu->begin(0x004c, 0x03f2, 0x10);
    REQUIRE(bcu->userEeprom->backend() == nullptr); // both keep the RAM mirror
    const auto table = static_cast<uint16_t>(bcu->userEeprom->startAddr() + 0x40);
    download(*bcu, OT_ADDR_TABLE, table);
    REQUIRE(bcu->flushUserMemory(UsrCallbackType::flash));

    iap_fail_all = true;
    REQUIRE(bcu->userEeprom->setUInt8(bcu->userEeprom->startAddr() + 0x30, 0x5A));
    loopUntil(*bcu, 1100);
    REQUIRE(bcu->flushFailures == 1);
    download(*bcu, OT_ADDR_TABLE, table); // a temporary failure stays invisible
    loopUntil(*bcu, 600000);
    const int calls = iap_calls[I_ERASE] + iap_calls[I_RAM2FLASH];
    checkDownloadRejected(*bcu, OT_ADDR_TABLE, table);
    if (systemB)
    {
        CHECK(propertyRead(*bcu, OT_ADDR_TABLE, PID_ERROR_CODE) == std::vector<uint8_t>{0}); // no error code
    }
    loopUntil(*bcu, 700000);
    CHECK(iap_calls[I_ERASE] + iap_calls[I_RAM2FLASH] == calls); // no new series
    iap_fail_all = false;
    bcu.reset(); // the state of the attempts is in RAM

    const std::unique_ptr<BCU2> restarted = make();
    restarted->begin(0x004c, 0x03f2, 0x10);
    CHECK_FALSE(restarted->flushGivenUp());
    CHECK(restarted->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    download(*restarted, OT_ADDR_TABLE, table);
}

TEST_CASE("BCU2 and SYSTEM B read the load states from the RAM mirror, also after a load event and a reset",
          "[userEeprom][loadStateCopy]")
{
    IAP_Init_Flash(0xff);
    const bool systemB = GENERATE(false, true);
    std::unique_ptr<BCU2> bcu;
    if (systemB)
    {
        bcu = std::make_unique<SYSTEMB>();
    }
    else
    {
        bcu = std::make_unique<BCU2>();
    }
    bcu->begin(0x004c, 0x03f2, 0x10);
    REQUIRE(bcu->userEeprom->backend() == nullptr);
    const auto table = static_cast<uint16_t>(bcu->userEeprom->startAddr() + 0x40);
    const uint32_t loadState = bcu->userEeprom->startAddr() + bcu->userEeprom->fieldOffset(0x370) + OT_ADDR_TABLE;

    download(*bcu, OT_ADDR_TABLE, table);
    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)) == LS_UNLOADED);
    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
    CHECK((*bcu->userEeprom)[loadState] == LS_UNLOADED);
    if (systemB)
    {
        download(*bcu, OT_ADDR_TABLE, table);
        static_cast<SYSTEMB*>(bcu.get())->resetToDefaultState(); // the master reset
        CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
        CHECK((*bcu->userEeprom)[loadState] == LS_UNLOADED);
    }
}
