/*
 * Tests for the user EEPROM (userEeprom.h): modified flag, write delay, write to the flash and the backend
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_user_eeprom.h"
#include "probe_backend.h"

#include <cstdint>
#include <iap_emu.h>
#include <sblib/eib/writeDelay.h>
#include <sblib/timer.h>
#include <stdexcept>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // The user EEPROM of a BCU1 (userEepromBCU1.h): 0x100 - 0x1ff, its RAM mirror takes 256 bytes of the flash
    constexpr uint32_t EepromStart = 0x100;
    constexpr uint32_t EepromSize = 256;
    constexpr uint32_t MirrorFlashSize = 256;

    constexpr uint32_t TestAddress = EepromStart + 0x10; //!< a byte of the user EEPROM without a system field
    constexpr uint8_t TestValue = 0x5A;

    constexpr uint32_t ModifiedAt = 1000; //!< millis() of the first change

    /** Writes the pattern 1, 2, 3, ... into the user EEPROM and clears the modified flag */
    void fillPattern(TestUserEeprom& eeprom)
    {
        for (uint32_t i = 0; i < eeprom.size(); i++)
        {
            REQUIRE(eeprom.setUInt8(eeprom.startAddr() + i, static_cast<uint8_t>(i + 1)));
        }
        eeprom.modified(false);
    }
}

TEST_CASE("UserEeprom marks modified only if a byte changes", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    const uint32_t first = eeprom.startAddr();
    fillPattern(eeprom);

    const std::vector<uint8_t> same = {3, 4, 5};
    CHECK(eeprom.setUInt8(first, 1));
    CHECK(eeprom.setUInt16(first, 0x0102));
    CHECK(eeprom.setUInt32(first, 0x01020304));
    CHECK(eeprom.write(first + 2, same.data(), static_cast<uint32_t>(same.size())));
    CHECK(eeprom.fill(first + 4, 0, 0));
    REQUIRE_FALSE(eeprom.isModified());

    SECTION("setUInt8")
    {
        CHECK(eeprom.setUInt8(first, 2));
        CHECK(eeprom.isModified());
    }
    SECTION("setUInt16 changing the low byte")
    {
        CHECK(eeprom.setUInt16(first, 0x0103));
        CHECK(eeprom.isModified());
    }
    SECTION("setUInt32 changing the last byte")
    {
        CHECK(eeprom.setUInt32(first, 0x01020305));
        CHECK(eeprom.isModified());
    }
    SECTION("write changing one byte")
    {
        const std::vector<uint8_t> different = {3, 4, 6};
        CHECK(eeprom.write(first + 2, different.data(), static_cast<uint32_t>(different.size())));
        CHECK(eeprom.isModified());
    }
    SECTION("fill changing one byte")
    {
        CHECK(eeprom.fill(first + 4, 2, 9));
        eeprom.modified(false);
        CHECK(eeprom.fill(first + 4, 3, 9)); // the third byte differs
        CHECK(eeprom.isModified());
    }
    SECTION("fill with the current content")
    {
        CHECK(eeprom.fill(first + 4, 2, 9));
        eeprom.modified(false);
        CHECK(eeprom.fill(first + 4, 2, 9));
        CHECK_FALSE(eeprom.isModified());
    }
    SECTION("a failed write and a read")
    {
        CHECK_FALSE(eeprom.setUInt8(eeprom.endAddr() + 1, TestValue));
        uint8_t value = 0;
        CHECK(eeprom.read(TestAddress, &value, 1));
        CHECK_FALSE(eeprom.isModified());
    }
}

namespace
{
    constexpr uint8_t Untouched = 0xEE; //!< every byte of a buffer before an access

    /** Read, write and fill over the limits of @p eeprom fail and change nothing */
    void checkAccessOverTheLimits(TestUserEeprom& eeprom)
    {
        const uint32_t first = eeprom.startAddr();
        const uint32_t last = eeprom.endAddr();
        REQUIRE(eeprom.setUInt8(first, TestValue));
        REQUIRE(eeprom.setUInt8(last, TestValue));
        eeprom.modified(false);
        const std::vector<uint8_t> source(4, 0x11);
        std::vector<uint8_t> buffer(4, Untouched);

        CHECK_FALSE(eeprom.read(last - 1, buffer.data(), 4));
        CHECK_FALSE(eeprom.write(last - 1, source.data(), 4));
        CHECK_FALSE(eeprom.fill(last, 2, 0x11));
        CHECK_FALSE(eeprom.read(first - 1, buffer.data(), 2));
        CHECK_FALSE(eeprom.write(first - 1, source.data(), 2));
        CHECK_FALSE(eeprom.read(UINT32_MAX, buffer.data(), 2));
        CHECK_FALSE(eeprom.write(UINT32_MAX, source.data(), 2));
        CHECK(eeprom.read(last + 1, buffer.data(), 0));

        CHECK(buffer == std::vector<uint8_t>(4, Untouched));
        CHECK_FALSE(eeprom.isModified());
        CHECK(eeprom.getUInt8(first) == TestValue);
        CHECK(eeprom.getUInt8(last - 1) == 0);
        CHECK(eeprom.getUInt8(last) == TestValue);
    }
}

