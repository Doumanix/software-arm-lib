/*
 * Power cuts during an ETS download of a MASK0701: user EEPROM in the store (UserEepromStore) and in the flash with a
 * cache of one page (UserEepromFlash)
 *
 * The device has a complete download A and gets a download B, the replay of the telegrams of ETS. The power is cut in
 * every flash step of B, with every cut mode of the IAP emulation. After the restart the user EEPROM and the parameters
 * in the extension of the user memory are compared with A and B:
 * - old/new: exactly A or B
 * - unloaded: neither, but the application doesn't run (a load state isn't LOADED), ETS has to download again
 * - inconsistent: neither, and the application runs
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <iap_emu.h>
#include <sblib/eib/userEepromStore.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

namespace
{
    unsigned int flashSteps()
    {
        return static_cast<unsigned int>(iap_calls[I_ERASE] + iap_calls[I_ERASE_PAGE] + iap_calls[I_RAM2FLASH]);
    }

    /** Records the flash steps of every pause a backend asks for (a change of the page). */
    class CountingGuard final : public FlashGuard
    {
    public:
        void pauseForFlash() override { start = flashSteps(); }

        void resumeAfterFlash() override
        {
            const unsigned int steps = flashSteps() - start;
            pauses.push_back(steps);
            inside += steps;
        }

        std::vector<unsigned int> pauses; //!< flash steps of every pause
        unsigned int inside = 0;          //!< flash steps inside of pauses of this guard

    private:
        unsigned int start = 0;
    };

    constexpr uint16_t Parameter = F::MAPPER_START; //!< two parameter bytes in the extension of the user memory

    /** Content as a restart sees it: the user EEPROM and the parameters. */
    struct Snapshot
    {
        Data userEeprom;
        Data parameters;
        bool running;
        bool unloaded; //!< all load states unloaded, the whole programming is lost

        bool operator==(const Snapshot& other) const
        {
            return (userEeprom == other.userEeprom) && (parameters == other.parameters);
        }
    };

    Snapshot snapshot(F& f)
    {
        Snapshot s;
        s.userEeprom.resize(UserEepromMASK0701::SIZE);
        REQUIRE(f.bcu->userEeprom->readBlock(F::USER_EEPROM_FIRST, s.userEeprom.data(), UserEepromMASK0701::SIZE));
        s.parameters = f.memoryRead(Parameter, 2).data;
        s.running = f.bcu->applicationRunning();
        s.unloaded = (f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED) &&
                     (f.bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_UNLOADED) &&
                     (f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_UNLOADED);
        return s;
    }

    /**
     * Counts the flash steps of a replay: the pauses of the backends (@ref CountingGuard) and the pauses of the bcu
     * itself (load state with a changed extension, flush): one per telegram or flush with flash steps outside of
     * the guard.
     */
    struct Counter
    {
        CountingGuard guard;
        std::vector<unsigned int> bcuPauses;

        template<typename Action>
        void run(Action action)
        {
            const unsigned int before = flashSteps();
            const unsigned int insideBefore = guard.inside;
            action();
            const unsigned int outside = (flashSteps() - before) - (guard.inside - insideBefore);
            if (outside > 0)
            {
                bcuPauses.push_back(outside);
            }
        }
    };

    /**
     * The telegrams of a download like ETS sends them (load procedure of the three tables, parameters while the
     * application loads), @p variant changes the second group address and the parameters. Ends with a flush.
     *
     * @return the result of the flush, false e.g. after a power cut
     */
    bool download(F& f, Counter& counter, const uint8_t variant)
    {
        Data addressTable = F::addressTableBytes();
        addressTable[6] = static_cast<uint8_t>(addressTable[6] + variant); // low byte of the second group address
        const struct
        {
            uint8_t objectIdx;
            uint16_t address;
            Data table;
        } objects[] = {
                {OT_ADDR_TABLE, F::ADDR_TABLE, addressTable},
                {OT_ASSOC_TABLE, F::ASSOC_TABLE, F::assocTableBytes()},
                {OT_APPLICATION, F::COM_TABLE, F::comTableBytes()},
        };

        for (const auto& object: objects)
        {
            const uint8_t objectIdx = object.objectIdx; // a lambda can't capture a structured binding in C++17
            const uint16_t address = object.address;
            const Data& table = object.table;
            counter.run([&] { f.loadControlMem(objectIdx, LC_START_LOADING); });
            counter.run([&] { f.allocTaskSegmentMem(objectIdx, address); });
            for (size_t pos = 0; pos < table.size(); pos += 12)
            {
                const size_t length = std::min<size_t>(12, table.size() - pos);
                const Data chunk(table.begin() + static_cast<std::ptrdiff_t>(pos),
                                 table.begin() + static_cast<std::ptrdiff_t>(pos + length));
                counter.run([&] { f.memoryWrite(address + static_cast<uint32_t>(pos), chunk); });
            }
            if (objectIdx == OT_APPLICATION)
            {
                const Data parameters = {static_cast<uint8_t>(0x11 + variant), static_cast<uint8_t>(0x22 + variant)};
                counter.run([&] { f.memoryWrite(Parameter, parameters); });
            }
            counter.run([&] { f.loadControlMem(objectIdx, LC_LOAD_COMPLETED); });
        }
        bool flushed = false;
        counter.run([&] { flushed = f.bcu->flushUserMemory(UsrCallbackType::flash); });
        return flushed;
    }

    /** Sets the counting guard for the backends of the user EEPROM and of the extension. */
    void watch(F& f, Counter& counter)
    {
        f.bcu->userEeprom->backend()->setFlashGuard(&counter.guard);
        f.extension->backend()->setFlashGuard(&counter.guard);
    }

    /** A device with download A, restarted. */
    void prepare(F& f)
    {
        Counter counter;
        REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
        REQUIRE(download(f, counter, 0));
        f.restart();
    }

    /** Result of the power cuts in one backend */
    struct CutResult
    {
        unsigned int steps = 0; //!< flash steps of download B, every one is a cut point
        unsigned int cases = 0;
        unsigned int oldContent = 0;
        unsigned int newContent = 0;
        unsigned int unloaded = 0;
        unsigned int lost = 0; //!< part of unloaded: all load states unloaded
        unsigned int inconsistent = 0;
        unsigned int fatal = 0; //!< the replay ended in fatalError(), the device stops like after the cut
        std::string inconsistentCuts; //!< step and cut mode of every inconsistent case
    };

    CutResult cutEveryStep(const char* backend)
    {
        const BackendChoice choice(backend);
        CutResult result;

        Snapshot before;
        Snapshot after;
        {
            F f;
            prepare(f);
            before = snapshot(f);
            Counter counter;
            watch(f, counter);
            const unsigned int start = flashSteps();
            REQUIRE(download(f, counter, 1));
            result.steps = flashSteps() - start;
            f.restart();
            after = snapshot(f);
        }
        REQUIRE(before.running);
        REQUIRE(after.running);
        REQUIRE_FALSE(before == after);

        const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
        for (unsigned int step = 1; step <= result.steps; step++)
        {
            for (const auto mode: modes)
            {
                F f;
                prepare(f);
                Counter counter;
                watch(f, counter);
                IAP_Emu_PowerCutAfter(step, mode);
                try
                {
                    static_cast<void>(download(f, counter, 1)); // the flush fails after the cut
                }
                catch (const std::logic_error&)
                {
                    result.fatal++; // fatalError() of the host tests, the device stops
                }
                REQUIRE(IAP_Emu_PowerCutOccurred());
                IAP_Emu_PowerOn();
                f.restart();

                const Snapshot now = snapshot(f);
                result.cases++;
                if (now == before)
                {
                    result.oldContent++;
                }
                else if (now == after)
                {
                    result.newContent++;
                }
                else if (!now.running)
                {
                    result.unloaded++;
                    if (now.unloaded)
                    {
                        result.lost++;
                    }
                }
                else
                {
                    result.inconsistent++;
                    const char* const modeNames[] = {"DROP", "HALF", "PATTERN"};
                    // first byte that is neither old nor new, as offset in the user EEPROM
                    size_t offset = 0;
                    while ((offset < now.userEeprom.size()) && ((now.userEeprom[offset] == before.userEeprom[offset]) ||
                                                                (now.userEeprom[offset] == after.userEeprom[offset])))
                    {
                        offset++;
                    }
                    char cut[48];
                    snprintf(cut, sizeof(cut), " %u/%s (offset 0x%03x)", step, modeNames[mode],
                             static_cast<unsigned int>(offset));
                    result.inconsistentCuts += cut;
                }
            }
        }
        return result;
    }

    /**
     * The application of download A is loaded again: its com object table gets a new byte and the parameters
     * new values while it loads. With @p flushWhileLoading a flush writes them before the load completes, else the
     * load event Load Completed does. The power is cut in every flash step from there on.
     * With @p memoryTelegram false the parameters are written like an application does it, through the MemMapper or
     * BCU2::writeUserMemory() into the extension.
     *
     * @return the cuts after which a restart finds the new parameters with the application not running; a restart
     *         that finds them with the old content of the user EEPROM and the application running fails the test
     */
    unsigned int cutAfterParameters(const char* backend, const bool flushWhileLoading, const bool memoryTelegram = true)
    {
        const BackendChoice choice(backend);
        const uint32_t changed = F::COM_TABLE + static_cast<uint32_t>(F::comTableBytes().size());
        const Data newParameters = {0x33, 0x44};
        const auto load = [&](F& f)
        {
            f.loadControlMem(OT_APPLICATION, LC_START_LOADING);
            f.memoryWrite(changed, {0x5A});
            if (memoryTelegram)
            {
                f.memoryWrite(Parameter, newParameters);
            }
            else if (f.memMapper != nullptr)
            {
                Data bytes = newParameters;
                REQUIRE(f.memMapper->writeMemPtr(Parameter, bytes.data(), 2) == MemMapper::Error::Success);
            }
            else
            {
                REQUIRE(f.bcu->writeUserMemory(Parameter, newParameters.data(), 2));
            }
        };
        const auto complete = [&](F& f)
        {
            if (flushWhileLoading)
            {
                static_cast<void>(f.bcu->flushUserMemory(UsrCallbackType::flash));
            }
            f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED);
            static_cast<void>(f.bcu->flushUserMemory(UsrCallbackType::flash));
        };

        unsigned int steps;
        Snapshot before;
        {
            F f;
            prepare(f);
            before = snapshot(f);
            load(f);
            const unsigned int start = flashSteps();
            complete(f);
            steps = flashSteps() - start;
        }
        REQUIRE(before.running);
        REQUIRE(steps > 0);

        unsigned int unloaded = 0;
        for (unsigned int step = 1; step <= steps; step++)
        {
            F f;
            prepare(f);
            load(f);
            IAP_Emu_PowerCutAfter(step, IAP_EMU_CUT_DROP);
            try
            {
                complete(f);
            }
            catch (const std::logic_error&)
            {
                // fatalError() of the host tests, the device stops like after the cut
            }
            REQUIRE(IAP_Emu_PowerCutOccurred());
            IAP_Emu_PowerOn();
            f.restart();

            const Snapshot now = snapshot(f);
            if (now.parameters != newParameters)
            {
                continue;
            }
            INFO("cut after flash step " << step << " of " << steps);
            CHECK_FALSE((now.running && (now.userEeprom == before.userEeprom)));
            if (!now.running)
            {
                unloaded++;
            }
        }
        IAP_Init_Flash(0xff);
        return unloaded;
    }

    /** Where the parameters of @ref cutParametersOverPages are */
    enum class Target
    {
        Mapper,     //!< in a MemMapper, with every backend of the user EEPROM
        Extension,  //!< in the extension of the user memory (flash and store)
        UserEeprom, //!< in the user EEPROM
    };

    constexpr uint32_t PageOffset = 0xF0;                   //!< the parameters start shortly before a page ends
    constexpr uint32_t PageParameterCount = (2 * 256) + 24; //!< parameters over four pages of 256 bytes
    constexpr uint32_t UserEepromParameters = 0x4100;       //!< page of the user EEPROM behind the tables

    uint32_t pageParameterAddress(const Target target)
    {
        if (target == Target::UserEeprom)
        {
            return UserEepromParameters + PageOffset;
        }
        return F::MAPPER_START + PageOffset;
    }

    Data pageParameters(const uint8_t variant)
    {
        Data parameters(PageParameterCount);
        for (size_t i = 0; i < parameters.size(); i++)
        {
            parameters[i] = static_cast<uint8_t>((i * 7) + (variant * 0x31) + 1);
        }
        return parameters;
    }

    /** MemMapper ranges of the fixture: none for @ref Target::Mapper, that one gets its own (@ref attachMapper). */
    std::vector<F::Range> pageRanges(const Target target)
    {
        if (target == Target::Mapper)
        {
            return {};
        }
        return {{F::MAPPER_START, F::MAPPER_END - F::MAPPER_START + 1}};
    }

    /** Boots the MemMapper of @ref Target::Mapper, also with a backend of the user EEPROM, after every boot. */
    void attachMapper(F& f, const Target target)
    {
        if (target != Target::Mapper)
        {
            return;
        }
        f.memMapper = new MemMapper(F::MAPPER_FLASH, 0x1000, false); // deleted by the fixture
        REQUIRE(f.memMapper->addRange(F::MAPPER_START, F::MAPPER_END - F::MAPPER_START + 1) ==
                MemMapper::Error::Success);
        f.bcu->setMemMapper(f.memMapper);
    }

    void restartPages(F& f, const Target target)
    {
        f.restart();
        attachMapper(f, target);
    }

    /** Content as a restart sees it: the user EEPROM and the parameters over the pages. */
    Snapshot pageSnapshot(F& f, const Target target)
    {
        Snapshot s = snapshot(f);
        s.parameters.resize(PageParameterCount);
        REQUIRE(f.bcu->readUserMemory(pageParameterAddress(target), s.parameters.data(), PageParameterCount));
        return s;
    }

    /** A device with download A and the parameters over the pages, restarted. */
    void preparePages(F& f, const Target target)
    {
        attachMapper(f, target);
        Counter counter;
        REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
        REQUIRE(download(f, counter, 0));
        f.memoryWriteChunked(pageParameterAddress(target), pageParameters(0));
        REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
        restartPages(f, target);
    }

    /**
     * The application of download A loads again with new parameters over the pages, in telegrams like ETS sends them.
     * After a power cut the device receives nothing more.
     *
     * @param complete  true: Load Completed and a flush follow the parameters, the flush writes Loaded
     * @param steps  if not nullptr, gets the flash steps of every telegram and of the flush
     */
    void reloadPages(F& f, const Target target, const bool complete, std::vector<unsigned int>* steps = nullptr)
    {
        const auto send = [&](const auto& action)
        {
            if (IAP_Emu_PowerCutOccurred())
            {
                return;
            }
            const unsigned int before = flashSteps();
            action();
            if (steps != nullptr)
            {
                steps->push_back(flashSteps() - before);
            }
        };

        const uint32_t address = pageParameterAddress(target);
        const Data parameters = pageParameters(1);
        send([&] { f.loadControlMem(OT_APPLICATION, LC_START_LOADING); });
        for (size_t pos = 0; pos < parameters.size(); pos += 12)
        {
            const size_t length = std::min<size_t>(12, parameters.size() - pos);
            const Data chunk(parameters.begin() + static_cast<std::ptrdiff_t>(pos),
                             parameters.begin() + static_cast<std::ptrdiff_t>(pos + length));
            send([&] { f.memoryWrite(address + static_cast<uint32_t>(pos), chunk); });
        }
        if (complete)
        {
            send([&] { f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED); });
            send([&] { static_cast<void>(f.bcu->flushUserMemory(UsrCallbackType::flash)); });
        }
    }

    /** Result of the power cuts while the parameters cross pages */
    struct PageCutResult
    {
        unsigned int steps = 0;   //!< flash steps in front of Load Completed, every one is a cut point
        std::string inconsistent; //!< step and cut mode of every cut with the application running on mixed content
    };

    /**
     * Cuts the power in every flash step of @ref reloadPages in front of Load Completed, with every cut mode of the IAP
     * emulation. After the restart the application runs on download A, or it doesn't run. The cuts from Load
     * Completed on are those of @ref cutAfterParameters.
     */
    PageCutResult cutParametersOverPages(const char* backend, const Target target)
    {
        const BackendChoice choice(backend);
        PageCutResult result;

        Snapshot before;
        Snapshot after;
        {
            F f(pageRanges(target));
            preparePages(f, target);
            before = pageSnapshot(f, target);
            const unsigned int start = flashSteps();
            reloadPages(f, target, false);
            result.steps = flashSteps() - start;
            f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED);
            REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
            restartPages(f, target);
            after = pageSnapshot(f, target);
        }
        REQUIRE(before.running);
        REQUIRE(after.running);
        REQUIRE(after.parameters == pageParameters(1));

        const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
        const char* const modeNames[] = {"DROP", "HALF", "PATTERN"};
        for (unsigned int step = 1; step <= result.steps; step++)
        {
            for (const auto mode: modes)
            {
                F f(pageRanges(target));
                preparePages(f, target);
                IAP_Emu_PowerCutAfter(step, mode);
                try
                {
                    reloadPages(f, target, false);
                }
                catch (const std::logic_error&)
                {
                    // fatalError() of the host tests, the device stops like after the cut
                }
                REQUIRE(IAP_Emu_PowerCutOccurred());
                IAP_Emu_PowerOn();
                restartPages(f, target);

                const Snapshot now = pageSnapshot(f, target);
                if (now.running && !(now == before))
                {
                    result.inconsistent += " " + std::to_string(step) + "/" + modeNames[mode];
                }
            }
        }
        IAP_Init_Flash(0xff);
        return result;
    }

    /** @param steps  true: the parameters reach the flash in front of Load Completed, else they wait for it */
    void checkCutsOverPages(const char* backend, const Target target, const bool steps)
    {
        const PageCutResult result = cutParametersOverPages(backend, target);
        INFO(backend << ": " << result.steps
                     << " flash steps, inconsistent after step/cut mode:" << result.inconsistent);
        CHECK((result.steps > 0) == steps);
        CHECK(result.inconsistent.empty());
    }

    void print(const char* backend, const CutResult& r)
    {
        printf("MASK0701 power cut %s: %u flash steps, %u cases, old %u, new %u, unloaded %u (lost %u), "
               "inconsistent %u, fatalError %u\n",
               backend, r.steps, r.cases, r.oldContent, r.newContent, r.unloaded, r.lost, r.inconsistent, r.fatal);
        if (!r.inconsistentCuts.empty())
        {
            printf("  inconsistent after step/cut mode:%s\n", r.inconsistentCuts.c_str());
        }
    }
} // namespace

