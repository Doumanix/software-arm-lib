/*
 * Tests for the flush errors of the user EEPROM and the interface of its backends (userEepromBackend.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <catch.hpp> // If possible, include catch.hpp as last header

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "test_user_eeprom.h"
#include "../fatal_error_throws.h"
#include <iap_emu.h>
#include <protocol.h> // grants access to private and protected members of the bcu classes
#include <sblib/eib/bcu1.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userEepromBackend.h>
#include <sblib/timer.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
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
    /** Memory_Write of one byte to @p address, without the transport layer */
    bool memoryWrite(BcuDefault& bcu, const int address, uint8_t value)
    {
        return bcu.processApciMemoryWritePDU(address, &value, 1);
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

    /** Download of the table @p objectIdx at @p table like ETS, every step succeeds */
    void download(BCU2& bcu, const uint8_t objectIdx, const uint16_t table)
    {
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        CHECK(loadEvent(bcu, objectIdx, taskSegmentIo(table)) == LS_LOADING);
        CHECK(memoryWrite(bcu, table, 0x01));
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    }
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

namespace
{
    using F = Mask0701Fixture;

    /**
     * A byte of the application in the user EEPROM. On the page of the load states (offset 0x370 - 0x300,
     * userEepromBCU2.h loadStateOffset, userEepromMASK0701.h fieldsShiftMask0701; pages of FLASH_PAGE_SIZE,
     * platform.h): UserEepromFlash keeps one page in its cache and can't change the page while a flush fails.
     */
    constexpr uint32_t PARAMETER = F::USER_EEPROM_FIRST + 0x20;
    /** DMP_LoadStateMachineRead_RCo_Mem reads the load states here (mask0701.h LOAD_STATE_ADDR) */
    constexpr uint32_t LOAD_STATE_ADDRESS = 0xB6E9;
    constexpr uint32_t ONE_SECOND = 1000;    //!< in ms, long enough for the write delays of a few flushes
    constexpr uint32_t TEN_MINUTES = 600000; //!< in ms, long enough for any repetition

    /** Ends the write failures also when a REQUIRE ends the test early, the next tests need a working memory */
    struct WriteFailureReset
    {
        ~WriteFailureReset()
        {
            iap_fail_all = false;
            iap_fail_countdown = 0;
            F::spiChip().ignoreWriteEnable = false;
            F::spiChip().stuckInWriteCycle = false;
        }
    };

    /** Writing the user EEPROM fails from now on: the flash, or the SPI chip with the SPI backend */
    void failWrites()
    {
        if (F::spiBackend())
        {
            F::spiChip().ignoreWriteEnable = true;
        }
        else
        {
            iap_fail_all = true;
        }
    }

    /** Memory_Write after @ref failWrites: the SPI chip fails in this write (failHardInDebug()), the mirror takes it */
    void memoryWriteWhileFailing(F& f, const uint32_t address, const std::vector<uint8_t>& data)
    {
        int failedWrites = 0;
        if (F::spiBackend())
        {
            failedWrites = 1;
        }
        static_cast<void>(FAILS_HARD_IN_DEBUG_TIMES(failedWrites, f.memoryWrite(address, data)));
    }

    /** mask07xx::loopUntil() while every flush fails: the handling of each one ends in failHardInDebug() */
    std::vector<uint32_t> loopUntilFlushesFail(F& f, mask07xx::FlushTimes& flushes, const uint32_t end)
    {
        ExpectFailHardInDebug failedFlushes; // not const: fatalError() counts in it
        const std::vector<uint32_t> times = mask07xx::loopUntil(f, flushes, end);
        CHECK(failedFlushes.calls == failHardCallsInDebug(static_cast<int>(times.size())));
        return times;
    }

    /** Load state in the response to a load event over PID_LOAD_STATE_CONTROL (DMP_LoadStateMachineWrite_RCo_IO) */
    uint8_t loadEventIo(F& f, const uint8_t objectIdx, const uint8_t loadControl)
    {
        const F::ReadResult response =
                f.propertyWrite(objectIdx, PID_LOAD_STATE_CONTROL, mask07xx::loadControlIo(loadControl));
        REQUIRE(response.count == 1);
        REQUIRE(response.data.size() == 1);
        return response.data[0];
    }

    /** Load state as a management client reads it, with A_PropertyValue_Read and with A_Memory_Read; both agree */
    uint8_t readLoadState(F& f, const uint8_t objectIdx)
    {
        const F::ReadResult property = f.propertyRead(objectIdx, PID_LOAD_STATE_CONTROL);
        REQUIRE(property.data.size() == 1);
        CHECK(f.memoryRead(LOAD_STATE_ADDRESS + objectIdx, 1).data == property.data);
        return property.data[0];
    }

    /** The tables are loaded, the application is loading again; all of it is stored */
    void loadingApplication(F& f)
    {
        f.downloadTables();
        REQUIRE(loadEventIo(f, OT_APPLICATION, LC_START_LOADING) == LS_LOADING);
        mask07xx::flush(f);
    }
}

// KNX 03_05_01 4.23.2.3.2: the Load State Machine goes to Error at an error, also an internal one of the device.
// 4.23.1, 4.23.2.2: the load state is kept in non-volatile memory, so is Error. 4.23.2.3.3 Table 94: Error stays
// Error at a restart.
TEST_CASE("MASK0701: a failed flush while loading sets the load state Error and stores it",
          "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const char* const name = GENERATE("mirror", "flash");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    loadingApplication(f);
    f.bcu->setUsrCallback(&flushes);

    iap_fail_countdown = 1; // the next write of the flash fails, the following ones work
    f.memoryWrite(PARAMETER, {0xA5});
    const std::vector<uint32_t> times = FAILS_HARD_IN_DEBUG(mask07xx::loopUntil(f, flushes, millis() + ONE_SECOND));
    CHECK(times.size() == 2); // the failed flush, then the one of Error
    CHECK_FALSE(f.bcu->userEeprom->isModified());
    CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    CHECK(readLoadState(f, OT_ADDR_TABLE) == LS_LOADED); // not loading: unchanged
    f.bcu->setUsrCallback(nullptr);

    f.restart();
    CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    CHECK(readLoadState(f, OT_ADDR_TABLE) == LS_LOADED);
}

// KNX 03_05_01 4.23.2.3.2, 4.23.1. Table 94 (4.23.2.3.3) allows Loading after the restart.
TEST_CASE("MASK0701: Error that can't be stored is kept in RAM until a restart",
          "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const char* const name = GENERATE("mirror", "spi");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    loadingApplication(f);
    f.bcu->setUsrCallback(&flushes);

    failWrites();
    memoryWriteWhileFailing(f, PARAMETER, {0xA5});
    const std::vector<uint32_t> times = loopUntilFlushesFail(f, flushes, millis() + ONE_SECOND);
    if (F::spiBackend())
    {
        // A failed chip reads as zeros (userEepromBCU2.h, loadState), the loop finds no load state Loading.
        // The next load event can't be written: an error during the load process.
        REQUIRE(f.spiUserEeprom->failed());
        CHECK(times.size() == 1);
        CHECK(FAILS_HARD_IN_DEBUG(loadEventIo(f, OT_APPLICATION, LC_LOAD_COMPLETED)) == LS_ERROR);
    }
    else
    {
        CHECK(times.size() == 2); // the flush of Error fails as well
    }
    CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    CHECK(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_ERROR);
    CHECK_FALSE(f.bcu->applicationRunning());
    CHECK(mask07xx::loopUntil(f, flushes, millis() + TEN_MINUTES).empty());
    CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    f.bcu->setUsrCallback(nullptr);

    iap_fail_all = false;
    F::spiChip().ignoreWriteEnable = false;
    f.restart();
    CHECK(readLoadState(f, OT_APPLICATION) == LS_LOADING); // the stored load state
    CHECK(readLoadState(f, OT_ADDR_TABLE) == LS_LOADED);
}

// KNX 03_05_01 4.23.2.3.1 Table 92: only in Loaded the data are valid; 4.23.2.3.2: Error at an error during the
// load process.
TEST_CASE("MASK0701: a Load Completed after a failed flush is answered with Error",
          "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const char* const name = GENERATE("mirror", "flash");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    loadingApplication(f);
    f.bcu->setUsrCallback(&flushes);

    if (F::flashBackend())
    {
        // The parameters in the extension of the user memory (the MemMapper range in the flash) can't be made
        // persistent at the Load Completed; the user EEPROM can be written
        REQUIRE(f.extension != nullptr);
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        iap_fail_countdown = 1;
    }
    else
    {
        // the RAM mirror flushes the parameters in the loop, before the Load Completed
        iap_fail_countdown = 1;
        f.memoryWrite(PARAMETER, {0xA5});
        static_cast<void>(FAILS_HARD_IN_DEBUG(mask07xx::loopUntil(f, flushes, millis() + ONE_SECOND)));
    }
    int failedWrites = 0; // the mirror failed before, the extension can't be made persistent now
    if (F::flashBackend())
    {
        failedWrites = 1;
    }
    CHECK(FAILS_HARD_IN_DEBUG_TIMES(failedWrites, loadEventIo(f, OT_APPLICATION, LC_LOAD_COMPLETED)) == LS_ERROR);
    CHECK(iap_fail_countdown == 0);
    CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    CHECK_FALSE(f.bcu->applicationRunning());
    f.bcu->setUsrCallback(nullptr);
}

// KNX 03_05_01 4.23.2.3.3 Table 94: from Error only Unload leads (over Unloading) to Unloaded; Start Loading,
// Load Completed and Additional Load Controls leave Error.
TEST_CASE("MASK0701: only Unload leaves the load state Error", "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const char* const name = GENERATE("mirror", "spi");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    loadingApplication(f);
    f.bcu->setUsrCallback(&flushes);

    failWrites();
    memoryWriteWhileFailing(f, PARAMETER, {0xA5});
    loopUntilFlushesFail(f, flushes, millis() + ONE_SECOND);
    if (F::spiBackend())
    {
        // see the test case above
        REQUIRE(FAILS_HARD_IN_DEBUG(loadEventIo(f, OT_APPLICATION, LC_LOAD_COMPLETED)) == LS_ERROR);
    }
    else
    {
        iap_fail_all = false; // the flash works again, Error is stored with the next change
    }
    REQUIRE(readLoadState(f, OT_APPLICATION) == LS_ERROR);

    CHECK(loadEventIo(f, OT_APPLICATION, LC_START_LOADING) == LS_ERROR);
    std::vector<uint8_t> taskSegment = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
    taskSegment[1] = ST_ALLOC_ABS_TASK_SEG;
    taskSegment[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET] = HIGH_BYTE(F::COM_TABLE);
    taskSegment[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = lowByte(F::COM_TABLE);
    const F::ReadResult additional = f.propertyWrite(OT_APPLICATION, PID_LOAD_STATE_CONTROL, taskSegment);
    CHECK(additional.data == std::vector<uint8_t>{LS_ERROR});
    CHECK(loadEventIo(f, OT_APPLICATION, LC_LOAD_COMPLETED) == LS_ERROR);
    CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);

    if (F::spiBackend())
    {
        // Unloaded can't be written to the failed chip
        CHECK(FAILS_HARD_IN_DEBUG(loadEventIo(f, OT_APPLICATION, LC_UNLOAD)) == LS_ERROR);
        CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    }
    else
    {
        CHECK(loadEventIo(f, OT_APPLICATION, LC_UNLOAD) == LS_UNLOADED);
        CHECK(readLoadState(f, OT_APPLICATION) == LS_UNLOADED);
        CHECK(loadEventIo(f, OT_APPLICATION, LC_START_LOADING) == LS_LOADING);
    }
    f.bcu->setUsrCallback(nullptr);
}

// The KNX specification knows no rejection of later writes after a failed one: KNX 03_03_07 3.5.4 (A_Memory_Write)
// and 3.4.4.2 (A_PropertyValue_Write) answer a write by what it wrote.
TEST_CASE("MASK0701: after a failed flush later writes of the user EEPROM aren't rejected",
          "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const char* const name = GENERATE("mirror", "flash");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    mask07xx::flush(f);
    f.bcu->setUsrCallback(&flushes);

    iap_fail_all = true;
    f.memoryWrite(PARAMETER, {0xA5});
    REQUIRE(FAILS_HARD_IN_DEBUG(mask07xx::loopUntil(f, flushes, millis() + ONE_SECOND)).size() == 1);
    REQUIRE(f.bcu->userEeprom->isModified());

    CHECK(mask07xx::memoryWriteResponseCount(f, PARAMETER + 1, {0x5A}) == 1);
    const F::ReadResult property = f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x12, 0x34});
    CHECK(property.count == 1);
    CHECK(property.data == std::vector<uint8_t>{0x12, 0x34});

    iap_fail_all = false;
    CHECK(mask07xx::loopUntil(f, flushes, millis() + ONE_SECOND).size() == 1); // the writes were a change
    CHECK_FALSE(f.bcu->userEeprom->isModified());
    CHECK(F::flashByte(PARAMETER) == 0xA5);
    CHECK(F::flashByte(PARAMETER + 1) == 0x5A);
    f.bcu->setUsrCallback(nullptr);
}

