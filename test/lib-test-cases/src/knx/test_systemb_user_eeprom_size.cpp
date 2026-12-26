/*
 * Tests of the size of the user EEPROM of System B (CMake option SBLIB_SYSTEMB_USER_EEPROM_SIZE): the load procedure of
 * a large application, saving the whole mirror in the flash again and again, and a copy that a smaller build saved.
 * The expectations follow UserEepromSYSTEMB::USER_EEPROM_SIZE, so the cases run with the default size and with a
 * larger one.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "load_state_helpers.h"
#include "../systemb_test_constants.h"
#include <iap_emu.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/internal/iap.h>
#include <cstdint>
#include <iterator>
#include <memory>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace loadStateHelpers;

namespace
{
    /// Sizes of the tables of the application that the load procedure of the ETS writes: the parameters of the
    /// application program 1 and the group object table with 277 objects of 2 octets, then the address table and the
    /// association table for ADDRESS_COUNT group addresses with one association each
    constexpr uint32_t PARAMETER_SIZE = 2008;
    constexpr uint32_t OBJECT_COUNT = 277;
    constexpr uint32_t OBJECT_TABLE_SIZE = TABLE_LENGTH_FIELD_SIZE + OBJECT_COUNT * GROUP_OBJECT_TABLE_ENTRY_SIZE;
    constexpr uint32_t ADDRESS_COUNT = 83;
    constexpr uint32_t ADDRESS_TABLE_SIZE = TABLE_LENGTH_FIELD_SIZE + ADDRESS_COUNT * ADDRESS_TABLE_ENTRY_SIZE;
    constexpr uint32_t ASSOCIATION_TABLE_SIZE = TABLE_LENGTH_FIELD_SIZE + ADDRESS_COUNT * ASSOCIATION_TABLE_ENTRY_SIZE;

    /// Mode 01h of the allocation: fill the segment with the fill octet
    constexpr uint8_t FILL_MODE = 0x01;
    /// The index of a table in the store is one less than its object index
    constexpr uint32_t TABLE_INDEX_OFFSET = 1;

    struct LoadStep
    {
        uint8_t objectIdx;
        uint32_t size;
        uint8_t fill;
    };

    /// The order of the load procedure: the application program 1 (4), the group object table (3), the address table
    /// (1) and the association table (2)
    constexpr LoadStep LOAD_STEPS[] = {
            {OBJECT_IDX_APPLICATION_PROGRAM1, PARAMETER_SIZE, 0x41},
            {OBJECT_IDX_GROUP_OBJECT_TABLE, OBJECT_TABLE_SIZE, 0x42},
            {OBJECT_IDX_ADDRESS_TABLE, ADDRESS_TABLE_SIZE, 0x43},
            {OBJECT_IDX_ASSOCIATION_TABLE, ASSOCIATION_TABLE_SIZE, 0x44},
    };

    /// The data relative allocation starts 0x400 octets behind the start of the user EEPROM (0x3700), the head in
    /// front of it is not allocated. The last octet of the user EEPROM is the mark of a valid copy in the flash and
    /// not allocated either.
    constexpr uint32_t HEAD_SIZE = 0x400;
    constexpr uint32_t VALID_COPY_MARK_SIZE = 1;
    constexpr uint32_t FIRST_ALLOCATED_OCTET = UserEepromSYSTEMB::USER_EEPROM_START + HEAD_SIZE;
    constexpr uint32_t LAST_ALLOCATED_OCTET =
            UserEepromSYSTEMB::USER_EEPROM_START + UserEepromSYSTEMB::USER_EEPROM_SIZE - VALID_COPY_MARK_SIZE - 1;

    constexpr size_t STEP_COUNT = std::size(LOAD_STEPS);

    /// The first step whose segment ends behind LAST_ALLOCATED_OCTET, STEP_COUNT if all segments fit
    constexpr size_t firstFailingStep()
    {
        uint32_t end = FIRST_ALLOCATED_OCTET;
        for (size_t step = 0; step < STEP_COUNT; step++)
        {
            end += LOAD_STEPS[step].size;
            if (end - 1 > LAST_ALLOCATED_OCTET)
            {
                return step;
            }
        }
        return STEP_COUNT;
    }

    constexpr size_t FAILING_STEP = firstFailingStep();

    constexpr uint8_t FIRST_SAVED_VALUE = 0x10;
    constexpr int SAVE_COUNT = 6;
    constexpr uint8_t OLD_COPY_VALUE = 0x5A;
    constexpr uint32_t FLASH_PROGRAM_CHUNK = 1024; //!< a copy of the user EEPROM is programmed in chunks of 1 KiB

    std::unique_ptr<SYSTEMB> startSystemB()
    {
        auto bcu = std::make_unique<SYSTEMB>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        return bcu;
    }

    UserEepromSYSTEMB& eepromOf(SYSTEMB& bcu)
    {
        return static_cast<UserEepromSYSTEMB&>(*bcu.userEeprom);
    }

    /** Start of the segment of @p step: the segments follow each other from FIRST_ALLOCATED_OCTET */
    uint32_t segmentStart(const size_t step)
    {
        uint32_t start = FIRST_ALLOCATED_OCTET;
        for (size_t previous = 0; previous < step; previous++)
        {
            start += LOAD_STEPS[previous].size;
        }
        return start;
    }

    /** Checks that the segment of @p step has its address, its size and the fill octet of its allocation */
    void checkSegment(SYSTEMB& bcu, const size_t step)
    {
        const LoadStep& loadStep = LOAD_STEPS[step];
        const uint32_t tableIdx = loadStep.objectIdx - TABLE_INDEX_OFFSET;
        const SystemBStore& store = eepromOf(bcu).store();
        CHECK(bcu.userEeprom->loadState(loadStep.objectIdx) == LS_LOADED);
        CHECK(store.tableAddr(tableIdx) == segmentStart(step));
        CHECK(store.allocationSize(tableIdx) == loadStep.size);

        std::vector<uint8_t> content(loadStep.size);
        REQUIRE(bcu.readUserMemory(segmentStart(step), content.data(), loadStep.size));
        CHECK(content == std::vector<uint8_t>(loadStep.size, loadStep.fill));
    }
} // namespace