TEST_CASE("MASK0701 store: a power cut in every flash step of a download leaves no inconsistent state",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    const CutResult result = cutEveryStep("store");
    CHECK(result.steps > 0);
    CHECK(result.cases == 3 * result.steps);
    CHECK(result.inconsistent == 0);
    CHECK(result.lost == 0);
    IAP_Init_Flash(0xff);
}

TEST_CASE("MASK0701 mirror: a power cut after the parameters while loading leaves the application unloaded",
          "[mask0701][loadstate][PowerCut]")
{
    SECTION("the load event writes the parameters")
    {
        CHECK(cutAfterParameters("mirror", false) > 0);
    }
    SECTION("a flush writes the parameters")
    {
        CHECK(cutAfterParameters("mirror", true) > 0);
    }
}

TEST_CASE("MASK0701 store: a power cut after the parameters while loading leaves the application unloaded",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    SECTION("the load event writes the parameters")
    {
        CHECK(cutAfterParameters("store", false) > 0);
    }
    SECTION("a flush writes the parameters")
    {
        CHECK(cutAfterParameters("store", true) > 0);
    }
}

TEST_CASE("MASK0701: a power cut after parameters written without a memory telegram leaves the application unloaded",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    // No memory telegram writes the user EEPROM before the parameters: Load Completed and the flush have to
    for (const char* backend: {"mirror", "store"})
    {
        SECTION(backend)
        {
            CHECK(cutAfterParameters(backend, false, false) > 0);
            CHECK(cutAfterParameters(backend, true, false) > 0);
        }
    }
}