// The KNX specification knows no repetition of a failed write; the next change of the user memory writes again.
TEST_CASE("MASK0701: the loop doesn't repeat a failed flush without a change", "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const char* const name = GENERATE("mirror", "spi");
    mask07xx::BackendChoice backend(name);
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    mask07xx::flush(f);
    f.bcu->setUsrCallback(&flushes);

    failWrites();
    memoryWriteWhileFailing(f, PARAMETER, {0xA5});
    REQUIRE(f.bcu->userEeprom->isModified()); // the SPI chip may have taken a part
    CHECK(loopUntilFlushesFail(f, flushes, millis() + TEN_MINUTES).size() == 1);

    static_cast<void>(f.bcu->userEeprom->setUInt8(PARAMETER, 0xA5)); // unchanged, like the application writes it
    CHECK(mask07xx::loopUntil(f, flushes, millis() + TEN_MINUTES).empty());

    memoryWriteWhileFailing(f, PARAMETER + 1, {0x5A});
    if (F::spiBackend())
    {
        CHECK(mask07xx::loopUntil(f, flushes, millis() + TEN_MINUTES).empty()); // a failed chip takes no change
    }
    else
    {
        CHECK(loopUntilFlushesFail(f, flushes, millis() + TEN_MINUTES).size() == 1);
    }
    f.bcu->setUsrCallback(nullptr);
}