TEST_CASE("UserEeprom read, write and fill over its limits change nothing", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);

    SECTION("RAM mirror")
    {
        TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
        checkAccessOverTheLimits(eeprom);
    }
    SECTION("backend")
    {
        ProbeBackend backend(EepromSize);
        TestUserEeprom eeprom(EepromStart, EepromSize, &backend);
        checkAccessOverTheLimits(eeprom);
    }
}

TEST_CASE("UserEeprom keeps a written block over a restart", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);
    const std::vector<uint8_t> bytes = {0x12, 0x34, 0x56, 0x78};
    const uint32_t address = TestAddress + 1; // odd on purpose, write() has no alignment restriction
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    REQUIRE(eeprom.write(address, bytes.data(), static_cast<uint32_t>(bytes.size())));
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());

    TestUserEeprom restarted(EepromStart, EepromSize, MirrorFlashSize); // reads the valid page of the flash
    std::vector<uint8_t> buffer(bytes.size());
    REQUIRE(restarted.read(address, buffer.data(), static_cast<uint32_t>(buffer.size())));
    CHECK(buffer == bytes);
}

TEST_CASE("UserEeprom reads the last copy of a flash sector that is only partly written", "[userEeprom]")
{
    // every write of the RAM mirror takes the next erased page of the sector (UserEeprom::writeMirror)
    constexpr uint8_t WrittenCopies = 3;
    IAP_Init_Flash(0xFF);
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    REQUIRE(WrittenCopies < eeprom.numEepromPages()); // erased pages stay behind the copies
    for (uint8_t value = 1; value <= WrittenCopies; value++)
    {
        REQUIRE(eeprom.setUInt8(TestAddress, value));
        REQUIRE(eeprom.writeUserEeprom());
    }

    TestUserEeprom restarted(EepromStart, EepromSize, MirrorFlashSize); // reads the valid page of the flash
    CHECK(restarted.getUInt8(TestAddress) == WrittenCopies);
}

TEST_CASE("UserEeprom write delay starts with a change", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    setMillis(ModifiedAt);
    CHECK_FALSE(eeprom.writeDelayElapsed());
    setMillis(ModifiedAt + 2 * WriteDelay::DELAY_MS);
    CHECK_FALSE(eeprom.writeDelayElapsed()); // nothing to write

    REQUIRE(eeprom.setUInt8(TestAddress, TestValue));
    setMillis(ModifiedAt + 3 * WriteDelay::DELAY_MS);
    CHECK_FALSE(eeprom.writeDelayElapsed());
    setMillis(ModifiedAt + 3 * WriteDelay::DELAY_MS + 1);
    CHECK(eeprom.writeDelayElapsed());
}

TEST_CASE("UserEeprom write delay starts again with every change", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    setMillis(ModifiedAt);
    REQUIRE(eeprom.setUInt8(TestAddress, TestValue));
    const uint32_t secondChange = ModifiedAt + WriteDelay::DELAY_MS - 1;
    setMillis(secondChange);
    REQUIRE(eeprom.setUInt8(TestAddress, static_cast<uint8_t>(TestValue + 1)));

    setMillis(ModifiedAt + WriteDelay::DELAY_MS + 1);
    CHECK_FALSE(eeprom.writeDelayElapsed());
    setMillis(secondChange + WriteDelay::DELAY_MS);
    CHECK_FALSE(eeprom.writeDelayElapsed());
    setMillis(secondChange + WriteDelay::DELAY_MS + 1);
    CHECK(eeprom.writeDelayElapsed());
}