TEST_CASE("MASK0701: a power cut while the parameters in a MemMapper cross pages leaves no mixed loaded state",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    for (const char* backend: {"mirror", "flash", "store"})
    {
        SECTION(backend)
        {
            checkCutsOverPages(backend, Target::Mapper, true);
        }
    }
}

TEST_CASE("MASK0701 spi: a power cut while the parameters in a MemMapper cross pages leaves no mixed loaded state",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    // The SPI EEPROM gets Loading with the load event
    checkCutsOverPages("spi", Target::Mapper, true);
}

TEST_CASE("MASK0701 store: a power cut while the parameters in the extension cross pages leaves no mixed loaded state",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    checkCutsOverPages("store", Target::Extension, true);
}

TEST_CASE("MASK0701 flash: a power cut while the parameters cross pages leaves no mixed loaded state",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    // The page with Loading goes to the flash before the cache, shared with the extension, takes another page
    SECTION("in the extension")
    {
        checkCutsOverPages("flash", Target::Extension, true);
    }
    SECTION("in the user EEPROM")
    {
        checkCutsOverPages("flash", Target::UserEeprom, true);
    }
}

TEST_CASE("MASK0701: parameters in the user EEPROM over pages wait for the flush with the load state",
          "[mask0701][loadstate][PowerCut][no_eeprom_pointer]")
{
    for (const char* backend: {"mirror", "store"})
    {
        SECTION(backend)
        {
            checkCutsOverPages(backend, Target::UserEeprom, false);
        }
    }
}

