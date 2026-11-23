/*
 * Host tests of the EepromPageStore on the unchanged RP2350 flash code (rp2350/iap.cpp,
 * rp2350/eepromStoreRegion.cpp, eib/eepromPageStore.cpp) and the flash simulation with power failures.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "flash_sim.h"
#include "pico_sim.h"
#include "hardware/flash.h"
#include <sblib/eib/eepromPageStore.h>
#include <sblib/eib/eepromStoreRegion.h>
#include <sblib/internal/iap.h>
#include <sblib/platform.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include <catch.hpp>

extern "C" uint8_t __sblib_storage_start[];
extern "C" uint8_t __sblib_storage_end[];

namespace
{
    using Content = std::vector<uint8_t>;

    constexpr uint32_t Unit = 4096;
    constexpr uint8_t Units = 5;
    constexpr uint32_t RegionSize = Units * Unit;
    const sim::Cut Modes[] = {sim::Cut::Drop, sim::Cut::Half, sim::Cut::Pattern};

    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t pageBuffer[Unit];

    // A legacy EEPROM as UserEeprom writes it into its sector (userEeprom.cpp): `copySize` bytes apart, the last
    // byte of the content (marker) is 0 in a written copy, an unused copy is erased. The last written copy is valid.
    struct Layout
    {
        const char* name;
        uint32_t size;     //!< logical size
        uint32_t copySize; //!< UserEeprom::flashSize()
        unsigned valid;    //!< index of the valid (last written) copy
        uint32_t seed;
    };

    const Layout Bcu2Copy0 = {"BCU2 copy 0", 1024, 1024, 0, 10};
    const Layout Bcu2Copy1 = {"BCU2 copy 1", 1024, 1024, 1, 20};
    const Layout Bcu2Copy2 = {"BCU2 copy 2", 1024, 1024, 2, 30};
    const Layout Bcu2Copy3 = {"BCU2 copy 3", 1024, 1024, 3, 40};
    const Layout Mask0701 = {"MASK0701", 3072, 4096, 0, 50};
    const Layout SystemB = {"SYSTEMB", 3072, 4096, 0, 60};
    const Layout* const AllLayouts[] = {&Bcu2Copy0, &Bcu2Copy1, &Bcu2Copy2, &Bcu2Copy3, &Mask0701, &SystemB};
    const Layout* const TwoLayouts[] = {&Bcu2Copy3, &Mask0701};

    uint8_t* legacySector()
    {
        return FLASH_BASE_ADDRESS + iapFlashSize() - FLASH_SECTOR_SIZE; // UserEeprom::flashSectorAddress()
    }

    Content pattern(const uint32_t seed, const uint32_t size)
    {
        Content content(size);
        for (uint32_t i = 0; i < size; i++)
        {
            content[i] = static_cast<uint8_t>((i * 31u) ^ (seed * 97u) ^ (i >> 8) ^ 0x5Cu);
            if (i >= 100 && i < 140)
            {
                content[i] = 0xFF; // content may have erased looking bytes
            }
        }
        content[size - 1] = 0;
        return content;
    }

    // Write the copies 0 ... valid into the legacy sector, returns the content of the valid one
    Content writeLegacy(const Layout& layout)
    {
        Content valid;
        for (unsigned copy = 0; copy <= layout.valid; copy++)
        {
            valid = pattern(layout.seed + copy, layout.size);
            memcpy(legacySector() + copy * layout.copySize, valid.data(), layout.size);
        }
        return valid;
    }

    // Leftovers of an old firmware in the units in front of the legacy sector: the migration has to erase
    void dirtyFreeUnits()
    {
        const EepromStoreRegion region = eepromStoreRegion();
        for (uint8_t unit = 0; unit < region.unitCount - 1; unit++)
        {
            memset(region.start + unit * region.unitSize, 0xA5 ^ unit, region.unitSize);
        }
    }

    void setup()
    {
        sim::reset();
        sim::resetFlash();
    }

    struct Started
    {
        std::unique_ptr<EepromPageStore> store;
        bool ok;
    };

    // Start with a new store object. The power is back (a pending power failure is dropped), unless the test has
    // just armed one for this start.
    Started start(const Layout& layout, const bool powerBack = true)
    {
        if (powerBack)
        {
            sim::restart();
        }
        const EepromStoreRegion region = eepromStoreRegion();
        Started started;
        started.store.reset(
                new EepromPageStore(region.start, region.unitCount, region.unitSize, layout.size, pageBuffer));
        started.ok = started.store->begin(layout.copySize, region.legacyOffset);
        return started;
    }

    Content readAll(const EepromPageStore& store, const uint32_t size)
    {
        Content content(size);
        REQUIRE(store.read(0, content.data(), size));
        return content;
    }

    // Change the whole logical memory and commit it
    Content commit(EepromPageStore& store, const uint32_t size, const uint32_t seed)
    {
        const Content content = pattern(seed, size);
        REQUIRE(store.write(0, content.data(), size));
        REQUIRE(store.flush());
        return content;
    }

    struct Counts
    {
        unsigned erases = 0;
        unsigned programs = 0;
    };

    Counts countCalls(const size_t from = 0)
    {
        Counts counts;
        for (size_t i = from; i < sim::log.size(); i++)
        {
            if (sim::log[i].erase)
            {
                counts.erases++;
            }
            else
            {
                counts.programs++;
            }
        }
        return counts;
    }

    // The store never reaches the read-erase-write path of iapErasePage(): that path erases a sector and then
    // programs the kept pages of that sector one by one. Here every erase is exactly one sector of the region,
    // every program is exactly one sector of the region, and a program directly behind an erase is the program
    // of the erased sector. Calls after a power failure (not effective) are not looked at.
    void checkCalls()
    {
        const uint32_t regionStart = static_cast<uint32_t>(eepromStoreRegion().start - FLASH);
        bool erased = false;
        uint32_t erasedOffset = 0;
        for (const sim::FlashCall& call: sim::log)
        {
            if (!call.effective)
            {
                erased = false;
                continue;
            }
            REQUIRE(call.count == Unit);
            REQUIRE(call.offset % Unit == 0);
            REQUIRE(call.offset >= regionStart);
            REQUIRE(call.offset + call.count <= regionStart + RegionSize);
            if (call.erase)
            {
                erased = true;
                erasedOffset = call.offset;
            }
            else
            {
                if (erased)
                {
                    REQUIRE(call.offset == erasedOffset);
                }
                erased = false;
            }
        }
        REQUIRE(sim::programOnDirty == 0);
        REQUIRE(sim::interruptsEnabled());
    }

    // Nothing outside of the region was erased or changed
    void checkOutsideOfRegion()
    {
        const uint32_t regionSector = (eepromStoreRegion().start - FLASH) / Unit;
        for (uint32_t sector = 0; sector < PICO_FLASH_SIZE_BYTES / Unit; sector++)
        {
            if (sector < regionSector)
            {
                REQUIRE(sim::sectorErases(sector) == 0);
                for (uint32_t i = 0; i < Unit; i++)
                {
                    REQUIRE(FLASH[sector * Unit + i] == 0xFF);
                }
            }
        }
    }
} // namespace

TEST_CASE("page store rp2350: region is the end of the storage and ends with the legacy sector", "[store][region]")
{
    setup();
    const EepromStoreRegion region = eepromStoreRegion();
    REQUIRE(iapFlashSize() == PICO_FLASH_SIZE_BYTES);
    REQUIRE(__sblib_storage_end == FLASH + PICO_FLASH_SIZE_BYTES);
    REQUIRE(__sblib_storage_end - __sblib_storage_start == 32 * 1024);
    REQUIRE(region.unitCount == 5);
    REQUIRE(region.unitSize == FLASH_SECTOR_SIZE);
    REQUIRE(region.start == __sblib_storage_end - 5 * FLASH_SECTOR_SIZE);
    REQUIRE(region.start == FLASH + 4 * Unit); // sectors 4 ... 8
    REQUIRE(region.start >= __sblib_storage_start + FLASH_SECTOR_SIZE); // a sector of the storage in front
    REQUIRE(region.legacyOffset == 4 * FLASH_SECTOR_SIZE);
    // the last unit is the sector that UserEeprom uses today
    REQUIRE(region.start + region.legacyOffset == legacySector());
    REQUIRE(legacySector() == FLASH + 8 * Unit);
    REQUIRE(iapSectorOfAddress(legacySector()) == 8);

    // the store starts on it
    EepromPageStore store(region.start, region.unitCount, region.unitSize, 3072, pageBuffer);
    REQUIRE(store.begin(4096, region.legacyOffset));
    REQUIRE(store.startKind() == EepromPageStore::StartKind::Empty);
    REQUIRE(sim::log.empty());
}

TEST_CASE("page store rp2350: migration of legacy images, read, commit, restart, read", "[store][migration]")
{
    unsigned cases = 0;
    for (const bool dirty: {false, true})
    {
        for (const Layout* layout: AllLayouts)
        {
            INFO(layout->name << " dirty " << dirty);
            setup();
            const Content legacy = writeLegacy(*layout);
            if (dirty)
            {
                dirtyFreeUnits();
            }
            Content legacySectorBefore(legacySector(), legacySector() + Unit);

            auto started = start(*layout);
            REQUIRE(started.ok);
            EepromPageStore& store = *started.store;
            REQUIRE(sim::interruptsEnabled());
            REQUIRE(store.startKind() == EepromPageStore::StartKind::Migrated);
            REQUIRE(store.sequence() == 1);
            REQUIRE(readAll(store, layout->size) == legacy);

            // BCU2: the copy moves into a data unit (program), D(1) (program). MASK0701/SYSTEMB: only D(1)
            unsigned expectedPrograms = 1;
            if (layout->copySize < Unit)
            {
                expectedPrograms = 2;
            }
            unsigned expectedErases = 0;
            if (dirty)
            {
                expectedErases = expectedPrograms;
            }
            const Counts migration = countCalls();
            REQUIRE(migration.programs == expectedPrograms);
            REQUIRE(migration.erases == expectedErases);
            // the legacy sector is neither erased nor programmed
            REQUIRE(Content(legacySector(), legacySector() + Unit) == legacySectorBefore);
            REQUIRE(sim::sectorErases(7) == 0);

            // one commit: erase data unit, program it, erase directory unit, program the directory
            const size_t before = sim::log.size();
            const Content changed = commit(store, layout->size, 77 + cases);
            const Counts commitCounts = countCalls(before);
            REQUIRE(commitCounts.erases == 2);
            REQUIRE(commitCounts.programs == 2);
            REQUIRE(store.sequence() == 2);
            REQUIRE(readAll(store, layout->size) == changed);

            // restart: the directory is found, no flash call, same content
            started.store.reset();
            const size_t beforeRestart = sim::log.size();
            started = start(*layout);
            REQUIRE(started.ok);
            REQUIRE(started.store->startKind() == EepromPageStore::StartKind::Directory);
            REQUIRE(started.store->sequence() == 2);
            REQUIRE(sim::log.size() == beforeRestart);
            REQUIRE(readAll(*started.store, layout->size) == changed);

            checkCalls();
            checkOutsideOfRegion();
            cases++;
        }
    }
    std::printf("EepromPageStore RP2350 migration: %u cases\n", cases);
}

TEST_CASE("page store rp2350: interrupts keep their state in begin, loop and flush", "[store][irq]")
{
    for (const bool enabled: {true, false})
    {
        for (const Layout* layout: TwoLayouts)
        {
            INFO(layout->name << " enabled " << enabled);
            setup();
            if (!enabled)
            {
                disable_interrupts();
            }
            writeLegacy(*layout);
            auto started = start(*layout);
            REQUIRE(started.ok);
            REQUIRE(sim::interruptsEnabled() == enabled);
            EepromPageStore& store = *started.store;
            const Content content = pattern(5, layout->size);
            REQUIRE(store.write(0, content.data(), layout->size));
            REQUIRE(store.startCommit());
            while (store.isBusy())
            {
                store.loop();
                REQUIRE(sim::interruptsEnabled() == enabled);
            }
            REQUIRE(store.state() == EepromPageStore::State::Idle);
            sim::failCalls(1); // also a failed step
            REQUIRE(store.write(1, content.data(), 1));
            store.startCommit();
            store.loop();
            REQUIRE(sim::interruptsEnabled() == enabled);
            REQUIRE(store.flush());
            REQUIRE(sim::interruptsEnabled() == enabled);
            enable_interrupts();
        }
    }
}

namespace
{
    // The matrix of the cuts in the migration: after every SDK call, in all three modes
    unsigned migrationCutMatrix(const Layout& layout, const bool dirty, unsigned& migratedAgain)
    {
        setup();
        writeLegacy(layout);
        if (dirty)
        {
            dirtyFreeUnits();
        }
        REQUIRE(start(layout).ok);
        const unsigned steps = static_cast<unsigned>(sim::log.size());
        unsigned cases = 0;

        for (unsigned step = 1; step <= steps; step++)
        {
            for (const sim::Cut mode: Modes)
            {
                INFO(layout.name << " dirty " << dirty << " step " << step << " mode "
                                 << static_cast<int>(mode));
                setup();
                const Content legacy = writeLegacy(layout);
                if (dirty)
                {
                    dirtyFreeUnits();
                }
                sim::powerCutAfter(step, mode);
                start(layout, false);
                REQUIRE(sim::powerCutOccurred());

                auto started = start(layout); // the power is back
                REQUIRE(started.ok);
                const auto kind = started.store->startKind();
                REQUIRE((kind == EepromPageStore::StartKind::Migrated ||
                         kind == EepromPageStore::StartKind::Directory));
                migratedAgain += kind == EepromPageStore::StartKind::Migrated;
                REQUIRE(readAll(*started.store, layout.size) == legacy);

                // commit and restart
                const Content changed = commit(*started.store, layout.size, 90 + step);
                started = start(layout);
                REQUIRE(started.ok);
                REQUIRE(started.store->startKind() == EepromPageStore::StartKind::Directory);
                REQUIRE(readAll(*started.store, layout.size) == changed);
                checkCalls();
                cases++;
            }
        }
        return cases;
    }
} // namespace

TEST_CASE("page store rp2350: power failure after every SDK call of the migration", "[store][migration][cut]")
{
    unsigned cases = 0;
    unsigned migratedAgain = 0;
    for (const bool dirty: {false, true})
    {
        for (const Layout* layout: AllLayouts)
        {
            cases += migrationCutMatrix(*layout, dirty, migratedAgain);
        }
    }
    std::printf("EepromPageStore RP2350 migration cuts: %u cases, migrated again %u\n", cases, migratedAgain);
    REQUIRE(cases > 0);
}

namespace
{
    // Store with a content: history -1 is an empty flash (no legacy image), 0 the state right after a migration,
    // n > 0 after n commits behind the migration
    Started prepare(const Layout& layout, const int history, Content& content)
    {
        setup();
        if (history >= 0)
        {
            content = writeLegacy(layout);
        }
        else
        {
            content = Content(layout.size, 0);
        }
        Started started = start(layout);
        REQUIRE(started.ok);
        for (int i = 0; i < history; i++)
        {
            content = commit(*started.store, layout.size, 400 + i);
        }
        REQUIRE(sim::interruptsEnabled());
        return started;
    }

    const int Histories[] = {-1, 0, 1, 2, 3, 5, 6};
} // namespace

TEST_CASE("page store rp2350: power failure after every SDK call of a commit", "[store][commit][cut]")
{
    unsigned cases = 0;
    unsigned oldContent = 0;
    unsigned newContent = 0;
    for (const Layout* layout: TwoLayouts)
    {
        for (const int history: Histories)
        {
            for (unsigned step = 1; step <= 4; step++)
            {
                for (const sim::Cut mode: Modes)
                {
                    INFO(layout->name << " history " << history << " step " << step << " mode "
                                      << static_cast<int>(mode));
                    Content before;
                    Started started = prepare(*layout, history, before);
                    const Content after = pattern(700 + step, layout->size);
                    REQUIRE(started.store->write(0, after.data(), layout->size));
                    sim::powerCutAfter(step, mode);
                    started.store->flush();
                    REQUIRE(sim::powerCutOccurred());

                    started = start(*layout);
                    REQUIRE(started.ok);
                    const Content now = readAll(*started.store, layout->size);
                    const bool isOld = now == before;
                    const bool isNew = now == after;
                    REQUIRE((isOld || isNew));
                    oldContent += isOld;
                    newContent += isNew;

                    // the store goes on, also across a restart
                    const Content further = commit(*started.store, layout->size, 800 + step);
                    started = start(*layout);
                    REQUIRE(started.ok);
                    REQUIRE(readAll(*started.store, layout->size) == further);
                    checkCalls();
                    checkOutsideOfRegion();
                    cases++;
                }
            }
        }
    }
    std::printf("EepromPageStore RP2350 commit cuts: %u cases, old %u, new %u\n", cases, oldContent, newContent);
}

TEST_CASE("page store rp2350: the commit steps are erase, program, erase, program of whole sectors",
          "[store][commit][sdk]")
{
    for (const Layout* layout: TwoLayouts)
    {
        for (const int history: Histories)
        {
            INFO(layout->name << " history " << history);
            Content before;
            Started started = prepare(*layout, history, before);
            const size_t from = sim::log.size();
            const Content after = pattern(1, layout->size);
            REQUIRE(started.store->write(0, after.data(), layout->size));
            REQUIRE(started.store->startCommit());
            for (unsigned step = 0; step < 4; step++)
            {
                REQUIRE(started.store->isBusy());
                started.store->loop(); // exactly one SDK call per step
                REQUIRE(sim::log.size() == from + step + 1);
                REQUIRE(sim::log[from + step].erase == (step % 2 == 0));
                REQUIRE(sim::log[from + step].count == Unit);
            }
            REQUIRE(started.store->state() == EepromPageStore::State::Idle);
            checkCalls();
        }
    }
}

namespace
{
    struct Plan
    {
        bool dataErase;
        bool dataProgram;
        bool dirErase;
        bool dirProgram;
    };

    // Commit step by step, the plan lets the first erase or program of a phase fail its verification
    void runPlan(EepromPageStore& store, Plan plan, const unsigned cutAt = 0, const sim::Cut mode = sim::Cut::Drop)
    {
        if (cutAt != 0)
        {
            sim::powerCutAfter(cutAt, mode);
        }
        REQUIRE(store.startCommit());
        unsigned guard = 0;
        while (store.isBusy() && guard++ < 16 && !sim::powerCutOccurred())
        {
            bool fail = false;
            switch (store.state())
            {
                case EepromPageStore::State::EraseData:
                    fail = plan.dataErase;
                    plan.dataErase = false;
                    break;
                case EepromPageStore::State::ProgData:
                    fail = plan.dataProgram;
                    plan.dataProgram = false;
                    break;
                case EepromPageStore::State::EraseDir:
                    fail = plan.dirErase;
                    plan.dirErase = false;
                    break;
                case EepromPageStore::State::ProgDir:
                    fail = plan.dirProgram;
                    plan.dirProgram = false;
                    break;
                default:
                    break;
            }
            sim::failCalls(fail);
            store.loop();
            REQUIRE(sim::interruptsEnabled());
        }
        sim::failCalls(0);
        REQUIRE(guard < 16);
    }

    Plan planOf(const unsigned bits)
    {
        return {(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0};
    }
} // namespace

TEST_CASE("page store rp2350: retry paths of the commit by failing erase and program", "[store][commit][retry]")
{
    unsigned cases = 0;
    unsigned committed = 0;
    unsigned failedStore = 0;
    for (const Layout* layout: TwoLayouts)
    {
        for (const int history: Histories)
        {
            for (unsigned bits = 0; bits < 16; bits++)
            {
                const Plan plan = planOf(bits);
                INFO(layout->name << " history " << history << " plan " << bits);
                Content before;
                Started started = prepare(*layout, history, before);
                const uint32_t seqBefore = started.store->sequence();
                // pattern() repeats every 256 seeds: 600 + bits differs from the seeds of the history (400 + i), a
                // write of unchanged bytes would start no commit
                const Content after = pattern(600 + bits, layout->size);
                REQUIRE(started.store->write(0, after.data(), layout->size));
                runPlan(*started.store, plan);

                // Each phase retries once on another unit. With N = 5 and L = 1 the units are D, the old data unit,
                // the data unit, the new directory and one free unit, so both phases have a unit to retry on, also
                // after the first directory. A second failure in the same phase ends in Fail.
                const bool dataTwice = plan.dataErase && plan.dataProgram;
                const bool dirTwice = plan.dirErase && plan.dirProgram;
                const bool expectFail = dataTwice || dirTwice;
                if (expectFail)
                {
                    REQUIRE(started.store->isFailed());
                    REQUIRE_FALSE(started.store->startCommit());
                    REQUIRE_FALSE(started.store->write(0, after.data(), 1));
                    failedStore++;
                }
                else
                {
                    REQUIRE(started.store->state() == EepromPageStore::State::Idle);
                    REQUIRE(started.store->sequence() == seqBefore + 1);
                    REQUIRE(readAll(*started.store, layout->size) == after);
                    committed++;
                }

                // restart: the old content after a failed store, else the new one, and the store works
                started = start(*layout);
                REQUIRE(started.ok);
                if (expectFail)
                {
                    REQUIRE(readAll(*started.store, layout->size) == before);
                    REQUIRE(started.store->sequence() == seqBefore);
                }
                else
                {
                    REQUIRE(readAll(*started.store, layout->size) == after);
                }
                const Content further = commit(*started.store, layout->size, 950 + bits);
                started = start(*layout);
                REQUIRE(readAll(*started.store, layout->size) == further);
                checkCalls();
                cases++;
            }
        }
    }
    std::printf("EepromPageStore RP2350 retry paths: %u cases, committed %u, store failed %u\n", cases, committed,
                failedStore);
}

TEST_CASE("page store rp2350: power failure in the retry paths", "[store][commit][retry][cut]")
{
    unsigned cases = 0;
    for (const Layout* layout: TwoLayouts)
    {
        for (const int history: {-1, 0, 3})
        {
            for (unsigned bits = 1; bits < 16; bits++)
            {
                for (unsigned cut = 1; cut <= 6; cut++)
                {
                    for (const sim::Cut mode: Modes)
                    {
                        INFO(layout->name << " history " << history << " plan " << bits << " cut " << cut << " mode "
                                          << static_cast<int>(mode));
                        Content before;
                        Started started = prepare(*layout, history, before);
                        const Content after = pattern(1000 + bits, layout->size);
                        REQUIRE(started.store->write(0, after.data(), layout->size));
                        runPlan(*started.store, planOf(bits), cut, mode);
                        if (!sim::powerCutOccurred())
                        {
                            continue; // the path has fewer steps
                        }

                        started = start(*layout);
                        REQUIRE(started.ok);
                        const Content now = readAll(*started.store, layout->size);
                        REQUIRE((now == before || now == after));

                        const Content further = commit(*started.store, layout->size, 1100 + cut);
                        started = start(*layout);
                        REQUIRE(readAll(*started.store, layout->size) == further);
                        checkCalls();
                        cases++;
                    }
                }
            }
        }
    }
    std::printf("EepromPageStore RP2350 retry path cuts: %u cases\n", cases);
    REQUIRE(cases > 0);
}

TEST_CASE("page store rp2350: one transient error in every phase, the commits go on", "[store][commit][retry]")
{
    // The first erase or program of the data phase and of the directory phase fails in each commit, at any seq
    const unsigned plans[] = {1 | 4, 1 | 8, 2 | 4, 2 | 8};
    for (const Layout* layout: TwoLayouts)
    {
        for (const unsigned bits: plans)
        {
            INFO(layout->name << " plan " << bits);
            setup();
            Started started = start(*layout);
            REQUIRE(started.ok);
            Content content;
            constexpr unsigned commits = 40;
            for (unsigned i = 0; i < commits; i++)
            {
                content = pattern(3000 + i, layout->size);
                REQUIRE(started.store->write(0, content.data(), layout->size));
                runPlan(*started.store, planOf(bits));
                REQUIRE_FALSE(started.store->isFailed());
                REQUIRE(started.store->state() == EepromPageStore::State::Idle);
                REQUIRE(started.store->sequence() == i + 1);
            }
            started = start(*layout);
            REQUIRE(readAll(*started.store, layout->size) == content);
            checkCalls();
        }
    }
}

TEST_CASE("page store rp2350: one permanently bad sector, the commits go on", "[store][commit][retry]")
{
    for (const Layout* layout: TwoLayouts)
    {
        const uint32_t first = static_cast<uint32_t>((eepromStoreRegion().start - FLASH) / Unit);
        // every sector of the region once as the bad one, the legacy sector (the last) included
        for (uint32_t bad = first; bad < first + Units; bad++)
        {
            INFO(layout->name << " bad sector " << bad);
            setup();
            sim::badSector = static_cast<int>(bad);
            Started started = start(*layout);
            REQUIRE(started.ok);
            Content content;
            constexpr unsigned commits = 200;
            unsigned commitsWithHit = 0;
            unsigned hitsInOneCommit = 0;
            for (unsigned i = 0; i < commits; i++)
            {
                const uint32_t erasesBefore = sim::sectorErases(bad);
                content = pattern(4000 + i, layout->size);
                REQUIRE(started.store->write(0, content.data(), layout->size));
                REQUIRE(started.store->flush());
                REQUIRE_FALSE(started.store->isFailed());
                REQUIRE(started.store->sequence() == i + 1);
                const uint32_t hits = sim::sectorErases(bad) - erasesBefore;
                if (hits != 0)
                {
                    commitsWithHit++;
                }
                if (hits > hitsInOneCommit)
                {
                    hitsInOneCommit = hits;
                }
            }
            std::printf("EepromPageStore RP2350 %s, bad sector %u of the region: %u commits, bad sector erased "
                        "(hit) %u times, in %u commits, at most %u per commit\n",
                        layout->name, bad - first, commits, sim::sectorErases(bad), commitsWithHit, hitsInOneCommit);
            REQUIRE(commitsWithHit > 0); // the bad sector is part of the ring, so the test really hits it
            REQUIRE(hitsInOneCommit <= 1);
            sim::badSector = -1;
            started = start(*layout);
            REQUIRE(readAll(*started.store, layout->size) == content);
            checkCalls();
        }
    }
}

TEST_CASE("page store rp2350: failing erase and program in the migration", "[store][migration][retry]")
{
    unsigned cases = 0;
    unsigned failedStore = 0;
    for (const bool dirty: {false, true})
    {
        for (const Layout* layout: AllLayouts)
        {
            // every set of failing calls among the first six SDK calls
            for (uint32_t mask = 1; mask < 64; mask++)
            {
                INFO(layout->name << " dirty " << dirty << " failing calls " << mask);
                setup();
                const Content legacy = writeLegacy(*layout);
                if (dirty)
                {
                    dirtyFreeUnits();
                }
                sim::failCalls(mask);
                auto started = start(*layout);
                REQUIRE(sim::interruptsEnabled());
                // whatever happened, the legacy content stays readable
                REQUIRE(readAll(*started.store, layout->size) == legacy);
                failedStore += !started.ok;
                if (started.ok)
                {
                    REQUIRE(started.store->startKind() == EepromPageStore::StartKind::Migrated);
                }
                else
                {
                    REQUIRE(started.store->isFailed());
                }

                // the next start (nothing fails) finds the legacy image or the directory
                sim::failCalls(0);
                started = start(*layout);
                REQUIRE(started.ok);
                REQUIRE(readAll(*started.store, layout->size) == legacy);
                const Content changed = commit(*started.store, layout->size, 1200 + mask);
                started = start(*layout);
                REQUIRE(started.ok);
                REQUIRE(readAll(*started.store, layout->size) == changed);
                checkCalls();
                cases++;
            }
        }
    }
    std::printf("EepromPageStore RP2350 migration with failing calls: %u cases, store failed %u\n", cases,
                failedStore);
}

TEST_CASE("page store rp2350: wear over 1000 commits is spread over the five sectors", "[store][wear]")
{
    for (const Layout* layout: TwoLayouts)
    {
        Content content;
        Started started = prepare(*layout, 0, content);
        for (int i = 0; i < 1000; i++)
        {
            content = commit(*started.store, layout->size, 2000 + i);
        }
        started = start(*layout);
        REQUIRE(readAll(*started.store, layout->size) == content);
        const uint32_t first = (eepromStoreRegion().start - FLASH) / Unit;
        uint32_t total = 0;
        for (uint32_t sector = first; sector < first + Units; sector++)
        {
            total += sim::sectorErases(sector);
            // 2000 erases in the region, the legacy sector takes part from the first directory on: 2 * 1000 / N = 400
            // per sector, plus or minus 5 % (QC 264 Q3): every sector is used
            REQUIRE(sim::sectorErases(sector) <= 2 * 1000 / Units + 2 * 1000 / Units / 20);
            REQUIRE(sim::sectorErases(sector) >= 2 * 1000 / Units - 2 * 1000 / Units / 20);
        }
        REQUIRE(total == countCalls().erases);
        checkCalls();
        checkOutsideOfRegion();
    }
}
