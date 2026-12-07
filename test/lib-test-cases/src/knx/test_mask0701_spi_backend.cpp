/*
 * Tests of MASK0701 with the user EEPROM in an emulated SPI EEPROM (UserEepromSpi): a power loss during a download,
 * the group addresses in RAM, the extension of the user memory in the chip and a Memory_Write to a failed chip
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "../fatal_error_throws.h"

#include <sblib/eib/userEepromSpi.h>

#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using Data = std::vector<uint8_t>;

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: power loss during a download", "[mask0701][spiBackend][no_eeprom_pointer]")
{
    // Only with the SPI backend; the fixture keeps the chip over restarts
    if (!Mask0701Fixture::spiBackend())
    {
        return;
    }
    using F = Mask0701Fixture;
    SpiEepromEmulator& chip = F::spiChip();

    uint64_t downloadBytes = 0;
    {
        F f;
        const auto start = chip.busBytes;
        f.downloadTables();
        downloadBytes = chip.busBytes - start;
        REQUIRE(f.bcu->applicationRunning());
    }
    REQUIRE(downloadBytes > 0);

    // Every 7th bus byte is enough to hit each phase of every write, all bytes take too long
    const Data addressTable = F::addressTableBytes();
    uint64_t loadedAfterFailure = 0;
    int roundsFailingHard = 0; //!< rounds in which a write the power loss broke ended in failHardInDebug()
    for (uint64_t failAt = 0; failAt <= downloadBytes + 7; failAt += 7)
    {
        F f; // erases the chip and boots
        chip.powerFailAfterBytes(failAt);
        ExpectFailHardInDebug powerLoss; // not const: fatalError() counts in it
        f.downloadTables();
        // a write the power loss breaks ends in failHardInDebug(); a download without power loss in none, and without
        // DEBUG it does nothing
        if ((failAt >= downloadBytes) || (failHardCallsInDebug(1) == 0))
        {
            CHECK(powerLoss.calls == 0);
        }
        if (powerLoss.calls > 0)
        {
            roundsFailingHard++;
        }
        f.restart(); // powers the chip on again

        INFO("power loss at bus byte " << failAt << " of " << downloadBytes);
        REQUIRE(f.spiUserEeprom->earlyReads() == 0);
        if (f.bcu->applicationRunning())
        {
            REQUIRE(f.memoryRead(F::ADDR_TABLE, 7).data == Data(addressTable.begin(), addressTable.begin() + 7));
            loadedAfterFailure++;
        }
        REQUIRE(chip.violations == 0);
    }
    REQUIRE(loadedAfterFailure > 0);
    CHECK(roundsFailingHard >= failHardCallsInDebug(1)); // with DEBUG at least one power loss breaks a write
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: group addresses without SPI in the bus interrupt",
          "[mask0701][spiBackend][no_eeprom_pointer]")
{
    // The bus interrupt calls indexOfAddr() for every group telegram; an SPI transfer there would break one of the
    // main program. With the SPI backend the group addresses are kept in RAM.
    if (!Mask0701Fixture::spiBackend())
    {
        return;
    }
    using F = Mask0701Fixture;
    SpiEepromEmulator& chip = F::spiChip();
    F f;
    AddrTables* tables = f.bcu->addrTables;
    REQUIRE(tables->indexOfAddr(F::GROUP_ADDRESS_1) == -1); // empty chip

    f.downloadTables(); // the load control of the address table refreshes the copy
    auto busBytes = chip.busBytes;
    REQUIRE(tables->indexOfAddr(F::GROUP_ADDRESS_1) == 1);
    REQUIRE(tables->indexOfAddr(F::GROUP_ADDRESS_2) == 2);
    REQUIRE(tables->indexOfAddr(F::PHANTOM_GROUP_ADDRESS) == -1);
    REQUIRE(chip.busBytes == busBytes);

    f.restart(); // begin() reads the copy
    busBytes = chip.busBytes;
    REQUIRE(tables != f.bcu->addrTables);
    REQUIRE(f.bcu->addrTables->indexOfAddr(F::GROUP_ADDRESS_2) == 2);
    REQUIRE(chip.busBytes == busBytes);
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: the extension of the user memory", "[mask0701][spiBackend][no_eeprom_pointer]")
{
    // The fixture puts the MemMapper range into the chip, as an extension of the user memory
    if (!Mask0701Fixture::spiBackend())
    {
        return;
    }
    using F = Mask0701Fixture;
    SpiEepromEmulator& chip = F::spiChip();
    F f;
    REQUIRE(f.extension != nullptr);
    REQUIRE(f.bcu->userMemoryExtension() == f.extension);
    const uint8_t zeros[2] = {0, 0};
    const uint8_t data[2] = {0x11, 0x22};
    uint8_t read[2] = {};

    SECTION("only a change marks it as modified, a flush clears it")
    {
        REQUIRE(f.bcu->writeUserMemory(F::MAPPER_START, zeros, sizeof(zeros))); // reads as zeros already
        REQUIRE_FALSE(f.extension->isModified());
        REQUIRE(f.bcu->writeUserMemory(F::MAPPER_START, data, sizeof(data)));
        REQUIRE(f.extension->isModified());
        REQUIRE(f.bcu->readUserMemory(F::MAPPER_START, read, sizeof(read)));
        REQUIRE(read[1] == 0x22);
        REQUIRE(f.extension->flush());
        REQUIRE_FALSE(f.extension->isModified());
        REQUIRE(f.bcu->writeUserMemory(F::MAPPER_START, data, sizeof(data)));
        REQUIRE_FALSE(f.extension->isModified());
        REQUIRE_FALSE(f.bcu->readUserMemory(F::MAPPER_END, read, sizeof(read))); // over its end
    }

    SECTION("the loop flushes a change of the extension alone")
    {
        REQUIRE(f.bcu->userEeprom->writeUserEeprom()); // begin() changed it
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        REQUIRE(f.extension->isModified());
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
        f.bcu->loop();
        REQUIRE(f.extension->isModified()); // waits for the write delay
        chip.timeNs += 100'000'000; // 100 ms later, millis() follows with the next access of the chip
        REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_UNLOADED); // an access of the chip
        f.bcu->loop();
        REQUIRE_FALSE(f.extension->isModified());
    }

    SECTION("the load state isn't Loaded while the extension can't be made persistent")
    {
        f.loadControlMem(OT_APPLICATION, LC_START_LOADING);
        REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADING);
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        chip.stuckInWriteCycle = true;
        static_cast<void>(FAILS_HARD_IN_DEBUG(f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED)));
        chip.stuckInWriteCycle = false; // the user EEPROM in the same chip can be read again
        // an error during the load process (KNX 03_05_01 4.23.2.3.2)
        REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_ERROR);
        REQUIRE(f.extension->isModified());
    }
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: a Memory_Write to a failed chip is answered as failed",
          "[mask0701][spiBackend][no_eeprom_pointer]")
{
    using F = Mask0701Fixture;
    mask07xx::BackendChoice backend("spi");
    F f;
    SpiEepromEmulator& chip = F::spiChip();
    CHECK(mask07xx::memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x20, {0xA5}) == 1);

    chip.ignoreWriteEnable = true;
    // fails in this write
    CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x21, {0x5A})) == 0);
    chip.ignoreWriteEnable = false;
    REQUIRE(f.spiUserEeprom->failed());
    // failed before
    CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x22, {0x33})) == 0);
    const uint8_t value = 0x33;
    CHECK_FALSE(f.bcu->writeUserMemory(F::USER_EEPROM_FIRST + 0x22, &value, 1));
}