TEST_CASE("SYSTEM B loads the tables of a large application in the order of the load procedure",
          "[systemb][userEeprom][userEepromSize]")
{
    IAP_Init_Flash(0xff);
    {
        std::unique_ptr<SYSTEMB> bcu = startSystemB();
        size_t loadedSteps = 0;
        for (const LoadStep& step: LOAD_STEPS)
        {
            REQUIRE(loadEvent(*bcu, step.objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
            const std::vector<uint8_t> allocation = dataRelativeAllocationIo(step.size, FILL_MODE, step.fill);
            if (loadedSteps == FAILING_STEP)
            {
                // the segment of this step is the first one that ends behind the last allocated octet
                CHECK(loadEvent(*bcu, step.objectIdx, allocation) == LS_ERROR);
                CHECK(bcu->userEeprom->loadState(step.objectIdx) == LS_ERROR);
                CHECK(eepromOf(*bcu).store().errorCode(step.objectIdx - TABLE_INDEX_OFFSET) ==
                      ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY);
                return;
            }
            REQUIRE(loadEvent(*bcu, step.objectIdx, allocation) == LS_LOADING);
            REQUIRE(loadEvent(*bcu, step.objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
            loadedSteps++;
        }
        for (size_t step = 0; step < loadedSteps; step++)
        {
            checkSegment(*bcu, step);
        }
        flushFromLoop(*bcu);
    }

    // the content survives the restart: a new device reads the copy in the flash
    std::unique_ptr<SYSTEMB> restarted = startSystemB();
    for (size_t step = 0; step < STEP_COUNT; step++)
    {
        checkSegment(*restarted, step);
    }
}

TEST_CASE("SYSTEM B saves the whole user EEPROM in a flash sector again and again",
          "[systemb][userEeprom][userEepromSize]")
{
    constexpr uint32_t FIRST_OCTET = FIRST_ALLOCATED_OCTET;
    constexpr uint32_t LAST_OCTET = LAST_ALLOCATED_OCTET;
    IAP_Init_Flash(0xff);
    for (int save = 0; save < SAVE_COUNT; save++)
    {
        UserEepromSYSTEMB eeprom; // reads the copy of the save before
        if (save > 0)
        {
            const auto previous = static_cast<uint8_t>(FIRST_SAVED_VALUE + save - 1);
            CHECK(eeprom.getUInt8(FIRST_OCTET) == previous);
            CHECK(eeprom.getUInt8(LAST_OCTET) == previous);
        }
        const auto value = static_cast<uint8_t>(FIRST_SAVED_VALUE + save);
        REQUIRE(eeprom.store().write(FIRST_OCTET, &value, 1));
        REQUIRE(eeprom.store().write(LAST_OCTET, &value, 1));
        REQUIRE(eeprom.writeUserEeprom());
        delete[] eeprom.mirror();
    }

    UserEepromSYSTEMB restored;
    const auto lastValue = static_cast<uint8_t>(FIRST_SAVED_VALUE + SAVE_COUNT - 1);
    CHECK(restored.getUInt8(FIRST_OCTET) == lastValue);
    CHECK(restored.getUInt8(LAST_OCTET) == lastValue);
    delete[] restored.mirror();
}

TEST_CASE("SYSTEM B starts empty with a copy that a build with a smaller user EEPROM saved",
          "[systemb][userEeprom][userEepromSize]")
{
    // The copy of a build with the default size: its octets from the start, the mark of a valid copy as the last
    // octet of the copy, behind it the erased flash of the sector
    constexpr uint32_t OLD_SIZE = UserEepromSYSTEMB::USER_EEPROM_SIZE_DEFAULT;
    constexpr uint8_t VALID_COPY_MARK = 0;
    std::vector<uint8_t> oldCopy(OLD_SIZE, OLD_COPY_VALUE);
    oldCopy[OLD_SIZE - 1] = VALID_COPY_MARK;
    IAP_Init_Flash(0xff);
    uint8_t* const sector = FLASH_BASE_ADDRESS + iapFlashSize() - FLASH_SECTOR_SIZE;
    for (uint32_t offset = 0; offset < OLD_SIZE; offset += FLASH_PROGRAM_CHUNK)
    {
        REQUIRE(iapProgram(sector + offset, oldCopy.data() + offset, FLASH_PROGRAM_CHUNK) == IAP_SUCCESS);
    }

    UserEepromSYSTEMB eeprom;
    const uint32_t octetInCopy = FIRST_ALLOCATED_OCTET;
    if (UserEepromSYSTEMB::USER_EEPROM_SIZE == OLD_SIZE)
    {
        CHECK(eeprom.getUInt8(octetInCopy) == OLD_COPY_VALUE); // the same size reads the copy
        delete[] eeprom.mirror();
        return;
    }

    // a larger size does not take it over: the last octet of the larger mirror is not the mark
    std::vector<uint8_t> content(eeprom.size());
    REQUIRE(eeprom.read(eeprom.startAddr(), content.data(), eeprom.size()));
    CHECK(content == std::vector<uint8_t>(eeprom.size(), 0));
    delete[] eeprom.mirror();

    // and a download of the tables works
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    for (const LoadStep& step: LOAD_STEPS)
    {
        CHECK(bcu->userEeprom->loadState(step.objectIdx) == LS_UNLOADED);
    }
    const auto table = static_cast<uint16_t>(FIRST_ALLOCATED_OCTET);
    download(*bcu, OBJECT_IDX_ADDRESS_TABLE, table);
    CHECK(bcu->userEeprom->loadState(OBJECT_IDX_ADDRESS_TABLE) == LS_LOADED);
}