// KNX 03_03_07 3.5.4: A_Memory_Write in verify mode answers a failed write with number 0 and no data.
TEST_CASE("MASK0701: a failed write to the extension of the user memory is answered with number 0",
          "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    mask07xx::BackendChoice backend("spi");
    F f;
    REQUIRE(f.extension != nullptr); // the MemMapper range is an extension in the chip
    CHECK(mask07xx::memoryWriteResponseCount(f, F::MAPPER_START, {0x11}) == 1);

    F::spiChip().ignoreWriteEnable = true;
    CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(f, F::MAPPER_START + 1, {0x22})) == 0);
}

// KNX 03_05_01 4.23.2.3.2: a write that fails during the load process is an error, the Load State Machine goes to
// Error. KNX 03_03_07 3.5.4 and 3.4.4.2: the response tells the failure (number 0, no elements). A write rejected for
// its address or its elements is no failed write.
TEST_CASE("MASK0701: a failed write while loading sets the load state Error", "[userEeprom][backend][loadStateError]")
{
    const WriteFailureReset reset;
    const std::string write = GENERATE("extension", "user EEPROM", "property");
    const bool extension = (write == "extension");
    const char* name = "store";
    if (extension)
    {
        name = "spi"; // the extension is a backend of its own in the chip, the user EEPROM can still be read
    }
    mask07xx::BackendChoice backend(name);
    F f;
    loadingApplication(f);

    constexpr uint32_t OUTSIDE_OF_EVERY_MEMORY = F::MAPPER_END + 0x100; // behind the last memory of the fixture
    constexpr uint8_t MISSING_ELEMENT = 2; // the properties of the property tables have one element
    CHECK(mask07xx::memoryWriteResponseCount(f, OUTSIDE_OF_EVERY_MEMORY, {0x01}) == 0);
    CHECK(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x12, 0x34}, 1, MISSING_ELEMENT).count == 0);
    REQUIRE(readLoadState(f, OT_APPLICATION) == LS_LOADING);

    if (extension)
    {
        F::spiChip().ignoreWriteEnable = true; // the extension in the chip fails in this write
        CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(f, F::MAPPER_START, {0x11})) == 0);
        // Error can't be written to the same chip either: kept in RAM, the failed chip reads the other states as 0
        CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
    }
    else
    {
        // the store fails at a flush outside of the loop, a later write fails at once (EepromPageStore::State::Fail)
        REQUIRE(f.bcu->userEeprom->setUInt8(PARAMETER + 1, 0x77)); // a change by the application
        iap_fail_all = true;
        REQUIRE_FALSE(f.bcu->flushUserMemory(UsrCallbackType::flash));
        iap_fail_all = false;
        REQUIRE(readLoadState(f, OT_APPLICATION) == LS_LOADING);
        if (write == "user EEPROM")
        {
            CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(f, PARAMETER, {0x5A})) == 0);
        }
        else
        {
            CHECK(FAILS_HARD_IN_DEBUG(f.propertyWrite(OT_DEVICE, PID_SERVICE_CONTROL, {0x12, 0x34})).count == 0);
        }
        CHECK(readLoadState(f, OT_APPLICATION) == LS_ERROR);
        CHECK(readLoadState(f, OT_ADDR_TABLE) == LS_LOADED); // not loading: unchanged
    }
}

