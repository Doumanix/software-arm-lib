/*
 * Tests of the extension of the user memory (UserMemoryExtension), with the user EEPROM backend in an emulated SPI
 * EEPROM.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "../fatal_error_throws.h"

#include <spi_eeprom_emulator.h>
#include <sblib/eib/userEepromSpi.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/timer.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

#include <cstdint>

namespace
{
constexpr uint32_t START = 0x6000; //!< virtual address of the extension, see userMemoryExtension.h
constexpr uint32_t SIZE = 256;
constexpr uint32_t WRITE_TIME_US = 50; //!< short write cycles keep the tests fast
constexpr uint32_t DELAY_MS = UserMemoryExtension::WRITE_DELAY_MS;
constexpr uint64_t NS_PER_MS = 1'000'000;

/** A chip, a backend on it and the extension it keeps, like after a reset */
struct Board
{
    explicit Board(SpiEepromEmulator& chip) :
        eeprom(chip, SPI_EEPROM_M95512R),
        backend(eeprom, SIZE),
        extension(START, SIZE, &backend)
    {}
    SpiEeprom eeprom;
    UserEepromSpi backend;
    UserMemoryExtension extension;
};

/**
 * Sets the time to @p ms, millis() included. millis() follows the clock of the emulated chip only while the chip is
 * accessed (spi_eeprom_emulator.cpp, updateTime()).
 */
void setTime(SpiEepromEmulator& chip, const uint64_t ms)
{
    chip.timeNs = ms * NS_PER_MS;
    setMillis(static_cast<unsigned int>(ms));
}
}

TEST_CASE("UserMemoryExtension: the range and the backend", "[user_memory_extension]")
{
    setMillis(0);
    SpiEepromEmulator chip(SPI_EEPROM_M95512R, WRITE_TIME_US);
    Board board(chip);
    board.backend.begin();

    SECTION("reads and writes inside its range reach the backend")
    {
        const uint8_t written = 0x5A;
        CHECK(board.extension.write(START + SIZE - 1, &written, 1));
        uint8_t value = 0;
        board.backend.read(SIZE - 1, &value, 1);
        CHECK(value == 0x5A);
        CHECK(board.extension.read(START + SIZE - 1, &value, 1));
        CHECK(value == 0x5A);
        CHECK_FALSE(board.extension.read(START + SIZE, &value, 1));
        CHECK_FALSE(board.extension.write(START - 1, &value, 1));
    }

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
    SECTION("the backend must have the size of the extension")
    {
        CHECK_THROWS(UserMemoryExtension(START, SIZE + 1, &board.backend));
        CHECK_THROWS(UserMemoryExtension(START, SIZE - 1, &board.backend));
        CHECK_NOTHROW(UserMemoryExtension(START, SIZE, &board.backend));
    }

    SECTION("there is no pointer into the extension, also not outside of its range")
    {
        const UserMemoryExtension& readOnly = board.extension;
        CHECK_THROWS(board.extension[START]);
        CHECK_THROWS(board.extension[START + SIZE]);
        CHECK_THROWS(readOnly[START]);
        CHECK_THROWS(readOnly[START - 1]);
    }
#endif
}

TEST_CASE("UserMemoryExtension: flush and failures of the backend", "[user_memory_extension]")
{
    setMillis(0);
    SpiEepromEmulator chip(SPI_EEPROM_M95512R, WRITE_TIME_US);
    const uint8_t value = 0x42;

    SECTION("only a change is flushed")
    {
        Board board(chip);
        board.backend.begin();
        CHECK(board.extension.write(START + 0x10, &value, 1));
        CHECK(board.extension.isModified());
        CHECK(board.extension.flush());
        CHECK_FALSE(board.extension.isModified());
        CHECK(board.extension.write(START + 0x10, &value, 1)); // the same value again
        CHECK_FALSE(board.extension.isModified());
    }

    SECTION("a flush without a change succeeds, also with a failed backend")
    {
        chip.ignoreWriteEnable = true; // formatting in begin() fails
        Board board(chip);
        board.backend.begin();
        REQUIRE(board.backend.failed());
        CHECK(board.extension.flush());
        CHECK_FALSE(board.extension.isModified());
        CHECK_FALSE(board.extension.flushHeld());
    }

    SECTION("a write to a failed backend is reported as failed")
    {
        Board board(chip);
        board.backend.begin();
        CHECK(board.extension.write(START + 0x10, &value, 1));
        CHECK(board.extension.flush());

        chip.ignoreWriteEnable = true;
        CHECK_FALSE(board.extension.write(START + 0x11, &value, 1)); // the failing write itself
        CHECK(board.backend.failed());
        CHECK_FALSE(board.extension.write(START + 0x12, &value, 1)); // and every write after it
        CHECK_FALSE(board.extension.flush());
        CHECK(board.extension.flushHeld());
    }
}

TEST_CASE("UserMemoryExtension: the write delay", "[user_memory_extension]")
{
    setMillis(0);
    SpiEepromEmulator chip(SPI_EEPROM_M95512R, WRITE_TIME_US);
    Board board(chip);
    board.backend.begin();
    const uint8_t value = 0x42;

    SECTION("elapsed after the write delay, not before and not without a change")
    {
        setTime(chip, 1000);
        CHECK_FALSE(board.extension.writeDelayElapsed());
        CHECK(board.extension.write(START + 0x10, &value, 1));
        setTime(chip, 1000 + DELAY_MS - 1);
        CHECK_FALSE(board.extension.writeDelayElapsed());
        setTime(chip, 1000 + DELAY_MS + 1);
        CHECK(board.extension.writeDelayElapsed());
        CHECK(board.extension.flush());
        CHECK_FALSE(board.extension.writeDelayElapsed());
    }

    SECTION("not elapsed while the backend is busy")
    {
        CHECK(board.extension.write(START + 0x10, &value, 1));
        setTime(chip, DELAY_MS + 10);
        REQUIRE(board.backend.flush()); // the write cycle of the extension has ended
        chip.stuckInWriteCycle = true;
        const uint8_t other = 0x43;
        CHECK(board.backend.write(0x80, &other, 1)); // the backend alone starts a write cycle
        CHECK(board.backend.busy());
        CHECK_FALSE(board.extension.writeDelayElapsed());

        chip.stuckInWriteCycle = false;
        setTime(chip, DELAY_MS + 11);
        CHECK_FALSE(board.backend.busy());
        CHECK(board.extension.writeDelayElapsed());
    }

    SECTION("over the overflow of millis()")
    {
        constexpr uint64_t WRAP = uint64_t {1} << 32; //!< millis() is 32 bit and starts at 0 again
        setTime(chip, WRAP - 10);
        CHECK(board.extension.write(START + 0x10, &value, 1)); // the write delay ends behind the overflow
        setTime(chip, WRAP - 5);
        CHECK_FALSE(board.extension.writeDelayElapsed());
        setTime(chip, WRAP + DELAY_MS - 20);
        CHECK_FALSE(board.extension.writeDelayElapsed());
        setTime(chip, WRAP + DELAY_MS);
        CHECK(board.extension.writeDelayElapsed());
    }
}
