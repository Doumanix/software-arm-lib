/*
 * Characterization tests of load states and persistence of a MASK0705
 *
 * Holds the current behavior of the load state machine (memory and property), the flash mirror of the user EEPROM
 * and the MemMapper after a restart, the flush rules, the page marker and the write delay. The tests document the
 * current behavior, even where it looks wrong.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0705_fixture.h"
#include "mask07xx_test_helpers.h"

#include <sblib/eib/knx_lpdu.h>
#include <sblib/timer.h>
#include <system_time_simulator.h>

using F = Mask0705Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

TEST_CASE("MASK0705 load state machine", "[loadstate][mask0705][no_eeprom_pointer]")
{
    F f;
    auto loadState = [&f](const uint32_t objectIdx) { return f.bcu->userEeprom->loadState(objectIdx); };

    SECTION("empty device is unloaded and the application does not run")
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
        REQUIRE(f.bcu->userEeprom->isModified());
    }
}

TEST_CASE("MASK0705 persistence", "[loadstate][mask0705][no_eeprom_pointer]")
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
        REQUIRE_FALSE(f.bcu->applicationRunning());
        REQUIRE(f.memoryRead(F::ADDR_TABLE, 1).data == Data {0});
    }

    SECTION("a load state written over a property survives a restart")
    {
        flush(f);
        f.propertyWrite(OT_ADDR_TABLE, PID_LOAD_STATE_CONTROL, loadControlIo(LC_LOAD_COMPLETED));
        flush(f);
        f.restart();
        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    }

    SECTION("the flash mirror is at the 0x3F00 based last sector, the load states are at 0x3F70")
    {
        f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
        flush(f);
        REQUIRE(F::flashByte(F::LOAD_STATE + OT_ADDR_TABLE) == LS_LOADED);
    }

    SECTION("begin() changes the mirror without marking it as modified")
    {
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x0D, {0x00});                         // runError
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x0C, {0x55});                         // portADDR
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
        REQUIRE(F::flashByte(F::USER_EEPROM_FIRST + 0x0D) == 0x00);
    }

    SECTION("the load states of the user EEPROM are written after the parameters of the MemMapper")
    {
        constexpr unsigned int USER_EEPROM_FLASH = 0xF000;

        f.downloadTables();
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        iap_program_log_count = 0;
        flush(f);

        REQUIRE(iap_program_log_count > 3);
        REQUIRE(iap_program_log[0] < USER_EEPROM_FLASH);
        REQUIRE(iap_program_log[iap_program_log_count - 1] >= USER_EEPROM_FLASH);
        for (unsigned int i = 0; i < iap_program_log_count - 3; i++)
        {
            REQUIRE(iap_program_log[i] < USER_EEPROM_FLASH); // the user EEPROM takes the last 3 writes
        }
    }

    SECTION("the last byte is the page marker, it is always cleared")
    {
        f.memoryWrite(F::USER_EEPROM_LAST, {0x5A});
        REQUIRE(f.mirrorByte(F::USER_EEPROM_LAST) == 0x5A);
        flush(f);
        REQUIRE(f.mirrorByte(F::USER_EEPROM_LAST) == 0x00);
        REQUIRE(F::flashByte(F::USER_EEPROM_LAST) == 0x00);
    }

    SECTION("nothing is written without modifications, every flush with modifications erases the sector")
    {
        flush(f);
        const int erases = iap_calls[I_ERASE];
        const int programs = iap_calls[I_RAM2FLASH];

        flush(f);
        REQUIRE(iap_calls[I_ERASE] == erases);
        REQUIRE(iap_calls[I_RAM2FLASH] == programs);

        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0x01});
        flush(f);
        REQUIRE(iap_calls[I_ERASE] == erases + 1);
        REQUIRE(iap_calls[I_RAM2FLASH] == programs + 3); // 3072 bytes in chunks of 1024 bytes
    }

    SECTION("loop() flushes only without a transport layer connection")
    {
        flush(f);
        // later than the connection timeout after the start, like after other test cases: their order must not matter
        setMillis(millis() + TL4_CONNECTION_TIMEOUT_MS);
        const int erases = iap_calls[I_ERASE];
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0x01});
        setMillis(millis() + 51); // behind the write delay of 50ms

        // a connection opened just now; with connectedTime 0 loop() would close it after its timeout and queue a
        // T_DISCONNECT, which no host test sends: sendingFrame() stays true and the next loop() doesn't flush
        f.bcu->connectedTime = millis();
        f.bcu->state = TLayer4::OPEN_IDLE;
        f.bcu->loop();
        REQUIRE(iap_calls[I_ERASE] == erases);
        REQUIRE(f.bcu->userEeprom->isModified());

        f.bcu->state = TLayer4::CLOSED;
        f.bcu->loop();
        REQUIRE(iap_calls[I_ERASE] == erases + 1);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
    }
}

TEST_CASE("MASK0705 write delay of a modified mirror", "[userEeprom][mask0705][no_eeprom_pointer]")
{
    F f;
    UserEeprom* eeprom = f.bcu->userEeprom;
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