namespace
{
    /** DPT_ErrorClass_System (KNX 03_07_02 20.011): no fault and general device fault (propertiesSYSTEMB.cpp) */
    constexpr uint8_t ERROR_CODE_NO_FAULT = 0;
    constexpr uint8_t ERROR_CODE_GENERAL_DEVICE_FAULT = 1;
    constexpr uint16_t SYSTEMB_EXTENSION_START = 0x7000; //!< behind the user EEPROM of System B (0x3300-0x3EFF)
    constexpr uint16_t SYSTEMB_EXTENSION_SIZE = 0x100;
    /** A table in the allocation range of System B (UserEepromSYSTEMB::allocationStart, 0x3700) */
    constexpr uint16_t SYSTEMB_TABLE = 0x3700;

    /**
     * PID_ERROR_CODE (KNX 03_05_01 4.2.28) of an interface object with A_PropertyValue_Read, like a management client;
     * the telegram as in Mask0701Fixture::propertyRead()
     */
    uint8_t readErrorCode(BCU2& bcu, const uint8_t objectIdx)
    {
        uint8_t telegram[32] = {};
        uint8_t sendBuffer[32] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[8] = objectIdx;
        telegram[9] = PID_ERROR_CODE;
        telegram[10] = 1 << 4; // one element
        telegram[11] = 1;      // start index
        REQUIRE(bcu.processApci(APCI_PROPERTY_VALUE_READ_PDU, telegram, 12, sendBuffer));
        REQUIRE((sendBuffer[5] & 0x0f) == 6); // the property header and one octet
        return sendBuffer[12];
    }

