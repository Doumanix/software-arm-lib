/*
 * Tests of the user EEPROM backend in an external SPI EEPROM or FRAM (UserEepromSpi), with the emulated chip.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "test_user_eeprom.h"

#include <sblib/eib/userEepromSpi.h>
#include <sblib/timer.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

#include <numeric>
#include <random>

using Data = std::vector<uint8_t>;

namespace
{
constexpr uint32_t SIZE = 3072;
constexpr uint32_t DATA = UserEepromSpi::HEADER_SIZE; //!< chip address of the first data byte
constexpr uint32_t WRITE_TIME_US = 50;               //!< short write cycles keep the tests fast

Data readAll(const UserEepromBackend& backend)
{
    Data bytes(SIZE);
    backend.read(0, bytes.data(), SIZE);
    return bytes;
}

void write(UserEepromBackend& backend, const uint32_t offset, const Data& bytes)
{
    backend.write(offset, bytes.data(), static_cast<uint32_t>(bytes.size()));
}

/** A chip and a backend on it, like after a reset */
struct Board
{
    explicit Board(SpiEepromEmulator& chip) : eeprom(chip, SPI_EEPROM_M95512R), backend(eeprom, SIZE) {}
    SpiEeprom eeprom;
    UserEepromSpi backend;
};
}

