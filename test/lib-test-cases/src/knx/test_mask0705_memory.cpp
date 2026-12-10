/*
 * Characterization tests of BcuDefault::processApciMemoryOperation() on a MASK0705
 *
 * Holds the current behavior of A_Memory_Write/A_Memory_Read on a MASK0705: the user EEPROM at 0x3F00-0x4AFF, user RAM,
 * MemMapper, length 0/1/n, range boundaries, auto response and the load state address. The tests document the current
 * behavior, even where it looks wrong. MASK0705 adds nothing to the MASK0701 memory layout.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0705_fixture.h"

#include <sblib/eib/apci.h>

#include <algorithm>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0705Fixture;
using Data = std::vector<uint8_t>;

static const Data PATTERN = {0xCA, 0xFE, 0xBA, 0xBE};

TEST_CASE("MASK0705 memory ranges", "[memory][mask0705][no_eeprom_pointer]")
{
    F f;
    f.bcu->userEeprom->modified(false); // the first start on empty flash marks it as modified

    SECTION("user EEPROM, first and last bytes")
    {
        for (const uint32_t address : {F::USER_EEPROM_FIRST, F::USER_EEPROM_FIRST + 0x20, F::USER_EEPROM_LAST - 3})
        {
            REQUIRE(f.memoryWrite(address, PATTERN) == false); // no response without DEVCTRL_MEM_AUTO_RESPONSE
            REQUIRE(f.bcu->userEeprom->isModified());
            REQUIRE(f.mirrorByte(address) == PATTERN[0]);
            REQUIRE(f.mirrorByte(address + 3) == PATTERN[3]);

            const auto result = f.memoryRead(address, 4);
            REQUIRE(result.count == 4);
            REQUIRE(result.data == PATTERN);
        }
    }

    SECTION("length 1")
    {
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, {0x5A});
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST + 0x21) == 0);
        REQUIRE(f.memoryRead(F::USER_EEPROM_FIRST + 0x20, 1).data == Data {0x5A});
    }

    SECTION("length 12 is the largest number of a standard frame")
    {
        const Data twelve = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, twelve);
        const auto result = f.memoryRead(F::USER_EEPROM_FIRST + 0x20, 12);
        REQUIRE(result.count == 12);
        REQUIRE(result.data == twelve);
    }

    SECTION("MemMapper, the mirror stays untouched")
    {
        constexpr uint32_t address = F::MAPPER_START + 0x10;
        f.memoryWrite(address, PATTERN);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }

    SECTION("MemMapper over a 256 byte page boundary")
    {
        constexpr uint32_t address = F::MAPPER_START + 0xFE;
        f.memoryWrite(address, PATTERN);
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }

    SECTION("user RAM")
    {
        constexpr uint32_t address = F::RAM_START + 0x10;
        f.memoryWrite(address, PATTERN);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
        REQUIRE(f.bcu->userRam->userRamData[0x10] == PATTERN[0]);
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }

    SECTION("status address outside of the user RAM range")
    {
        const auto result = f.memoryRead(0x60, 1);
        REQUIRE(result.count == 1);
        REQUIRE(result.data[0] == f.bcu->userRam->status());
    }

    SECTION("unknown address, also directly below the user EEPROM")
    {
        REQUIRE(f.memoryRead(0x2000, 4).count == 0);
        REQUIRE(f.memoryRead(F::USER_EEPROM_FIRST - 1, 1).count == 0);
        f.memoryWrite(0x2000, PATTERN);
        f.memoryWrite(F::USER_EEPROM_FIRST - 1, {0x77});
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
    }
}

TEST_CASE("MASK0705 memory lengths", "[memory][mask0705][no_eeprom_pointer]")
{
    F f;
    uint8_t buffer[16] = {};

    SECTION("length zero is an error")
    {
        REQUIRE_FALSE(f.bcu->processApciMemoryOperation(F::USER_EEPROM_FIRST, buffer, 0, true));
        REQUIRE_FALSE(f.bcu->processApciMemoryOperation(F::USER_EEPROM_FIRST, buffer, 0, false));
        REQUIRE(f.memoryRead(F::USER_EEPROM_FIRST, 0).count == 0);
    }

    SECTION("address overflow is an error")
    {
        REQUIRE_FALSE(f.bcu->processApciMemoryOperation(0xFFFFFFFF, buffer, 2, true));
    }

#if SBLIB_MAX_APDU_LENGTH <= SBLIB_STANDARD_APDU_MAX_LENGTH
    // with extended frames the response carries the 15 bytes in an extended frame, see test_prot_memory_lf.cpp
    SECTION("a number above 12 is answered with number 0")
    {
        REQUIRE(f.memoryRead(F::USER_EEPROM_FIRST, 15).count == 0);
    }
#endif
}

TEST_CASE("MASK0705 memory operations over range boundaries", "[memory][mask0705][no_eeprom_pointer]")
{
    SECTION("end of the user EEPROM into unmapped memory: all or nothing on read, partly on write")
    {
        F f;
        constexpr uint32_t address = F::USER_EEPROM_LAST - 1;
        f.bcu->userEeprom->modified(false);

        REQUIRE(f.memoryRead(address, 4).count == 0);

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(address) == PATTERN[0]);
        REQUIRE(f.mirrorByte(address + 1) == PATTERN[1]);
        REQUIRE(f.bcu->userEeprom->isModified()); // partly written and marked as modified, although it failed
    }

    SECTION("end of the user RAM into unmapped memory: partly on write")
    {
        F f;
        constexpr uint32_t address = F::RAM_END - 1;

        REQUIRE(f.memoryRead(address, 4).count == 0);

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.bcu->userRam->userRamData[F::RAM_END - F::RAM_START] == PATTERN[1]);
    }

    SECTION("end of the MemMapper into unmapped memory: byte by byte, partly on write")
    {
        F f;
        constexpr uint32_t address = F::MAPPER_END - 1;

        REQUIRE(f.memoryRead(address, 4).count == 0);

        f.memoryWrite(address, PATTERN);
        const auto result = f.memoryRead(address, 2);
        REQUIRE(result.count == 2);
        REQUIRE(result.data == Data {PATTERN[0], PATTERN[1]});
    }

    SECTION("user EEPROM into a MemMapper range")
    {
        F f({{F::USER_EEPROM_LAST + 1, 0x100}});
        constexpr uint32_t address = F::USER_EEPROM_LAST - 1;

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(address) == PATTERN[0]);
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }

    SECTION("MemMapper range into the user EEPROM")
    {
        F f({{F::USER_EEPROM_FIRST - 0x100, 0x100}});
        constexpr uint32_t address = F::USER_EEPROM_FIRST - 2;

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(F::USER_EEPROM_FIRST) == PATTERN[2]);
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }

    SECTION("a MemMapper range hides the user EEPROM it overlaps")
    {
        F f({{F::USER_EEPROM_FIRST + 0x100, 0x100}});
        constexpr uint32_t address = F::USER_EEPROM_FIRST + 0x100;

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(address) == 0);
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }
}

TEST_CASE("MASK0705 memory write with auto response", "[memory][mask0705][no_eeprom_pointer]")
{
    F f;
    f.bcu->userRam->deviceControl() = DEVCTRL_MEM_AUTO_RESPONSE;

    SECTION("successful write is answered")
    {
        REQUIRE(f.memoryWrite(F::USER_EEPROM_FIRST + 0x20, PATTERN));
    }

    SECTION("failed write is answered with number 0")
    {
        constexpr uint16_t address = 0x2000;
        uint8_t telegram[32] = {};
        uint8_t sendBuffer[32] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[7] = static_cast<uint8_t>(PATTERN.size());
        telegram[8] = HIGH_BYTE(address);
        telegram[9] = lowByte(address);
        std::copy(PATTERN.begin(), PATTERN.end(), &telegram[10]);
        const auto length = static_cast<uint8_t>(10 + PATTERN.size() + 1); // with checksum
        REQUIRE(f.bcu->processApci(APCI_MEMORY_WRITE_PDU, telegram, length, sendBuffer));
        REQUIRE(apciCommand(sendBuffer) == APCI_MEMORY_RESPONSE_PDU);
        REQUIRE((sendBuffer[7] & 0x3f) == 0); // number 0
        REQUIRE(makeWord(sendBuffer[8], sendBuffer[9]) == address);
    }
}

TEST_CASE("MASK0705 load control and load state addresses", "[memory][mask0705][no_eeprom_pointer]")
{
    F f;

    SECTION("load state address reads the load state bytes")
    {
        constexpr uint32_t LOAD_STATE_ADDRESS = 0xB6E9;
        for (uint8_t i = 0; i < INTERFACE_OBJECT_COUNT; i++)
        {
            REQUIRE(f.bcu->userEeprom->setLoadState(i, static_cast<uint8_t>(0x10 + i)));
        }
        for (uint8_t i = 0; i < INTERFACE_OBJECT_COUNT; i++)
        {
            REQUIRE(f.memoryRead(LOAD_STATE_ADDRESS + i, 1).data == Data {static_cast<uint8_t>(0x10 + i)});
        }
        REQUIRE(f.memoryRead(LOAD_STATE_ADDRESS + INTERFACE_OBJECT_COUNT, 1).count == 0);
    }

    SECTION("load state address cannot be written")
    {
        f.memoryWrite(0xB6E9, {LS_LOADED});
        REQUIRE(f.bcu->userEeprom->loadState(0) == LS_UNLOADED);
    }

    SECTION("load state bytes of the user EEPROM are at 0x3F70, the BCU2 address 0x470 is not mapped")
    {
        REQUIRE(f.bcu->userEeprom->setLoadState(OT_ADDR_TABLE, LS_LOADED));
        REQUIRE(f.memoryRead(F::LOAD_STATE + OT_ADDR_TABLE, 1).data == Data {LS_LOADED});
        REQUIRE(f.memoryRead(0x470 + OT_ADDR_TABLE, 1).count == 0);
    }
}