TEST_CASE("MASK0701 measurement: flash steps of every telegram while the parameters cross pages", "[.measure]")
{
    const struct
    {
        const char* backend;
        Target target;
        const char* name;
    } setups[] = {
            {"mirror", Target::Mapper, "MemMapper"},       {"flash", Target::Mapper, "MemMapper"},
            {"spi", Target::Mapper, "MemMapper"},          {"store", Target::Mapper, "MemMapper"},
            {"flash", Target::Extension, "extension"},     {"store", Target::Extension, "extension"},
            {"mirror", Target::UserEeprom, "user EEPROM"}, {"flash", Target::UserEeprom, "user EEPROM"},
            {"store", Target::UserEeprom, "user EEPROM"},
    };
    for (const auto& setup: setups)
    {
        const BackendChoice choice(setup.backend);
        F f(pageRanges(setup.target));
        preparePages(f, setup.target);
        std::vector<unsigned int> steps;
        reloadPages(f, setup.target, true, &steps);
        // Load Start, the parameters, Load Completed, flush
        std::string parameters;
        for (size_t i = 1; i + 2 < steps.size(); i++)
        {
            if (steps[i] > 0)
            {
                parameters += " " + std::to_string(i) + ":" + std::to_string(steps[i]);
            }
        }
        printf("MASK0701 parameters over pages, %s in the %s: Load Start %u, Load Completed %u, flush %u, "
               "telegram:steps of the %zu parameter telegrams%s\n",
               setup.backend, setup.name, steps[0], steps[steps.size() - 2], steps.back(), steps.size() - 3,
               parameters.c_str());
    }
    IAP_Init_Flash(0xff);
}