    /** A System B with the user EEPROM in RAM and the flash (no backend, see the test case above) */
    std::unique_ptr<SYSTEMB> startSystemB()
    {
        auto bcu = std::make_unique<SYSTEMB>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu->userEeprom->backend() == nullptr);
        return bcu;
    }
}

// KNX 03_05_01 4.23.2.3.2: a failed write during the load process is an error, the load state machines in Loading go
// to Error (BCU2::userMemoryWriteFailed()). 4.2.28: PID_ERROR_CODE tells the reason; System B sets 1, general device
// fault (03_07_02 20.011, interpretation, propertiesSYSTEMB.cpp). It is stored like the load state (4.23.1).
TEST_CASE("SYSTEM B: a failed flush while loading sets PID_ERROR_CODE 1", "[userEeprom][loadStateError][systemB]")
{
    const WriteFailureReset reset;
    IAP_Init_Flash(0xff);
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
    REQUIRE(loadEvent(*bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);

    iap_fail_all = true;
    FAILS_HARD_IN_DEBUG(bcu->flushUserMemoryFromLoop(false));
    iap_fail_all = false;
    CHECK(bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_ERROR);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED); // not loading: unchanged
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);

    // the code was kept in RAM, the next flush stores it with the load state
    REQUIRE(bcu->flushUserMemory(UsrCallbackType::flash));
    bcu.reset();
    bcu = startSystemB();
    CHECK(bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_ERROR);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);
}

namespace
{
    /**
     * Load event of DMP_LoadStateMachineWrite_RCo_Mem (KNX 03_05_02 3.28.2): Memory_Write to
     * MASK0701::LOAD_CONTROL_ADDR, the way to BCU2::storeLoadState() for System B (mask0701.cpp,
     * processApciMemoryWritePDU)
     *
     * @return the load state afterwards
     */
    uint8_t loadEventMem(SYSTEMB& bcu, const uint8_t objectIdx, const uint8_t loadControl)
    {
        uint8_t data[DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_LENGTH] = {};
        data[0] = static_cast<uint8_t>((objectIdx << 4) | loadControl);
        REQUIRE(bcu.processApciMemoryWritePDU(MASK0701::LOAD_CONTROL_ADDR, data, sizeof(data)));
        return bcu.userEeprom->loadState(objectIdx);
    }
}

// BCU2::storeLoadState(): the user memory can't be written for a load event, the object goes to Error with the code 1;
// only Unload leaves Error and clears the code (03_05_01 4.2.28, 4.23.2.3.3 Table 94). The extension of the user
// memory is the part that fails (bcu2.cpp, storeLoadState), System B keeps the user EEPROM in RAM.
TEST_CASE("SYSTEM B: a load event that can't be stored sets PID_ERROR_CODE 1, Unload clears it",
          "[userEeprom][loadStateError][systemB]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;

    SECTION("Load Completed of an object in Loading")
    {
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, taskSegmentIo(SYSTEMB_TABLE)) == LS_LOADING);
        REQUIRE(memoryWrite(*bcu, SYSTEMB_TABLE, 0x01));
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEventMem(*bcu, OT_ADDR_TABLE, LC_LOAD_COMPLETED)) == LS_ERROR);
    }

    SECTION("Start Loading of an object in Loaded")
    {
        // not in Loading: BCU2::userMemoryWriteFailed() doesn't touch it, SYSTEMB::loadStateWriteFailed() sets the code
        download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEventMem(*bcu, OT_ADDR_TABLE, LC_START_LOADING)) == LS_ERROR);
    }

    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_NO_FAULT);

    backend.failFlush = false;
    CHECK(loadEventMem(*bcu, OT_ADDR_TABLE, LC_UNLOAD) == LS_UNLOADED);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);
}

