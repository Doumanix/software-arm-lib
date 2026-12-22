/*
 * MASK0701 with a backend of the user EEPROM: the load states are read from a copy in RAM, which follows every
 * change of the backend (UserEepromBCU2::loadState)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

// Without protocol.h: the cases see only the public members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_memory_helpers.h"

#include <iap_emu.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/userEepromStore.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

namespace
{
    constexpr uint32_t LoadStateCount = 8; //!< the load state bytes 0x3f70-0x3f77
    constexpr uint32_t LoadStateReadAddress = 0xB6E9; //!< address of the load states for A_Memory_Read (mask0701.h:68)

    /** Ends the failures of the flash and the SPI chip also when a REQUIRE ends the test early */
    struct FailureReset
    {
        ~FailureReset()
        {
            iap_fail_all = false;
            F::spiChip().ignoreWriteEnable = false;
            F::spiChip().stuckInWriteCycle = false;
        }
    };

    /** Writes the user EEPROM to its backend or to the flash, like BcuDefault::loop() after the write delay */
    void writeUserEeprom(const F& f)
    {
        REQUIRE(f.bcu->userEeprom->writeUserEeprom());
    }

    /** The load states as the backend (or the RAM mirror) reads them */
    Data storedLoadStates(const F& f)
    {
        Data bytes(LoadStateCount);
        REQUIRE(f.bcu->userEeprom->read(F::LOAD_STATE, bytes.data(), LoadStateCount));
        return bytes;
    }

    /** The load states as UserEepromBCU2::loadState() returns them */
    Data loadStates(const F& f)
    {
        Data states;
        for (uint32_t objectIdx = 0; objectIdx < LoadStateCount; objectIdx++)
        {
            states.push_back(f.bcu->userEeprom->loadState(objectIdx));
        }
        return states;
    }

    /** Download of the three tables, written to the backend, the application runs */
    void downloadAndFlush(F& f)
    {
        f.downloadTables();
        writeUserEeprom(f);
        REQUIRE(f.bcu->applicationRunning());
        REQUIRE(loadStates(f) == storedLoadStates(f));
    }

    /** A_Memory_Write with the response of the device: true if all bytes were written */
    bool memoryWritten(const F& f, const uint32_t address, const Data& data)
    {
        return memoryWriteResponseCount(f, address, data) == data.size();
    }

    /** A flushed change of a load state survives a restart */
    void restartKeepsAFlushedChange(F& f)
    {
        REQUIRE(f.bcu->userEeprom->setLoadState(OT_ASSOC_TABLE, LS_LOADING));
        writeUserEeprom(f);
        f.restart();
        CHECK(f.bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_LOADING);
        CHECK(loadStates(f) == storedLoadStates(f));
        CHECK_FALSE(f.bcu->applicationRunning());
    }

    /** A restart starts a failed backend again, the application runs with the stored load states */
    void restartStartsTheBackendAgain(F& f)
    {
        f.restart(); // begin() starts the backend again
        REQUIRE_FALSE(f.bcu->userEeprom->backend()->failed());
        CHECK(f.bcu->applicationRunning());
        CHECK(loadStates(f) == storedLoadStates(f));
    }
} // namespace

TEST_CASE("Load state copy: a Memory_Write to the load states, also in part", "[mask0701][loadStateCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    CHECK(memoryWritten(f, F::LOAD_STATE + OT_ASSOC_TABLE, {LS_UNLOADED}));
    CHECK(f.bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_UNLOADED);
    CHECK(loadStates(f) == storedLoadStates(f));
    CHECK_FALSE(f.bcu->applicationRunning());

    // the first byte of the block lies in front of the load states
    const uint8_t front = f.memoryRead(F::LOAD_STATE - 1, 1).data[0];
    CHECK(memoryWritten(f, F::LOAD_STATE - 1, {front, LS_LOADING}));
    CHECK(f.bcu->userEeprom->loadState(OT_DEVICE) == LS_LOADING);
    CHECK(loadStates(f) == storedLoadStates(f));

    // the second byte of the block lies behind them, in the pointer of the address table
    const uint8_t behind = f.memoryRead(F::ADDR_TAB_ADDR, 1).data[0];
    CHECK(memoryWritten(f, F::LOAD_STATE + LoadStateCount - 1, {LS_LOADING, behind}));
    CHECK(f.bcu->userEeprom->loadState(LoadStateCount - 1) == LS_LOADING);
    CHECK(loadStates(f) == storedLoadStates(f));

    CHECK(memoryWritten(f, F::LOAD_STATE + OT_ASSOC_TABLE, {LS_LOADED}));
    CHECK(f.bcu->applicationRunning());
    CHECK(loadStates(f) == storedLoadStates(f));
}