TEST_CASE("MASK0701 measurement: power cuts and flash writes of a download, store against UserEepromFlash",
          "[.measure]")
{
    for (const char* backend: {"store", "flash"})
    {
        print(backend, cutEveryStep(backend));

        // Flash writes of the first download into an empty device and of a second one
        const BackendChoice choice(backend);
        F f;
        REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
        for (uint8_t variant = 0; variant < 2; variant++)
        {
            Counter counter;
            watch(f, counter);
            int calls[7];
            std::copy(std::begin(iap_calls), std::end(iap_calls), std::begin(calls));
            IAP_Emu_ResetEraseCounts();
            REQUIRE(download(f, counter, variant));

            std::string erases;
            unsigned int pages = 0;
            unsigned int maxErases = 0;
            for (unsigned int page = 0; page < FLASH_SIZE / FLASH_PAGE_SIZE; page++)
            {
                const unsigned int count = IAP_Emu_GetEraseCount(page);
                if (count > 0)
                {
                    char entry[24];
                    snprintf(entry, sizeof(entry), " 0x%04x:%u", page * FLASH_PAGE_SIZE, count);
                    erases += entry;
                    pages++;
                    maxErases = std::max(maxErases, count);
                }
            }
            printf("MASK0701 download %u %s: IAP erase sector %d, erase page %d, program %d, prepare %d; "
                   "erased pages %u, at most %u erases of one page;%s\n",
                   variant + 1, backend, iap_calls[I_ERASE] - calls[I_ERASE],
                   iap_calls[I_ERASE_PAGE] - calls[I_ERASE_PAGE], iap_calls[I_RAM2FLASH] - calls[I_RAM2FLASH],
                   iap_calls[I_PREPARE] - calls[I_PREPARE], pages, maxErases, erases.c_str());

            std::string pauses;
            for (const unsigned int steps: counter.guard.pauses)
            {
                pauses += " " + std::to_string(steps);
            }
            pauses += " | bcu:";
            for (const unsigned int steps: counter.bcuPauses)
            {
                pauses += " " + std::to_string(steps);
            }
            printf("  flash steps per pause, backend:%s\n", pauses.c_str());
        }
    }
    IAP_Init_Flash(0xff);
}
