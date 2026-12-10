/*
 * Tests of the user EEPROM backend in the power fail safe EepromPageStore (UserEepromStore).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <iap_emu.h>
#include <sblib/eib/userEepromMASK0701.h>
#include <sblib/eib/userEepromStore.h>
#include <sblib/internal/iap.h>

#include <stdexcept>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint32_t Size = UserEepromMASK0701::SIZE; //!< user EEPROM of MASK0701
    constexpr uint32_t CopySize = FLASH_SECTOR_SIZE;    //!< size of a copy of the RAM mirror of MASK0701
    constexpr uint32_t Page = UserEepromStore::PageSize;
    constexpr uint32_t TwoPages = 2 * Page; //!< MASK0701 fills one page of the store, a change of the page needs two

    std::vector<uint8_t> readAll(const UserEepromBackend& backend, const uint32_t size = Size)
    {
        std::vector<uint8_t> bytes(size);
        backend.read(0, bytes.data(), size);
        return bytes;
    }

    bool write(UserEepromBackend& backend, const uint32_t offset, const std::vector<uint8_t>& bytes)
    {
        return backend.write(offset, bytes.data(), static_cast<uint32_t>(bytes.size()));
    }

    uint32_t flashSteps()
    {
        return static_cast<uint32_t>(iap_calls[I_ERASE] + iap_calls[I_ERASE_PAGE] + iap_calls[I_RAM2FLASH]);
    }

    /** Counts the calls and the flash steps inside a pause, like BcuDefault pausing the bus */
    class CountingGuard final : public FlashGuard
    {
    public:
        void pauseForFlash() override
        {
            REQUIRE_FALSE(paused);
            paused = true;
            pauses++;
            start = flashSteps();
        }

        void resumeAfterFlash() override
        {
            REQUIRE(paused);
            paused = false;
            stepsInPauses += flashSteps() - start;
        }

        uint32_t pauses = 0;
        uint32_t stepsInPauses = 0;
        bool paused = false;

    private:
        uint32_t start = 0;
    };
} // namespace