TEST_CASE("UserEeprom writes the flash at once without waiting for the write delay", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);
    TestUserEeprom eeprom(EepromStart, EepromSize, MirrorFlashSize);
    setMillis(ModifiedAt);
    REQUIRE(eeprom.setUInt8(TestAddress, TestValue));
    REQUIRE_FALSE(eeprom.writeDelayElapsed());

    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    setMillis(ModifiedAt + WriteDelay::DELAY_MS + 1);
    CHECK_FALSE(eeprom.writeDelayElapsed()); // nothing left to write

    TestUserEeprom restarted(EepromStart, EepromSize, MirrorFlashSize);
    CHECK(restarted.getUInt8(TestAddress) == TestValue);
}

TEST_CASE("A user EEPROM with a backend doesn't read the flash sector of the RAM mirror", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xFF);
    TestUserEeprom mirror(EepromStart, EepromSize, MirrorFlashSize);
    REQUIRE(mirror.setUInt8(TestAddress, TestValue));
    REQUIRE(mirror.writeUserEeprom());

    ProbeBackend backend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, &backend);
    CHECK(eeprom.getUInt8(TestAddress) == 0); // the content of the backend, not the page in the flash
    CHECK_FALSE(eeprom.isModified());
}

TEST_CASE("A failed flash write of the RAM mirror keeps the user EEPROM modified", "[userEeprom]")
{
    IAP_Init_Flash(0xFF);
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

TEST_CASE("UserEeprom with a backend of the wrong size or without a backend calls fatalError()",
          "[userEeprom][backend]")
{
    // UserEeprom::UserEeprom(start, size, backend), userEeprom.cpp
    SECTION("backend smaller than the user EEPROM")
    {
        ProbeBackend backend(EepromSize - 1);
        CHECK_THROWS_AS(TestUserEeprom(EepromStart, EepromSize, &backend), std::logic_error);
    }
    SECTION("backend larger than the user EEPROM")
    {
        ProbeBackend backend(EepromSize + 1);
        CHECK_THROWS_AS(TestUserEeprom(EepromStart, EepromSize, &backend), std::logic_error);
    }
    SECTION("no backend")
    {
        CHECK_THROWS_AS(TestUserEeprom(EepromStart, EepromSize, nullptr), std::logic_error);
    }
    SECTION("backend of the same size")
    {
        ProbeBackend backend(EepromSize);
        CHECK_NOTHROW(TestUserEeprom(EepromStart, EepromSize, &backend));
    }
}

TEST_CASE("UserEeprom calls fatalError() for a field behind its end", "[userEeprom]")
{
    // UserEeprom::field8(), userEeprom.cpp; the version is at offset 7 of the BCU1 layout (userEepromBCU1.h)
    constexpr uint32_t SmallSize = 4;
    IAP_Init_Flash(0xFF);
    TestUserEeprom eeprom(EepromStart, SmallSize, SmallSize);
    CHECK(eeprom.optionReg() == 0);
    CHECK_THROWS_AS(eeprom.version(), std::logic_error);
}

TEST_CASE("UserEeprom with a backend calls fatalError() for a direct access", "[userEeprom][backend]")
{
    // UserEeprom::operator[], userEeprom.cpp: with a backend there is no RAM mirror to point into
    ProbeBackend backend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, &backend);
    const UserEeprom& constEeprom = eeprom;
    CHECK_THROWS_AS(eeprom[TestAddress], std::logic_error);
    CHECK_THROWS_AS(constEeprom[TestAddress], std::logic_error);
    CHECK(eeprom.setUInt8(TestAddress, TestValue));
    CHECK(eeprom.getUInt8(TestAddress) == TestValue);
}

TEST_CASE("UserEeprom writes nothing into a failed backend", "[userEeprom][backend]")
{
    ProbeBackend backend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, &backend);
    backend.fail();

    CHECK_FALSE(eeprom.setUInt8(TestAddress, TestValue));
    CHECK(eeprom.getUInt8(TestAddress) == 0); // the content of the backend
    CHECK_FALSE(eeprom.isModified());
}

TEST_CASE("UserEeprom keeps a held flush held after a change while the backend failed", "[userEeprom][backend]")
{
    ProbeBackend backend(EepromSize);
    TestUserEeprom eeprom(EepromStart, EepromSize, &backend);
    eeprom.holdFlush();

    SECTION("failed backend")
    {
        backend.fail();
        eeprom.modified(true);
        CHECK(eeprom.flushHeld());
    }
    SECTION("working backend")
    {
        eeprom.modified(true);
        CHECK_FALSE(eeprom.flushHeld());
    }
}