TEST_CASE("Load state copy: load events over LOAD_CONTROL_ADDR and PID_LOAD_STATE_CONTROL, unload and master reset",
          "[mask0701][loadStateCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    SECTION("unload over LOAD_CONTROL_ADDR (DMP_LoadStateMachineWrite_RCo_Mem)")
    {
        f.loadControlMem(OT_APPLICATION, LC_UNLOAD);
        CHECK(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_UNLOADED);
        CHECK(f.memoryRead(LoadStateReadAddress + OT_APPLICATION, 1).data == Data {LS_UNLOADED});
        CHECK_FALSE(f.bcu->applicationRunning());
        f.loadControlMem(OT_APPLICATION, LC_START_LOADING);
        CHECK(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADING);
    }

    SECTION("unload over PID_LOAD_STATE_CONTROL (DMP_LoadStateMachineWrite_RCo_IO)")
    {
        const F::ReadResult unloaded = f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_UNLOAD));
        CHECK(unloaded.data == Data {LS_UNLOADED});
        CHECK(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
        CHECK_FALSE(f.bcu->applicationRunning());
        const F::ReadResult loading =
            f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_START_LOADING));
        CHECK(loading.data == Data {LS_LOADING});
        CHECK(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADING);
    }

    SECTION("a master reset of MASK0701 keeps the load states")
    {
        masterReset(f, T_MASTERRESET_FACTORY_RESET, 1);
        CHECK(f.bcu->applicationRunning());
    }
    CHECK(loadStates(f) == storedLoadStates(f));
}

TEST_CASE("Load state copy: a restart loses a change that is not flushed", "[mask0701][loadStateCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    REQUIRE(f.bcu->userEeprom->setLoadState(OT_APPLICATION, LS_UNLOADED)); // not flushed
    CHECK_FALSE(f.bcu->applicationRunning());
    f.restart();
    CHECK(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADED); // the change in RAM is lost
    CHECK(loadStates(f) == storedLoadStates(f));

    restartKeepsAFlushedChange(f);
}

TEST_CASE("Load state copy: a restart keeps a change that the SPI chip took directly", "[mask0701][loadStateCopy]")
{
    BackendChoice backend("spi");
    F f;
    downloadAndFlush(f);

    REQUIRE(f.bcu->userEeprom->setLoadState(OT_APPLICATION, LS_UNLOADED)); // not flushed
    CHECK_FALSE(f.bcu->applicationRunning());
    f.restart();
    CHECK(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_UNLOADED);
    CHECK(loadStates(f) == storedLoadStates(f));

    restartKeepsAFlushedChange(f);
}

TEST_CASE("Load state copy: a failed SPI chip reads 0 until a restart", "[mask0701][loadStateCopy]")
{
    const FailureReset reset;
    BackendChoice backend("spi");
    F f;
    downloadAndFlush(f);

    F::spiChip().ignoreWriteEnable = true;
    CHECK_FALSE(f.bcu->userEeprom->setUInt8(F::USER_EEPROM_FIRST + 0x30, 0x5A));
    F::spiChip().ignoreWriteEnable = false;
    REQUIRE(f.bcu->userEeprom->backend()->failed());
    const uint64_t transactions = F::spiChip().transactions;
    CHECK(loadStates(f) == Data(LoadStateCount, 0)); // a failed chip reads 0 without a transfer
    CHECK_FALSE(f.bcu->applicationRunning());
    CHECK(F::spiChip().transactions == transactions);
    CHECK(loadStates(f) == storedLoadStates(f));

    restartStartsTheBackendAgain(f);
}

