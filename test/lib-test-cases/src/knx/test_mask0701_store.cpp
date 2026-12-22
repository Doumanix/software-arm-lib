/*
 * MASK0701 with the user EEPROM in the power fail safe store (UserEepromStore): change of the backend on an existing
 * device, from the RAM mirror and from UserEepromFlash
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "../fatal_error_throws.h"

#include <iap_emu.h>
#include <sblib/eib/userEepromStore.h>

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

namespace
{
    const EepromPageStore& pageStore(const F& f)
    {
        REQUIRE(F::storeBackend());
        return static_cast<const UserEepromStore*>(f.bcu->userEeprom->backend())->pageStore();
    }

    Data userEepromBytes(const F& f)
    {
        Data bytes(UserEepromMASK0701::SIZE);
        REQUIRE(f.bcu->userEeprom->readBlock(F::USER_EEPROM_FIRST, bytes.data(), UserEepromMASK0701::SIZE));
        return bytes;
    }

    /** A download with parameters, written to the flash with the backend chosen now. */
    void downloadAndFlush(F& f)
    {
        f.downloadTables();
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        flush(f);
        REQUIRE(f.bcu->applicationRunning());
    }

    /** The device runs with the download of @ref downloadAndFlush and the bytes @p before. */
    void checkDownload(F& f, const Data& before)
    {
        REQUIRE(f.bcu->applicationRunning());
        REQUIRE(f.bcu->addrTables->indexOfAddr(F::GROUP_ADDRESS_2) == 2);
        REQUIRE(f.memoryRead(F::MAPPER_START, 2).data == Data{0x11, 0x22});
        REQUIRE(userEepromBytes(f) == before);
    }

    /** A change after the start of the store survives a restart, from the directory of the store. */
    void checkFurtherChange(F& f)
    {
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0xA5});
        flush(f);
        const uint32_t sequence = pageStore(f).sequence();
        f.restart();
        REQUIRE(pageStore(f).startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(pageStore(f).sequence() == sequence);
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x20) == 0xA5);
        REQUIRE(f.bcu->applicationRunning());
    }
} // namespace

TEST_CASE("MASK0701 store: the first start takes the RAM mirror over", "[mask0701][loadstate][storeBackend][no_eeprom_pointer]")
{
    BackendChoice backend("mirror");
    F f;
    downloadAndFlush(f);
    f.restart();
    const Data before = userEepromBytes(f);

    backend.choose("store");
    f.restart();
    REQUIRE(pageStore(f).startKind() == EepromPageStore::StartKind::Migrated);
    REQUIRE(pageStore(f).logicalPages() == 1); // the 3072 bytes in one unit of 4096
    REQUIRE(pageStore(f).sequence() == 1);
    checkDownload(f, before);
    checkFurtherChange(f);
}

TEST_CASE("MASK0701 store: the first start takes the user EEPROM of UserEepromFlash over",
          "[mask0701][loadstate][storeBackend][no_eeprom_pointer]")
{
    // UserEepromFlash keeps the user EEPROM of MASK0701 in the layout of the RAM mirror (one copy of a whole sector,
    // valid marker in the last byte), so the store takes it over like the mirror
    BackendChoice backend("flash");
    F f;
    downloadAndFlush(f);
    f.restart();
    const Data before = userEepromBytes(f);

    backend.choose("store");
    f.restart();
    REQUIRE(pageStore(f).startKind() == EepromPageStore::StartKind::Migrated);
    REQUIRE(pageStore(f).logicalPages() == 1);
    checkDownload(f, before);
    checkFurtherChange(f);
}

TEST_CASE("MASK0701 store: an empty flash starts empty", "[mask0701][loadstate][storeBackend][no_eeprom_pointer]")
{
    BackendChoice backend("store");
    F f;
    REQUIRE(pageStore(f).startKind() == EepromPageStore::StartKind::Empty);
    REQUIRE_FALSE(f.bcu->applicationRunning());
    downloadAndFlush(f);
    f.restart();
    REQUIRE(pageStore(f).startKind() == EepromPageStore::StartKind::Directory);
    REQUIRE(f.bcu->applicationRunning());
    REQUIRE(f.memoryRead(F::MAPPER_START, 2).data == Data{0x11, 0x22});
}

TEST_CASE("MASK0701 store: a Memory_Write in State::Fail is answered as failed", "[mask0701][storeBackend][no_eeprom_pointer]")
{
    BackendChoice backend("store");
    F f;
    flush(f);
    CHECK(memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x20, {0xA5}) == 1);

    iap_fail_all = true;
    CHECK_FALSE(f.bcu->flushUserMemory(UsrCallbackType::flash));
    iap_fail_all = false;
    REQUIRE(pageStore(f).isFailed());
    CHECK(FAILS_HARD_IN_DEBUG(memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x21, {0x5A})) == 0);
    const uint8_t value = 0x5A;
    CHECK_FALSE(f.bcu->writeUserMemory(F::USER_EEPROM_FIRST + 0x21, &value, 1));

    f.restart(); // begin() starts the store again
    REQUIRE_FALSE(pageStore(f).isFailed());
    CHECK(memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x21, {0x5A}) == 1);
}