// DMP_LoadStateMachineWrite_RCo_IO (KNX 03_05_02 3.28.3) is stored by BCU2::storeLoadState() like RCo_Mem above
// (propertiesSYSTEMB.cpp, propertyValueWriteTelegram); the response holds the stored state (03_03_07 3.4.4.2).
TEST_CASE("SYSTEM B: a load event over PID_LOAD_STATE_CONTROL that can't be stored is answered with Error",
          "[userEeprom][loadStateError][systemB]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;
    const uint8_t assocTableState = bcu->userEeprom->loadState(OT_ASSOC_TABLE);

    SECTION("Load Completed of an object in Loading")
    {
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, taskSegmentIo(SYSTEMB_TABLE)) == LS_LOADING);
        REQUIRE(memoryWrite(*bcu, SYSTEMB_TABLE, 0x01));
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)))
              == LS_ERROR);
    }

    SECTION("Start Loading of an object in Loaded")
    {
        download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)))
              == LS_ERROR);
    }

    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_ERROR);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(bcu->userEeprom->loadState(OT_ASSOC_TABLE) == assocTableState);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_NO_FAULT);

    backend.failFlush = false;
    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)) == LS_UNLOADED);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);
}

// BCU2::storeLoadState() makes the extension of the user memory persistent before the load state (bcu2.cpp), also for
// DMP_LoadStateMachineWrite_RCo_IO.
TEST_CASE("SYSTEM B: Load Completed over PID_LOAD_STATE_CONTROL stores the extension before the load state",
          "[userEeprom][systemB]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;
    constexpr uint16_t GROUP_ADDRESS = 0x0901;
    // address table of System B: 2 octets count, then the group addresses, no individual address
    // (addr_tablesSYSTEMB.h, KNX 03_05_01 4.16.8.2.4)
    const std::vector<uint8_t> addressTable = {0x00, 0x01, HIGH_BYTE(GROUP_ADDRESS), lowByte(GROUP_ADDRESS)};

    REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, taskSegmentIo(SYSTEMB_TABLE)) == LS_LOADING);
    for (size_t i = 0; i < addressTable.size(); i++)
    {
        REQUIRE(memoryWrite(*bcu, static_cast<int>(SYSTEMB_TABLE + i), addressTable[i]));
    }
    REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
    REQUIRE(extension.isModified());

    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    CHECK_FALSE(extension.isModified());
    CHECK(backend.flushes == 1);
    // secures the behaviour, not the fix: AddrTablesSYSTEMB::indexOfAddr() reads the user memory, there is no RAM copy
    CHECK(bcu->addrTables->indexOfAddr(GROUP_ADDRESS) == 1);
}

namespace
{
    /**
     * User EEPROM of System B that rejects the writes to [rejectStart, rejectEnd), like a backend that can't write
     * (UserEeprom::writeBlock() returns false). System B takes no UserEepromBackend (see the test case "System B keeps
     * the RAM mirror of the user EEPROM"), so the rejection sits below the Memory API.
     */
    class RejectingUserEeprom final : public UserEepromSYSTEMB
    {
    public:
        /** Rejects every write that touches one of the @p length octets from @p start */
        void rejectWrites(const uint32_t start, const uint32_t length)
        {
            rejectStart = start;
            rejectEnd = start + length;
        }

        int rejectedWrites = 0; //!< writes rejected so far

    protected:
        [[nodiscard]] bool writeBlock(const uint32_t address, const uint8_t* src, const uint32_t count) override
        {
            if ((address < rejectEnd) && (address + count > rejectStart))
            {
                rejectedWrites++;
                return false;
            }
            return UserEepromSYSTEMB::writeBlock(address, src, count);
        }

    private:
        uint32_t rejectStart = 0;
        uint32_t rejectEnd = 0;
    };

    class RejectingSystemB final : public SYSTEMB
    {
    public:
        explicit RejectingSystemB(RejectingUserEeprom* eeprom) :
            SYSTEMB(new UserRamSYSTEMB(), eeprom, new ComObjectsSYSTEMB(this), new AddrTablesSYSTEMB(this),
                    new PropertiesSYSTEMB(this))
        {}
    };

    /** System B with a @ref RejectingUserEeprom; the address table is in Loading, the group object table Unloaded */
    struct RejectingFixture
    {
        RejectingUserEeprom* const eeprom = new RejectingUserEeprom(); // the bcu deletes it
        RejectingSystemB bcu{eeprom};