TEST_CASE("Load state copy: a failed store reads its content until a restart", "[mask0701][loadStateCopy]")
{
    const FailureReset reset;
    BackendChoice backend("store");
    F f;
    downloadAndFlush(f);

    // In State::Fail the store reads its content further, the application keeps running
    CHECK(memoryWritten(f, F::USER_EEPROM_FIRST + 0x30, {0x5A}));
    iap_fail_all = true;
    CHECK_FALSE(f.bcu->userEeprom->writeUserEeprom());
    iap_fail_all = false;
    REQUIRE(f.bcu->userEeprom->backend()->failed());
    CHECK(f.bcu->applicationRunning());
    CHECK(loadStates(f) == storedLoadStates(f));

    restartStartsTheBackendAgain(f);
}

TEST_CASE("Load state copy: an SPI chip that fails in flush() without a write of the user EEPROM reads 0",
          "[mask0701][loadStateCopy]")
{
    const FailureReset reset;
    BackendChoice backend("spi");
    F f;
    downloadAndFlush(f);
    REQUIRE(f.extension != nullptr);
    REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADED); // the copy is up to date

    // A write of the extension in the same chip starts a write cycle that never ends; the user EEPROM is marked as
    // modified without a write (like BCU2::setOwnAddress does), so only its flush() sees the chip fail
    REQUIRE(f.extension->setUInt8(F::MAPPER_START, 0x33));
    F::spiChip().stuckInWriteCycle = true;
    f.bcu->userEeprom->modified(true);
    CHECK_FALSE(f.bcu->userEeprom->writeUserEeprom());
    F::spiChip().stuckInWriteCycle = false;
    REQUIRE(f.bcu->userEeprom->backend()->failed());
    CHECK(loadStates(f) == Data(LoadStateCount, 0));
    CHECK(loadStates(f) == storedLoadStates(f));
    CHECK_FALSE(f.bcu->applicationRunning());
}

TEST_CASE("Load state copy: the loop of a running application doesn't read the SPI chip",
          "[mask0701][loadStateCopy]")
{
    BackendChoice backend("spi");
    F f;
    downloadAndFlush(f);
    for (int i = 0; i < 10; i++)
    {
        f.bcu->loop(); // settles anything left from the download
    }

    // like main() with group telegrams enabled: bcu->loop() (BcuDefault::loop() asks applicationRunning()), then
    // applicationRunning() again
    f.bcu->enableGroupTelSend(true);
    const uint64_t transactions = F::spiChip().transactions;
    const uint64_t busBytes = F::spiChip().busBytes;
    int running = 0;
    for (int i = 0; i < 1000; i++)
    {
        f.bcu->loop();
        if (f.bcu->applicationRunning())
        {
            running++;
        }
    }
    CHECK(running == 1000);
    CHECK(F::spiChip().transactions - transactions == 0);
    CHECK(F::spiChip().busBytes - busBytes == 0);
}

TEST_CASE("Load state copy: before begin() an SPI chip reads 0, after begin() the stored load states",
          "[mask0701][loadStateCopy]")
{
    {
        BackendChoice backend("spi");
        F f;
        downloadAndFlush(f);
    } // the chip keeps the download

    SpiEeprom eeprom(F::spiChip(), SPI_EEPROM_M95512R);
    UserEepromSpi spi(eeprom, UserEepromMASK0701::SIZE);
    MASK0701 bcu(&spi);
    CHECK(bcu.userEeprom->loadState(OT_APPLICATION) == 0); // the chip isn't started yet
    bcu.begin(F::MANUFACTURER, F::DEVICE_TYPE, F::VERSION);
    CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    CHECK(bcu.userEeprom->loadState(OT_ASSOC_TABLE) == LS_LOADED);
    CHECK(bcu.userEeprom->loadState(OT_APPLICATION) == LS_LOADED);
}