TEST_CASE("User EEPROM in the power fail safe page store", "[userEeprom][storeBackend]")
{
    IAP_Init_Flash(0xff);
    iap_fail_all = false;
    iap_fail_countdown = 0;
    CountingGuard guard;
    UserEepromStore backend(Size, CopySize);
    UserEepromStore* store = &backend;
    store->setFlashGuard(&guard);
    store->begin();

    SECTION("not readable in an interrupt, an empty flash reads as zeros")
    {
        REQUIRE_FALSE(store->readableInInterrupt());
        REQUIRE(store->size() == Size);
        REQUIRE(store->pageStore().startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(readAll(*store) == std::vector<uint8_t>(Size, 0));
        REQUIRE_FALSE(store->busy());
    }

    SECTION("write reports a change, flush makes it persistent")
    {
        const uint32_t steps = flashSteps();
        REQUIRE(write(*store, 10, {1, 2, 3}));
        REQUIRE_FALSE(write(*store, 10, {1, 2, 3}));
        REQUIRE(flashSteps() == steps); // nothing before flush, the change stays in the RAM page
        REQUIRE(store->flush());
        REQUIRE(flashSteps() == steps + 4); // erase and program the data unit and the directory
        REQUIRE(guard.pauses == 0);         // the caller of flush() pauses the bus

        UserEepromStore restartedBackend(Size, CopySize);
        UserEepromStore* restarted = &restartedBackend;
        restarted->begin();
        std::vector<uint8_t> expected(Size, 0);
        expected[10] = 1;
        expected[11] = 2;
        expected[12] = 3;
        REQUIRE(readAll(*restarted) == expected);
        REQUIRE(restarted->pageStore().startKind() == EepromPageStore::StartKind::Directory);
    }

    SECTION("a change of the page commits the RAM page with the bus paused")
    {
        UserEepromStore twoPages(TwoPages, 0);
        store = &twoPages;
        store->setFlashGuard(&guard);
        store->begin();
        REQUIRE(write(*store, 0, {0x11}));
        REQUIRE(write(*store, 1, {0x22})); // same page
        REQUIRE(guard.pauses == 0);

        // across a page border: the first part goes to the page in RAM, the second part needs a commit
        REQUIRE(write(*store, Page - 1, {0x44, 0x55}));
        REQUIRE(guard.pauses == 1);
        REQUIRE(guard.stepsInPauses == 4);
        REQUIRE_FALSE(guard.paused);
        REQUIRE(store->pageStore().sequence() == 1);
        REQUIRE(store->pageStore().bufferedPage() == 1);

        REQUIRE(write(*store, 0, {0x33})); // other page
        REQUIRE(guard.pauses == 2);
        REQUIRE(guard.stepsInPauses == 8);
        REQUIRE(store->pageStore().sequence() == 2);

        // a page without changes needs no commit when the next one is loaded
        REQUIRE(store->flush());
        REQUIRE_FALSE(write(*store, Page, {0x55}));
        REQUIRE(guard.pauses == 2);

        UserEepromStore restartedBackend(TwoPages, 0);
        UserEepromStore* restarted = &restartedBackend;
        restarted->begin();
        REQUIRE(readAll(*restarted, TwoPages) == readAll(*store, TwoPages));
    }

    SECTION("without a guard the change of the page still commits")
    {
        UserEepromStore twoPages(TwoPages, 0);
        store = &twoPages;
        store->begin();
        REQUIRE(write(*store, 0, {0x11}));
        REQUIRE(write(*store, Page, {0x22}));
        REQUIRE(store->pageStore().sequence() == 1);
    }

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
    SECTION("a failed commit on a change of the page calls fatalError()")
    {
        UserEepromStore twoPages(TwoPages, 0);
        store = &twoPages;
        store->setFlashGuard(&guard);
        store->begin();
        REQUIRE(write(*store, 0, {0x11}));
        iap_fail_all = true;
        REQUIRE_THROWS_AS(write(*store, Page, {0x22}), std::logic_error); // fatal_error_throws.cpp
        iap_fail_all = false;
        REQUIRE_FALSE(guard.paused); // resumed before fatalError()
    }
#endif

    SECTION("State::Fail: failed(), flush reports false, writes change nothing, a restart starts again")
    {
        UserEepromStore twoPages(TwoPages, 0);
        store = &twoPages;
        store->begin();
        REQUIRE(write(*store, 0, {0x11}));
        REQUIRE(store->flush());
        REQUIRE(write(*store, 0, {0x12}));
        iap_fail_all = true;
        REQUIRE_FALSE(store->flush());
        REQUIRE(store->pageStore().isFailed());
        REQUIRE(store->failed());
        REQUIRE_FALSE(store->busy());
        const uint32_t steps = flashSteps();
        REQUIRE_FALSE(write(*store, Page, {0x22})); // nothing written, no commit, no fatalError()
        REQUIRE_FALSE(write(*store, 0, {0x14}));
        REQUIRE(flashSteps() == steps);
        REQUIRE_FALSE(store->flush());
        iap_fail_all = false;

        UserEepromStore restarted(TwoPages, 0);
        restarted.begin();
        REQUIRE_FALSE(restarted.pageStore().isFailed());
        REQUIRE_FALSE(restarted.failed());
        uint8_t value = 0;
        restarted.read(0, &value, 1);
        REQUIRE(value == 0x11); // the change before the failure is lost
        REQUIRE(write(restarted, 0, {0x13}));
        REQUIRE(restarted.flush());
    }

    SECTION("a restart loses the RAM page")
    {
        REQUIRE(write(*store, 0, {0x11}));
        REQUIRE(store->flush());
        REQUIRE(write(*store, 0, {0x12}));
        UserEepromStore restarted(Size, CopySize);
        restarted.begin();
        uint8_t value = 0;
        restarted.read(0, &value, 1);
        REQUIRE(value == 0x11);
    }

    SECTION("loop() writes nothing, flush() commits synchronously")
    {
        REQUIRE(write(*store, 0, {0x11}));
        const uint32_t steps = flashSteps();
        store->loop();
        REQUIRE(flashSteps() == steps);
        REQUIRE_FALSE(store->busy());
        REQUIRE(guard.pauses == 0);
    }
    iap_fail_all = false;
    IAP_Init_Flash(0xff);
}