TEST_CASE("User EEPROM in an SPI EEPROM", "[userEeprom][spiBackend]")
{
    setMillis(0);
    SpiEepromEmulator chip(SPI_EEPROM_M95512R, WRITE_TIME_US);

    SECTION("before begin nothing is read from the chip, reads return zeros and are counted")
    {
        Board board(chip);
        uint8_t value = 0x55;
        board.backend.read(0x370, &value, 1);
        REQUIRE(value == 0);
        REQUIRE(board.backend.earlyReads() == 1);
        REQUIRE(chip.busBytes == 0);
    }

    SECTION("begin formats an empty chip before the bus starts: zeros page by page, the header last")
    {
        Board board(chip);
        board.backend.begin();
        REQUIRE_FALSE(board.backend.failed());
        REQUIRE(board.backend.formatted());
        // 24 pages of data (the header has a page of its own), then the header
        REQUIRE(chip.writeCycles == 25);
        REQUIRE(Data(&chip.memory[0], &chip.memory[4]) == Data {'S', 'B', 'U', 'E'});
        REQUIRE(chip.memory[4] == UserEepromSpi::LAYOUT_VERSION);
        REQUIRE(chip.memory[6] == lowByte(SIZE));
        REQUIRE(chip.memory[7] == HIGH_BYTE(SIZE));
        REQUIRE(Data(&chip.memory[DATA], &chip.memory[DATA + SIZE]) == Data(SIZE, 0));
        REQUIRE(chip.memory[DATA + SIZE] == 0xff); // behind the user EEPROM nothing is touched
        REQUIRE(readAll(board.backend) == Data(SIZE, 0));

        Board rebooted(chip); // a formatted chip isn't formatted again
        const auto cycles = chip.writeCycles;
        rebooted.backend.begin();
        REQUIRE(chip.writeCycles == cycles);
    }

    SECTION("writes stay over a reset")
    {
        {
            Board board(chip);
            board.backend.begin();
            write(board.backend, 0x370, {1, 2, 3});
            board.backend.flush();
        }
        REQUIRE(Data(&chip.memory[DATA + 0x370], &chip.memory[DATA + 0x373]) == Data {1, 2, 3});
        Board rebooted(chip);
        rebooted.backend.begin();
        Data expected(SIZE, 0);
        expected[0x370] = 1;
        expected[0x371] = 2;
        expected[0x372] = 3;
        REQUIRE(readAll(rebooted.backend) == expected);
    }

    SECTION("a power loss while the first data page is written keeps the header")
    {
        {
            Board board(chip);
            board.backend.begin();
            write(board.backend, 0x10, {0x42});
        }
        const Data header(&chip.memory[0], &chip.memory[UserEepromSpi::HEADER_SIZE]);
        for (uint64_t failAt = 0; failAt < 40; failAt++)
        {
            {
                Board board(chip);
                board.backend.begin();
                chip.powerFailAfterBytes(failAt);
                write(board.backend, 0x00, {static_cast<uint8_t>(failAt + 1)}); // the page the header shared before
            }
            chip.powerOn();
            INFO("power loss at bus byte " << failAt);
            REQUIRE(Data(&chip.memory[0], &chip.memory[UserEepromSpi::HEADER_SIZE]) == header);
            Board rebooted(chip);
            rebooted.backend.begin();
            REQUIRE(readAll(rebooted.backend)[0x10] == 0x42); // not formatted again
        }
    }

    SECTION("a corrupted header makes begin format the chip again, it reads as zeros")
    {
        {
            Board board(chip);
            board.backend.begin();
            write(board.backend, 0x10, {0x42});
        }
        chip.memory[8] ^= 0x01; // CRC
        Board rebooted(chip);
        rebooted.backend.begin();
        REQUIRE(rebooted.backend.formatted());
        REQUIRE(readAll(rebooted.backend) == Data(SIZE, 0));
    }

    SECTION("a write like ETS does takes one write cycle, unchanged bytes none")
    {
        Board board(chip);
        board.backend.begin();
        write(board.backend, 0, {1});
        auto cycles = chip.writeCycles;
        write(board.backend, 0x400, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
        REQUIRE(chip.writeCycles - cycles == 1);

        cycles = chip.writeCycles;
        write(board.backend, 0x400, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
        REQUIRE(chip.writeCycles == cycles);
    }

    SECTION("no chip: failed, reads return zeros, writes are dropped")
    {
        chip.ignoreWriteEnable = true;
        Board board(chip);
        board.backend.begin();
        REQUIRE(board.backend.failed());
        write(board.backend, 0x10, {0x42});
        REQUIRE(readAll(board.backend) == Data(SIZE, 0));
        REQUIRE(chip.writeCycles == 0);
    }

    SECTION("random writes read back like a plain memory, also after a reset")
    {
        Data model(SIZE, 0);
        std::mt19937 random(0x25);
        auto board = std::make_unique<Board>(chip);
        board->backend.begin();
        for (int step = 0; step < 200; step++)
        {
            const uint32_t offset = random() % SIZE;
            const uint32_t length = 1 + random() % std::min<uint32_t>(16, SIZE - offset);
            Data bytes(length);
            for (auto& b : bytes)
            {
                b = 0;
                if (random() % 3 != 0)
                {
                    b = static_cast<uint8_t>(random());
                }
            }
            write(board->backend, offset, bytes);
            std::copy(bytes.begin(), bytes.end(), model.begin() + offset);
            if (step % 50 == 49)
            {
                board = std::make_unique<Board>(chip);
                board->backend.begin();
            }
            REQUIRE(readAll(board->backend) == model);
        }
        REQUIRE(chip.violations == 0);
    }
}

TEST_CASE("User EEPROM in an SPI EEPROM reports changes, its write cycle and errors", "[userEeprom][spiBackend]")
{
    setMillis(0);
    SpiEepromEmulator chip(SPI_EEPROM_M95512R, WRITE_TIME_US);
    const Data value {0x42};

    SECTION("write tells if a byte changed")
    {
        Board board(chip);
        CHECK_FALSE(board.backend.write(0x10, value.data(), 1)); // before begin
        board.backend.begin();
        CHECK_FALSE(board.backend.write(0x10, Data {0, 0}.data(), 2)); // an empty chip reads as zeros already
        CHECK(board.backend.write(0x10, value.data(), 1));
        CHECK_FALSE(board.backend.write(0x10, value.data(), 1));
        CHECK(board.backend.write(0x10, Data {0x42, 0x43}.data(), 2));
    }

    SECTION("busy while the chip is in its write cycle, flush waits for its end")
    {
        Board board(chip);
        CHECK_FALSE(board.backend.busy()); // before begin the chip isn't asked
        board.backend.begin();
        CHECK(board.backend.flush()); // begin() formatted the empty chip, the header is in its write cycle
        CHECK_FALSE(board.backend.busy());
        CHECK(board.backend.write(0x10, value.data(), 1));
        const auto busBytes = chip.busBytes;
        CHECK(board.backend.busy());
        CHECK(chip.busBytes - busBytes == 2); // one status read, no waiting
        CHECK(board.backend.flush());
        CHECK_FALSE(board.backend.busy());
        CHECK(board.backend.flush()); // nothing to wait for
    }

    SECTION("a FRAM is never busy")
    {
        SpiEepromEmulator fram(SPI_FRAM_MB85RS256B, 0);
        SpiEeprom eeprom(fram, SPI_FRAM_MB85RS256B);
        UserEepromSpi backend(eeprom, SIZE);
        backend.begin();
        CHECK(backend.write(0x10, value.data(), 1));
        CHECK_FALSE(backend.busy());
        CHECK(backend.flush());
    }

    SECTION("a write cycle that doesn't end: flush fails, then the chip counts as failed")
    {
        Board board(chip);
        board.backend.begin();
        CHECK(board.backend.write(0x10, value.data(), 1));
        CHECK(board.backend.flush());

        chip.stuckInWriteCycle = true;
        CHECK(board.backend.write(0x11, value.data(), 1));
        CHECK(board.backend.busy());
        CHECK_FALSE(board.backend.flush());
        CHECK(board.backend.failed());
        CHECK_FALSE(board.backend.busy());
        CHECK_FALSE(board.backend.write(0x12, value.data(), 1));
        CHECK_FALSE(board.backend.flush());
    }

    SECTION("a write the chip doesn't accept: the chip counts as failed, flush fails")
    {
        Board board(chip);
        board.backend.begin();
        CHECK(board.backend.write(0x10, value.data(), 1));
        CHECK(board.backend.flush());

        chip.ignoreWriteEnable = true;
        CHECK(board.backend.write(0x11, value.data(), 1)); // the chip may have taken a part of a failed write
        CHECK(board.backend.failed());
        CHECK_FALSE(board.backend.write(0x12, value.data(), 1));
        CHECK_FALSE(board.backend.flush());
    }

    SECTION("formatting fails: nothing changed, flush fails")
    {
        Board board(chip);
        chip.ignoreWriteEnable = true;
        board.backend.begin(); // formats the empty chip
        CHECK_FALSE(board.backend.write(0x10, value.data(), 1));
        CHECK(board.backend.failed());
        CHECK_FALSE(board.backend.formatted());
        CHECK_FALSE(board.backend.flush());
    }

    SECTION("the user EEPROM waits for the write cycle, then writes")
    {
        Board board(chip);
        board.backend.begin();
        TestUserEeprom eeprom(0x100, SIZE, &board.backend);
        CHECK(eeprom.setUInt8(0x110, 0x5A));
        CHECK(board.backend.flush());

        chip.stuckInWriteCycle = true;
        CHECK(eeprom.setUInt8(0x111, 0x5B));
        CHECK(eeprom.isModified());
        chip.timeNs += 5'000'000; // 5 ms later, within the write timeout; millis() follows with the next access
        CHECK(board.backend.busy());
        CHECK_FALSE(eeprom.writeDelayElapsed());

        chip.stuckInWriteCycle = false;
        chip.timeNs += 100'000'000; // the write delay of the user EEPROM
        CHECK(eeprom.writeDelayElapsed());
        CHECK(eeprom.writeUserEeprom());
        CHECK_FALSE(eeprom.isModified());
        CHECK(chip.memory[DATA + 0x11] == 0x5B);
    }

    SECTION("a write cycle without end: not busy after the write timeout, the user EEPROM reports the failure")
    {
        Board board(chip);
        board.backend.begin();
        TestUserEeprom eeprom(0x100, SIZE, &board.backend);
        CHECK(board.backend.flush());

        chip.stuckInWriteCycle = true;
        CHECK(eeprom.setUInt8(0x111, 0x5B));
        CHECK(board.backend.busy());
        chip.timeNs += 100'000'000; // 100 ms later, longer than the write timeout (10 ms) and the write delay
        CHECK_FALSE(board.backend.busy());
        CHECK(eeprom.writeDelayElapsed()); // BcuDefault::loop() would flush now
        CHECK_FALSE(eeprom.writeUserEeprom());
        CHECK(board.backend.failed());
        CHECK(eeprom.isModified());
        chip.stuckInWriteCycle = false;
    }
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: power loss during a download", "[poc][spiBackend]")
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
    for (uint64_t failAt = 0; failAt <= downloadBytes + 7; failAt += 7)
    {
        F f; // erases the chip and boots
        chip.powerFailAfterBytes(failAt);
        f.downloadTables();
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
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: group addresses without SPI in the bus interrupt",
          "[poc][spiBackend]")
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

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: the extension of the user memory", "[poc][spiBackend]")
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

    SECTION("the load state isn't set while the extension can't be made persistent")
    {
        f.loadControlMem(OT_APPLICATION, LC_START_LOADING);
        REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADING);
        f.memoryWrite(F::MAPPER_START, {0x11, 0x22});
        chip.stuckInWriteCycle = true;
        f.loadControlMem(OT_APPLICATION, LC_LOAD_COMPLETED);
        chip.stuckInWriteCycle = false; // the user EEPROM in the same chip can be read again
        REQUIRE(f.bcu->userEeprom->loadState(OT_APPLICATION) == LS_LOADING);
        REQUIRE(f.extension->isModified());
    }
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: a failed chip isn't flushed in every loop()",
          "[poc][spiBackend]")
{
    using F = Mask0701Fixture;
    mask07xx::BackendChoice backend("spi");
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    SpiEepromEmulator& chip = F::spiChip();
    f.bcu->setUsrCallback(&flushes);
    mask07xx::flush(f);

    chip.ignoreWriteEnable = true; // the chip fails
    f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0xA5});
    chip.ignoreWriteEnable = false;
    REQUIRE(f.spiUserEeprom->failed());
    REQUIRE(f.bcu->userEeprom->isModified()); // the chip may have taken a part, a flush reports the failure

    // The failed chip isn't accessed any more, millis() can be set directly
    const uint32_t start = millis();
    const std::vector<uint32_t> times = mask07xx::loopUntil(f, flushes, start + 600000);
    REQUIRE(times.size() == BcuDefault::FLUSH_ATTEMPTS);
    CHECK(times[0] - start <= 60); // after the write delay
    std::vector<uint32_t> waits;
    for (size_t i = 1; i < times.size(); i++)
    {
        waits.push_back(times[i] - times[i - 1]);
    }
    CHECK(waits == std::vector<uint32_t> {1000, 2000, 4000, 8000, 16000, 32000, 64000});
    CHECK(f.bcu->flushGivenUp());
    CHECK(f.bcu->userEeprom->isModified());
    f.bcu->setUsrCallback(nullptr);
}

