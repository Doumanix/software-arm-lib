/*
 * Characterization tests of the load state machine and the persistence of a MASK0701
 *
 * These tests document the current behavior, even where it looks wrong.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <sblib/eib/eepromStoreRegion.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/timer.h>
#include <system_time_simulator.h>

#include <algorithm>
#include <cstring>

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

TEST_CASE("MASK0701 load state machine", "[mask0701][loadstate][no_eeprom_pointer]")
{
    F f;
    auto loadState = [&f](const uint32_t objectIdx) { return f.bcu->userEeprom->loadState(objectIdx); };

    SECTION("empty device is unloaded and the application doesn't run")
    {
        for (int i = 0; i < INTERFACE_OBJECT_COUNT; i++)
        {
            REQUIRE(loadState(i) == LS_UNLOADED);
        }
        REQUIRE_FALSE(f.bcu->applicationRunning());
    }

    SECTION("download with memory writes")
    {
        f.loadControlMem(OT_ADDR_TABLE, LC_START_LOADING);
        REQUIRE(loadState(OT_ADDR_TABLE) == LS_LOADING);
        f.allocTaskSegmentMem(OT_ADDR_TABLE, F::ADDR_TABLE);
        REQUIRE(loadState(OT_ADDR_TABLE) == LS_LOADING);
        REQUIRE(f.bcu->userEeprom->addrTabAddr() == F::ADDR_TABLE);
        f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
        REQUIRE(loadState(OT_ADDR_TABLE) == LS_LOADED);
        f.loadControlMem(OT_ADDR_TABLE, LC_UNLOAD);
        REQUIRE(loadState(OT_ADDR_TABLE) == LS_UNLOADED);
    }

    SECTION("after a complete download the application runs")
    {
        f.downloadTables();
        REQUIRE(loadState(OT_ADDR_TABLE) == LS_LOADED);
        REQUIRE(loadState(OT_ASSOC_TABLE) == LS_LOADED);
        REQUIRE(loadState(OT_APPLICATION) == LS_LOADED);
        REQUIRE(f.bcu->applicationRunning());
    }

    SECTION("property write and memory write set the same byte")
    {
        const auto result = f.propertyWrite(OT_APPLICATION, PID_LOAD_STATE_CONTROL, loadControlIo(LC_START_LOADING));
        REQUIRE(result.data == Data {LS_LOADING});
        REQUIRE(loadState(OT_APPLICATION) == LS_LOADING);
        REQUIRE(f.memoryRead(F::LOAD_STATE + OT_APPLICATION, 1).data == Data {LS_LOADING});
        REQUIRE(f.propertyRead(OT_APPLICATION, PID_LOAD_STATE_CONTROL).data == Data {LS_LOADING});
    }

    SECTION("load controls with a wrong length end in the error state")
    {
        f.memoryWrite(0x104, {static_cast<uint8_t>((OT_ADDR_TABLE << 4) | LC_START_LOADING)});
        REQUIRE(loadState(OT_ADDR_TABLE) == LS_ERROR);
    }

    SECTION("memory write and property write of a load control set modified")
    {
        f.bcu->userEeprom->modified(false);
        f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
        REQUIRE(f.bcu->userEeprom->isModified());

        f.bcu->userEeprom->modified(false);
        f.propertyWrite(OT_ASSOC_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_LOAD_COMPLETED));
        REQUIRE(loadState(OT_ASSOC_TABLE) == LS_LOADED);
        REQUIRE(f.bcu->userEeprom->isModified()); // the load state is written through the Memory API
    }
}

TEST_CASE("MASK0701 persistence", "[mask0701][loadstate][no_eeprom_pointer]")
{
    F f;

    SECTION("first start on empty flash: default address and marked as modified, once")
    {
        REQUIRE(f.bcu->ownAddress() == PHY_ADDR_DEFAULT);
        REQUIRE(f.bcu->userEeprom->isModified());

        flush(f);
        f.restart();
        REQUIRE(f.bcu->ownAddress() == PHY_ADDR_DEFAULT);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
    }

    SECTION("a download survives a restart")
    {
        f.downloadTables();
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        flush(f);
        f.restart();

        REQUIRE(f.bcu->applicationRunning());
        REQUIRE(f.bcu->addrTables->indexOfAddr(F::GROUP_ADDRESS_2) == 2);
        const Data addressTable = F::addressTableBytes();
        REQUIRE(f.memoryRead(F::ADDR_TABLE, 7).data == Data(addressTable.begin(), addressTable.begin() + 7));
        REQUIRE(f.memoryRead(F::MAPPER_START, 2).data == Data {0x11, 0x22});
    }

    SECTION("no flush, no persistence")
    {
        f.downloadTables();
        f.restart();
        if (F::spiBackend())
        {
            // Every write reaches the chip right away, the download is complete
            REQUIRE(f.bcu->applicationRunning());
            return;
        }
        REQUIRE_FALSE(f.bcu->applicationRunning());
        if (F::flashBackend())
        {
            // Pages written back on a change of the page stay, only the page in RAM with the load states is lost
            REQUIRE(f.memoryRead(F::ADDR_TABLE, 1).data == Data {F::addressTableBytes()[0]});
        }
        else
        {
            // The RAM mirror, and the store: it keeps the whole user EEPROM in one page in RAM, no change of page
            REQUIRE(f.memoryRead(F::ADDR_TABLE, 1).data == Data {0});
        }
    }

    SECTION("a load state written over a property survives a restart")
    {
        flush(f);
        f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_LOAD_COMPLETED));
        flush(f);
        f.restart();
        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    }

    SECTION("begin() changes the mirror without marking it as modified")
    {
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x0D, {0x00}); // runError
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x0C, {0x55}); // portADDR
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x03, {0x12, 0x34, 0x56, 0x78, 0x9A}); // manufacturer, device type
        flush(f);
        REQUIRE(F::flashByte(F::USER_EEPROM_FIRST + 0x0D) == 0x00);

        f.restart();

        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x0D) == 0xFF);
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x0C) == 0x00);
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x03) == HIGH_BYTE(F::MANUFACTURER));
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x04) == lowByte(F::MANUFACTURER));
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x07) == F::VERSION);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
        if (F::spiBackend())
        {
            // Every write reaches the chip right away
            REQUIRE(F::flashByte(F::USER_EEPROM_FIRST + 0x0D) == 0xFF);
        }
        else
        {
            // Also with the flash backend: the serial number that BCU2::begin() writes lies in the same page
            // (issue #112)
            REQUIRE(F::flashByte(F::USER_EEPROM_FIRST + 0x0D) == 0x00);
        }
    }

    SECTION("the load states of the user EEPROM are written after the parameters of the MemMapper")
    {
        constexpr unsigned int USER_EEPROM_FLASH = 0xF000;

        f.downloadTables();
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        iap_program_log_count = 0;
        flush(f);

        if (F::spiBackend())
        {
            // Nothing in the flash: user EEPROM and the former MemMapper range are in the chip, written in the order
            // of the telegrams
            REQUIRE(iap_program_log_count == 0);
            const uint32_t data = F::SPI_EXTENSION + UserEepromSpi::HEADER_SIZE;
            REQUIRE(F::spiChip().memory[data] == 0x11);
            REQUIRE(F::spiChip().memory[data + 1] == 0x22);
            return;
        }
        if (F::flashBackend())
        {
            // The extension in the flash shares the cache with the user EEPROM: writing it wrote the page with the
            // load states back already, in the order of the telegrams like the SPI chip. Flush writes the extension.
            REQUIRE(iap_program_log_count == 1);
            REQUIRE(iap_program_log[0] == F::FLASH_EXTENSION);
            REQUIRE(FLASH[F::FLASH_EXTENSION] == 0x11);
            REQUIRE(FLASH[F::FLASH_EXTENSION + 1] == 0x22);
            return;
        }
        if (F::storeBackend())
        {
            // The extension in the flash has a cache of its own and goes first. The store commits the page in RAM with
            // the load states afterwards: data unit and directory, both in the region of the store.
            const unsigned int region = static_cast<unsigned int>(eepromStoreRegion().start - FLASH_BASE_ADDRESS);
            REQUIRE(iap_program_log_count == 3);
            REQUIRE(iap_program_log[0] == F::FLASH_EXTENSION);
            REQUIRE(iap_program_log[1] >= region);
            REQUIRE(iap_program_log[2] >= region);
            return;
        }
        // the mirror writes 3 chunks of 1024 bytes
        const unsigned int userEepromWrites = 3;
        REQUIRE(iap_program_log_count > userEepromWrites);
        REQUIRE(iap_program_log[0] < USER_EEPROM_FLASH);
        REQUIRE(iap_program_log[iap_program_log_count - 1] >= USER_EEPROM_FLASH);
        for (unsigned int i = 0; i < iap_program_log_count - userEepromWrites; i++)
        {
            REQUIRE(iap_program_log[i] < USER_EEPROM_FLASH); // the user EEPROM takes the last writes
        }
    }

    SECTION("the last byte is the page marker, it is always cleared")
    {
        f.memoryWrite(F::USER_EEPROM_LAST, {0x5A});
        REQUIRE(f.mirrorByte(F::USER_EEPROM_LAST) == 0x5A);
        flush(f);
        uint8_t expected = 0x00;
        if (F::spiBackend() || F::storeBackend())
        {
            expected = 0x5A; // the SPI chip has a header and the store a directory instead of a marker
        }
        REQUIRE(f.mirrorByte(F::USER_EEPROM_LAST) == expected);
        REQUIRE(F::flashByte(F::USER_EEPROM_LAST) == expected);
    }

    SECTION("nothing is written without modifications, every flush with modifications erases the sector")
    {
        flush(f);
        const int erases = iap_calls[I_ERASE];
        const int pageErases = iap_calls[I_ERASE_PAGE];
        const int programs = iap_calls[I_RAM2FLASH];

        flush(f);
        REQUIRE(iap_calls[I_ERASE] == erases);
        REQUIRE(iap_calls[I_ERASE_PAGE] == pageErases);
        REQUIRE(iap_calls[I_RAM2FLASH] == programs);

        const auto cycles = F::spiChip().writeCycles;
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0x01});
        flush(f);
        if (F::spiBackend())
        {
            REQUIRE(iap_calls[I_RAM2FLASH] == programs);
            REQUIRE(F::spiChip().writeCycles == cycles + 1);
        }
        else if (F::flashBackend())
        {
            REQUIRE(iap_calls[I_ERASE] == erases); // erases only the page, not the sector
            REQUIRE(iap_calls[I_ERASE_PAGE] == pageErases + 1);
            REQUIRE(iap_calls[I_RAM2FLASH] == programs + 1);
        }
        else if (F::storeBackend())
        {
            // a commit erases and programs a data unit and the directory unit, sectors of the store
            REQUIRE(iap_calls[I_ERASE] == erases + 2);
            REQUIRE(iap_calls[I_ERASE_PAGE] == pageErases);
            REQUIRE(iap_calls[I_RAM2FLASH] == programs + 2);
        }
        else
        {
            REQUIRE(iap_calls[I_ERASE] == erases + 1);
            REQUIRE(iap_calls[I_ERASE_PAGE] == pageErases);
            REQUIRE(iap_calls[I_RAM2FLASH] == programs + 3); // 3072 bytes in chunks of 1024 bytes
        }
    }

    SECTION("loop() flushes only without a transport layer connection")
    {
        flush(f);
        // Later than the connection timeout after the start, like after other test cases: their order must not matter.
        // millis() and the clock of the emulated SPI chip together, forwards only (the chip sets millis() to its own).
        const uint64_t chipMillis = F::spiChip().timeNs / 1'000'000;
        const uint64_t later = std::max<uint64_t>(millis(), chipMillis) + TL4_CONNECTION_TIMEOUT_MS;
        F::spiChip().timeNs = later * 1'000'000;
        setMillis(static_cast<unsigned int>(later));
        const int programs = iap_calls[I_RAM2FLASH];
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0x01});
        setMillis(millis() + 51); // behind the write delay of 50ms

        // a connection opened just now; with connectedTime 0 loop() would close it after its timeout and queue a
        // T_DISCONNECT, which no host test sends: sendingFrame() stays true and the next loop() doesn't flush
        f.bcu->connectedTime = millis();
        f.bcu->state = TLayer4::OPEN_IDLE;
        f.bcu->loop();
        REQUIRE(iap_calls[I_RAM2FLASH] == programs);
        REQUIRE(f.bcu->userEeprom->isModified());

        f.bcu->state = TLayer4::CLOSED;
        if (F::spiBackend())
        {
            F::spiChip().timeNs += 51'000'000ull; // the emulated chip sets millis() to its own clock on every access
        }
        f.bcu->loop();
        if (!F::spiBackend()) // the SPI chip has the byte already, flush only waits for the write cycle
        {
            REQUIRE(iap_calls[I_RAM2FLASH] > programs);
        }
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
    }
}

TEST_CASE("MASK0701 writes the MemMapper before a load state changes", "[mask0701][loadstate][no_eeprom_pointer]")
{
    // A backend may persist the load state right away (SPI, a page of the flash backend); a power loss after it
    // must not leave a loaded state with parameters that are still in the RAM buffer of the MemMapper.
    if (F::spiBackend())
    {
        return; // no MemMapper, the extension in the chip is written right away
    }
    F f;
    flush(f);
    f.loadControlMem(OT_APPLICATION, LC_START_LOADING);
    f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
    const bool extensionInFlash = F::flashBackend() || F::storeBackend();
    if (extensionInFlash)
    {
        // The extension in the flash instead of the MemMapper: its page waits in the cache (with the flash backend
        // shared with the user EEPROM)
        REQUIRE(FLASH[F::FLASH_EXTENSION] == 0xff);
    }
    else
    {
        REQUIRE(f.memMapper->isModified());
    }

    iap_program_log_count = 0;
    f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED);
    if (extensionInFlash)
    {
        REQUIRE(FLASH[F::FLASH_EXTENSION] == 0x11);
        REQUIRE(FLASH[F::FLASH_EXTENSION + 1] == 0x22);
        REQUIRE(iap_program_log[0] == F::FLASH_EXTENSION); // before the page with the load state
    }
    else
    {
        REQUIRE_FALSE(f.memMapper->isModified());
    }
    REQUIRE(iap_program_log_count >= 1);
    REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADED);

    // Without changes in the MemMapper nothing is written
    iap_program_log_count = 0;
    f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED);
    REQUIRE(iap_program_log_count == 0);
}

TEST_CASE("UserEeprom::writeDelayElapsed() waits for the write delay of a modified mirror", "[mask0701][userEeprom][no_eeprom_pointer]")
{
    F f;
    UserEeprom* eeprom = f.bcu->userEeprom;
    if (eeprom->backend() != nullptr)
    {
        REQUIRE(eeprom->backend()->flush()); // begin() formatted an empty SPI chip, wait for its write cycle
    }
    setMillis(1000);

    SECTION("modified: elapsed after the 50ms delay")
    {
        eeprom->modified(true);
        REQUIRE(eeprom->writeUserEepromTime == 1050);
        REQUIRE_FALSE(eeprom->writeDelayElapsed());
        setMillis(1049);
        REQUIRE_FALSE(eeprom->writeDelayElapsed());
        setMillis(1051);
        REQUIRE(eeprom->writeDelayElapsed());
    }

    SECTION("not modified: never elapsed")
    {
        eeprom->modified(false);
        REQUIRE_FALSE(eeprom->writeDelayElapsed());
        setMillis(0);
        REQUIRE_FALSE(eeprom->writeDelayElapsed());
    }
}

TEST_CASE("MASK0701 allocates a data segment only in a known memory", "[mask0701][loadstate][no_eeprom_pointer]")
{
    // LoadEvent AllocAbsDataSeg of DMP_LoadStateMachineWrite_RCo_Mem (KNX 03_05_02 3.31.2, p. 136)
    const auto allocData = [](Mask0701Fixture& fixture, const uint16_t address, const uint16_t length) {
        fixture.memoryWrite(MASK0701::LOAD_CONTROL_ADDR,
                            {static_cast<uint8_t>((OT_APPLICATION << 4) | LC_ADDITIONAL_LOAD_CONTROLS), 0x00,
                             HIGH_BYTE(address), lowByte(address), HIGH_BYTE(length), lowByte(length), 0xFF, 0x03,
                             0x80, 0x00});
        return fixture.bcu->userEeprom->loadState(OT_APPLICATION);
    };
    Mask0701Fixture fixture;
    fixture.loadControlMem(OT_APPLICATION, LC_START_LOADING);

    SECTION("the segment of the MultiSensorAktor")
    {
        REQUIRE(allocData(fixture, 0x6000, 0x0F00) == LS_LOADING);
    }

    SECTION("inside of the user EEPROM")
    {
        REQUIRE(allocData(fixture, 0x4800, 0x0100) == LS_LOADING);
    }

    SECTION("outside of every memory")
    {
        REQUIRE(allocData(fixture, 0x9000, 0x0100) == LS_ERROR);
    }

    // A segment over the end or the start of the MemMapper range (with the SPI backend the extension of the user
    // memory) is rejected, half of it is outside of every memory. The memory inside stays unchanged.
    constexpr uint16_t SegmentLength = 0x0100;
    constexpr uint16_t HalfSegment = SegmentLength / 2;
    constexpr uint8_t CheckedOctets = 4;

    SECTION("begins inside and ends outside of the MemMapper range")
    {
        constexpr uint16_t SegmentStart = Mask0701Fixture::MAPPER_END + 1 - HalfSegment;
        const Mask0701Fixture::ReadResult before = fixture.memoryRead(SegmentStart, CheckedOctets);
        REQUIRE(allocData(fixture, SegmentStart, SegmentLength) == LS_ERROR);
        const Mask0701Fixture::ReadResult after = fixture.memoryRead(SegmentStart, CheckedOctets);
        CHECK(after.count == before.count);
        CHECK(after.data == before.data);
    }

    SECTION("begins outside and ends inside of the MemMapper range")
    {
        constexpr uint16_t SegmentStart = Mask0701Fixture::MAPPER_START - HalfSegment;
        const Mask0701Fixture::ReadResult before = fixture.memoryRead(Mask0701Fixture::MAPPER_START, CheckedOctets);
        REQUIRE(allocData(fixture, SegmentStart, SegmentLength) == LS_ERROR);
        const Mask0701Fixture::ReadResult after = fixture.memoryRead(Mask0701Fixture::MAPPER_START, CheckedOctets);
        CHECK(after.count == before.count);
        CHECK(after.data == before.data);
    }
}