        RejectingFixture()
        {
            IAP_Init_Flash(0xff);
            bcu.begin(0x004c, 0x03f2, 0x10);
            REQUIRE(bcu.userEeprom->backend() == nullptr);
            REQUIRE(loadEvent(bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
            REQUIRE(bcu.userEeprom->loadState(ObjectIdxGroupObjectTable) == LS_UNLOADED);
        }

        /** Address of the value of a property in the user EEPROM */
        uint32_t propertyAddress(const uint8_t objectIdx, const PropertyID propertyId)
        {
            const PropertyDef* def = bcu.properties->propertyDef(objectIdx, propertyId);
            REQUIRE(def != nullptr);
            REQUIRE(def->valueMemory(&bcu) == bcu.userEeprom);
            return def->valueAddress(&bcu);
        }

        /**
         * KNX 03_05_01 4.23.2.3.2: the failed write is an error during the load process, the load state machines in
         * Loading go to Error; 4.2.28 and 03_07_02 20.011: their PID_ERROR_CODE is 1 (general device fault, see
         * propertiesSYSTEMB.cpp). An object that is not in Loading keeps its state and code.
         *
         * @param code PID_ERROR_CODE of @p objectIdx: 1, or the cause its load event set before the write failed
         */
        void checkLoadingObjectsInError(const uint8_t objectIdx, const uint8_t code = ERROR_CODE_GENERAL_DEVICE_FAULT)
        {
            CHECK(eeprom->rejectedWrites > 0);
            CHECK(bcu.userEeprom->loadState(objectIdx) == LS_ERROR);
            CHECK(readErrorCode(bcu, objectIdx) == code);
            CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_ERROR);
            CHECK(readErrorCode(bcu, OT_ADDR_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
            CHECK(bcu.userEeprom->loadState(ObjectIdxGroupObjectTable) == LS_UNLOADED);
            CHECK(readErrorCode(bcu, ObjectIdxGroupObjectTable) == ERROR_CODE_NO_FAULT);
        }
    };

    /** Additional Load Control with the data relative allocation (KNX 03_05_03 3.5.1.2) of @p size octets */
    std::vector<uint8_t> dataRelativeAllocationIo(const uint32_t size, const uint8_t mode, const uint8_t fill)
    {
        std::vector<uint8_t> data = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
        data[1] = ST_DATA_RELATIVE_ALLOCATION;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 0] = static_cast<uint8_t>(size >> 24);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = static_cast<uint8_t>(size >> 16);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 2] = static_cast<uint8_t>(size >> 8);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 3] = static_cast<uint8_t>(size);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 4] = mode;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 5] = fill;
        return data;
    }
}

// KNX 03_05_03 3.5.1.2: the data relative allocation sets the table reference and the size of the segment, the mode 01h
// fills it. A write of it that fails is an error during the load process (03_05_01 4.23.2.3.2): the response holds
// Error.
TEST_CASE("SYSTEM B: a failed write of the data relative allocation sets the load state Error",
          "[userEeprom][loadStateError][systemB]")
{
    RejectingFixture f;
    constexpr uint8_t FILL_MODE = 0x01;
    constexpr uint8_t FILL_BYTE = 0xA5;
    // DPT_ErrorClass_System (KNX 03_07_02 20.011)
    constexpr uint8_t ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY = 6;
    constexpr uint8_t ERROR_CODE_MEMORY_ALLOCATION_SIZE_ZERO = 8;
    uint32_t size = 0x10;
    uint8_t code = ERROR_CODE_GENERAL_DEVICE_FAULT;
    REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);

    SECTION("table reference")
    {
        f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);
    }

    SECTION("MCB")
    {
        f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_MCB_TABLE), UserEepromSYSTEMB::mcbElementSize);
    }

    SECTION("fill byte")
    {
        // the first segment starts at the begin of the allocation range
        f.eeprom->rejectWrites(UserEepromSYSTEMB::allocationStart, 1);
    }

    // The size 0 and a segment that doesn't fit end in Error with their own code (03_05_01 4.2.28), the table
    // reference is set to 0 (03_05_03 3.5.1.2). That write fails afterwards, while the load event cleans up: the code
    // of the load event stays.
    SECTION("table reference set to 0 after the size 0")
    {
        size = 0;
        code = ERROR_CODE_MEMORY_ALLOCATION_SIZE_ZERO;
        f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);
    }

    SECTION("table reference set to 0 after a segment that doesn't fit")
    {
        size = UserEepromSYSTEMB::allocationEnd - UserEepromSYSTEMB::allocationStart + 1;
        code = ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY;
        f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);
    }

    CHECK(FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OT_ASSOC_TABLE, dataRelativeAllocationIo(size, FILL_MODE, FILL_BYTE)))
          == LS_ERROR);
    f.checkLoadingObjectsInError(OT_ASSOC_TABLE, code);
}