TEST_CASE("A failure of the SPI backend reaches the writer of the user EEPROM", "[userEeprom][spiBackend]")
{
    setMillis(0);
    SpiEepromEmulator chip(SPI_EEPROM_M95512R, WRITE_TIME_US);
    Board board(chip);
    board.backend.begin();
    TestUserEeprom eeprom(0x100, SIZE, &board.backend);
    CHECK(eeprom.setUInt8(0x110, 0x5A));
    CHECK(eeprom.writeUserEeprom());

    chip.ignoreWriteEnable = true;
    CHECK_FALSE(eeprom.setUInt8(0x111, 0x5B)); // the failing write itself is reported
    CHECK(board.backend.failed());
    CHECK(eeprom.isModified()); // the chip may have taken a part, the flush reports the failure as well
    CHECK_FALSE(eeprom.writeUserEeprom());

    eeprom.modified(false); // e.g. the state after a restart: the chip still fails
    CHECK_FALSE(eeprom.setUInt8(0x112, 0x5C)); // reported: a Memory_Write is answered as failed
    CHECK_FALSE(eeprom.isModified());          // nothing written, nothing to flush
    CHECK(chip.memory[DATA + 0x12] != 0x5C);
}

TEST_CASE("MASK0701 with the user EEPROM in an SPI EEPROM: a Memory_Write to a failed chip is answered as failed",
          "[poc][spiBackend]")
{
    using F = Mask0701Fixture;
    mask07xx::BackendChoice backend("spi");
    mask07xx::FlushTimes flushes; // outlives the fixture
    F f;
    SpiEepromEmulator& chip = F::spiChip();
    f.bcu->setUsrCallback(&flushes);
    CHECK(mask07xx::memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x20, {0xA5}) == 1);

    chip.ignoreWriteEnable = true;
    CHECK(mask07xx::memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x21, {0x5A}) == 0); // fails in this write
    chip.ignoreWriteEnable = false;
    REQUIRE(f.spiUserEeprom->failed());
    CHECK(mask07xx::memoryWriteResponseCount(f, F::USER_EEPROM_FIRST + 0x22, {0x33}) == 0); // failed before
    const uint8_t value = 0x33;
    CHECK_FALSE(f.bcu->writeUserMemory(F::USER_EEPROM_FIRST + 0x22, &value, 1));

    // The failed chip isn't accessed any more, millis() can be set directly. After giving up, writes don't
    // start new flushes: they change nothing.
    const uint32_t start = millis();
    std::vector<uint32_t> times = mask07xx::loopUntil(f, flushes, start + 600000);
    REQUIRE(times.size() == BcuDefault::FLUSH_ATTEMPTS);
    REQUIRE(f.bcu->flushGivenUp());
    CHECK_FALSE(f.memoryWrite(F::USER_EEPROM_FIRST + 0x23, {0x44}));
    times = mask07xx::loopUntil(f, flushes, start + 700000);
    CHECK(times.empty());
    f.bcu->setUsrCallback(nullptr);
}
