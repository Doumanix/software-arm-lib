/*
 * Tests of MASK0701 with the user EEPROM in an emulated SPI EEPROM (UserEepromSpi): a power loss during a download,
 * the group addresses in RAM, the extension of the user memory in the chip and a Memory_Write to a failed chip
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "../fatal_error_throws.h"

#include <sblib/eib/userEepromSpi.h>

#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using Data = std::vector<uint8_t>;

namespace
{
    /** Number of entries, own address and the two group addresses (Mask0701Fixture::addressTableBytes) */
    constexpr uint8_t AddressTableLength = 7;
    /** Every 7th bus byte is enough to hit each phase of every write, all bytes take too long */
    constexpr uint64_t PowerLossStep = 7;
    /** A byte of the user EEPROM of the application */
    constexpr uint32_t TestAddress = Mask0701Fixture::USER_EEPROM_FIRST + 0x20;
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: power loss during a download",
          "[mask0701][spiBackend][no_eeprom_pointer]")
{
    const mask07xx::BackendChoice backend("spi"); // the fixture keeps the chip over restarts
    using Fixture = Mask0701Fixture;
    SpiEepromEmulator& chip = Fixture::spiChip();

    uint64_t downloadBytes = 0;
    {
        Fixture fixture;
        const auto start = chip.busBytes;
        fixture.downloadTables();
        downloadBytes = chip.busBytes - start;
        REQUIRE(fixture.bcu->applicationRunning());
    }
    REQUIRE(downloadBytes > 0);

    const Data addressTable = Fixture::addressTableBytes();
    uint64_t loadedAfterFailure = 0;
    int roundsFailingHard = 0; //!< rounds in which a write the power loss broke ended in failHardInDebug()
    for (uint64_t failAt = 0; failAt <= downloadBytes + PowerLossStep; failAt += PowerLossStep)
    {
        Fixture fixture; // erases the chip and boots
        chip.powerFailAfterBytes(failAt);
        ExpectFailHardInDebug powerLoss; // not const: fatalError() counts in it
        fixture.downloadTables();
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
        fixture.restart(); // powers the chip on again

        INFO("power loss at bus byte " << failAt << " of " << downloadBytes);
        REQUIRE(fixture.spiUserEeprom->earlyReads() == 0);
        if (fixture.bcu->applicationRunning())
        {
            REQUIRE(fixture.memoryRead(Fixture::ADDR_TABLE, AddressTableLength).data
                    == Data(addressTable.begin(), addressTable.begin() + AddressTableLength));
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
    const mask07xx::BackendChoice backend("spi");
    using Fixture = Mask0701Fixture;
    SpiEepromEmulator& chip = Fixture::spiChip();
    Fixture fixture;
    AddrTables* tables = fixture.bcu->addrTables;
    REQUIRE(tables->indexOfAddr(Fixture::GROUP_ADDRESS_1) == -1); // empty chip

    fixture.downloadTables(); // the load control of the address table refreshes the copy
    auto busBytes = chip.busBytes;
    REQUIRE(tables->indexOfAddr(Fixture::GROUP_ADDRESS_1) == 1);
    REQUIRE(tables->indexOfAddr(Fixture::GROUP_ADDRESS_2) == 2);
    REQUIRE(tables->indexOfAddr(Fixture::PHANTOM_GROUP_ADDRESS) == -1);
    REQUIRE(chip.busBytes == busBytes);

    fixture.restart(); // begin() reads the copy
    busBytes = chip.busBytes;
    REQUIRE(tables != fixture.bcu->addrTables);
    REQUIRE(fixture.bcu->addrTables->indexOfAddr(Fixture::GROUP_ADDRESS_2) == 2);
    REQUIRE(chip.busBytes == busBytes);
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: the extension of the user memory",
          "[mask0701][spiBackend][no_eeprom_pointer]")
{
    // The fixture puts the MemMapper range into the chip, as an extension of the user memory
    const mask07xx::BackendChoice backend("spi");
    using Fixture = Mask0701Fixture;
    SpiEepromEmulator& chip = Fixture::spiChip();
    Fixture fixture;
    REQUIRE(fixture.extension != nullptr);
    REQUIRE(fixture.bcu->userMemoryExtension() == fixture.extension);
    const uint8_t zeros[2] = {0, 0};
    const uint8_t data[2] = {0x11, 0x22};
    uint8_t read[2] = {};

    SECTION("only a change marks it as modified, a flush clears it")
    {
        REQUIRE(fixture.bcu->writeUserMemory(Fixture::MAPPER_START, zeros, sizeof(zeros))); // reads as zeros already
        REQUIRE_FALSE(fixture.extension->isModified());
        REQUIRE(fixture.bcu->writeUserMemory(Fixture::MAPPER_START, data, sizeof(data)));
        REQUIRE(fixture.extension->isModified());
        REQUIRE(fixture.bcu->readUserMemory(Fixture::MAPPER_START, read, sizeof(read)));
        REQUIRE(read[1] == 0x22);
        REQUIRE(fixture.extension->flush());
        REQUIRE_FALSE(fixture.extension->isModified());
        REQUIRE(fixture.bcu->writeUserMemory(Fixture::MAPPER_START, data, sizeof(data)));
        REQUIRE_FALSE(fixture.extension->isModified());
        REQUIRE_FALSE(fixture.bcu->readUserMemory(Fixture::MAPPER_END, read, sizeof(read))); // over its end
    }

    SECTION("the loop flushes a change of the extension alone")
    {
        REQUIRE(fixture.bcu->userEeprom->writeUserEeprom()); // begin() changed it
        fixture.memoryWrite(Fixture::MAPPER_START, {0x11, 0x22});
        REQUIRE(fixture.extension->isModified());
        REQUIRE_FALSE(fixture.bcu->userEeprom->isModified());
        fixture.bcu->loop();
        REQUIRE(fixture.extension->isModified()); // waits for the write delay
        chip.timeNs += 100'000'000; // 100 ms later, millis() follows with the next access of the chip
        REQUIRE(fixture.bcu->userEeprom->loadState(OT_APPLICATION) == LS_UNLOADED); // an access of the chip
        fixture.bcu->loop();
        REQUIRE_FALSE(fixture.extension->isModified());
    }

    SECTION("the load state isn't Loaded while the extension can't be made persistent")
    {
        fixture.loadControlMem(OT_APPLICATION, LC_START_LOADING);
        REQUIRE(fixture.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADING);
        fixture.memoryWrite(Fixture::MAPPER_START, {0x11, 0x22});
        chip.stuckInWriteCycle = true;
        static_cast<void>(FAILS_HARD_IN_DEBUG(fixture.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED)));
        chip.stuckInWriteCycle = false; // the user EEPROM in the same chip can be read again
        // an error during the load process (KNX 03_05_01 4.23.2.3.2)
        REQUIRE(fixture.bcu->userEeprom->loadState(OT_APPLICATION) == LS_ERROR);
        REQUIRE(fixture.extension->isModified());
    }
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: a Memory_Write to a failed chip is answered as failed",
          "[mask0701][spiBackend][no_eeprom_pointer]")
{
    using Fixture = Mask0701Fixture;
    mask07xx::BackendChoice backend("spi");
    Fixture fixture;
    SpiEepromEmulator& chip = Fixture::spiChip();
    CHECK(mask07xx::memoryWriteResponseCount(fixture, TestAddress, {0xA5}) == 1);

    chip.ignoreWriteEnable = true;
    // fails in this write
    CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(fixture, TestAddress + 1, {0x5A})) == 0);
    chip.ignoreWriteEnable = false;
    REQUIRE(fixture.spiUserEeprom->failed());
    // failed before
    CHECK(FAILS_HARD_IN_DEBUG(mask07xx::memoryWriteResponseCount(fixture, TestAddress + 2, {0x33})) == 0);
    const uint8_t value = 0x33;
    CHECK_FALSE(fixture.bcu->writeUserMemory(TestAddress + 2, &value, 1));
}