// KNX 03_03_07 3.4.4.2: A_PropertyValue_Write answers a write that fails with no elements (nr_of_elem 0). In the user
// EEPROM a failed write during the load process is an error (03_05_01 4.23.2.3.2), like for MASK0701 above.
TEST_CASE("SYSTEM B: a failed write of a property while loading sets the load state Error",
          "[userEeprom][loadStateError][systemB]")
{
    RejectingFixture f;
    REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    uint8_t objectIdx = OT_DEVICE;
    PropertyID propertyId = PID_ROUTING_COUNT;
    std::vector<uint8_t> value;

    SECTION("PID_MCB_TABLE, writable in Loading (4.2.27)")
    {
        objectIdx = OT_ASSOC_TABLE;
        propertyId = PID_MCB_TABLE;
        value = {0x00, 0x00, 0x00, 0x10, 0x00, 0x30, 0x00, 0x00}; // size 16, CRC control 0, access 30h, CRC 0
    }

    SECTION("PID_PROGRAM_VERSION, an array")
    {
        objectIdx = ObjectIdxApplicationProgram1;
        propertyId = PID_PROGRAM_VERSION;
        value = {0x00, 0x4C, 0x12, 0x34, 0x56};
    }

    SECTION("PID_PEI_TYPE, a number")
    {
        objectIdx = ObjectIdxApplicationProgram1;
        propertyId = PID_PEI_TYPE;
        value = {0x02};
    }

    SECTION("PID_ROUTING_COUNT of the device object, stored converted (4.3.2)")
    {
        value = {0x50};
    }

    f.eeprom->rejectWrites(f.propertyAddress(objectIdx, propertyId), static_cast<uint32_t>(value.size()));
    const Mask0701Fixture::ReadResult response =
            FAILS_HARD_IN_DEBUG(propertyWrite(f.bcu, objectIdx, propertyId, value));
    CHECK(response.count == 0);
    CHECK(response.data.empty());
    f.checkLoadingObjectsInError(OT_ASSOC_TABLE);
}

// KNX 03_05_02 3.31.2: the segment control record sets start address, PEI type and application ID of the application
// program. A write of it that fails is an error during the load process (03_05_01 4.23.2.3.2): the response holds
// Error. The other fields are written all the same, no part of the record is skipped.
TEST_CASE("SYSTEM B: a failed write of the segment control record sets the load state Error",
          "[userEeprom][loadStateError][systemB]")
{
    RejectingFixture f;
    constexpr uint8_t OBJECT = ObjectIdxApplicationProgram1;
    constexpr uint8_t PEI_TYPE = 0x02;
    const std::vector<uint8_t> applicationId = {0x00, 0x4C, 0x12, 0x34, 0x56}; // MM MM TT TT VV
    std::vector<uint8_t> record = taskSegmentIo(SYSTEMB_TABLE);
    record[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 2] = PEI_TYPE;
    std::copy(applicationId.begin(), applicationId.end(),
              record.begin() + DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 3);
    REQUIRE(loadEvent(f.bcu, OBJECT, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    const uint32_t versionAddress = f.propertyAddress(OBJECT, PID_PROGRAM_VERSION);
    const uint32_t peiTypeAddress = f.propertyAddress(OBJECT, PID_PEI_TYPE);
    auto* const eeprom = static_cast<UserEepromSYSTEMB*>(f.bcu.userEeprom);
    bool versionRejected = false;

    SECTION("table reference")
    {
        f.eeprom->rejectWrites(f.propertyAddress(OBJECT, PID_TABLE_REFERENCE), 2);
    }

    SECTION("PEI type")
    {
        f.eeprom->rejectWrites(peiTypeAddress, 1);
    }

    SECTION("application ID")
    {
        f.eeprom->rejectWrites(versionAddress, static_cast<uint32_t>(applicationId.size()));
        versionRejected = true;
    }

    SECTION("allocation size")
    {
        f.eeprom->rejectWrites(UserEepromSYSTEMB::allocationSizeFieldStart +
                               (OBJECT - 1) * UserEepromSYSTEMB::allocationSizeLength,
                               UserEepromSYSTEMB::allocationSizeLength);
    }

    CHECK(FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OBJECT, record)) == LS_ERROR);
    f.checkLoadingObjectsInError(OBJECT);
    if (!versionRejected)
    {
        std::vector<uint8_t> version(applicationId.size());
        REQUIRE(eeprom->read(versionAddress, version.data(), static_cast<uint32_t>(version.size())));
        CHECK(version == applicationId);
    }
}
