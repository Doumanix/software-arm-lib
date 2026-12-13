/*
 * Characterization tests of BcuDefault::processApciMemoryOperation() on a MASK0701
 *
 * These tests document the current behavior, even where it looks wrong.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"

#include <sblib/eib/apci.h>
#include <sblib/timer.h>

#include <algorithm>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using Data = std::vector<uint8_t>;

static const Data PATTERN = {0xCA, 0xFE, 0xBA, 0xBE};

TEST_CASE("MASK0701 memory ranges", "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;
    f.bcu->userEeprom->modified(false); // the first start on empty flash marks it as modified, see [loadstate]

    SECTION("user EEPROM, first and last byte")
    {
        for (const uint32_t address : {Mask0701Fixture::USER_EEPROM_FIRST + 0x20, Mask0701Fixture::USER_EEPROM_LAST - 3})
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

    SECTION("MemMapper, the mirror stays untouched")
    {
        constexpr uint32_t address = Mask0701Fixture::MAPPER_START + 0x10;
        f.memoryWrite(address, PATTERN);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());

        const auto result = f.memoryRead(address, 4);
        REQUIRE(result.count == 4);
        REQUIRE(result.data == PATTERN);
    }

    SECTION("MemMapper over a 256 byte page boundary")
    {
        constexpr uint32_t address = Mask0701Fixture::MAPPER_START + 0xFE;
        f.memoryWrite(address, PATTERN);

        const auto result = f.memoryRead(address, 4);
        REQUIRE(result.count == 4);
        REQUIRE(result.data == PATTERN);
    }

    SECTION("user RAM")
    {
        constexpr uint32_t address = Mask0701Fixture::RAM_START + 0x10;
        f.memoryWrite(address, PATTERN);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
        REQUIRE(f.bcu->userRam->userRamData[0x10] == PATTERN[0]);

        const auto result = f.memoryRead(address, 4);
        REQUIRE(result.count == 4);
        REQUIRE(result.data == PATTERN);
    }

    SECTION("status address outside of the user RAM range")
    {
        const auto result = f.memoryRead(0x60, 1);
        REQUIRE(result.count == 1);
        REQUIRE(result.data[0] == f.bcu->userRam->status());
    }

    SECTION("unknown address")
    {
        REQUIRE(f.memoryRead(0x2000, 4).count == 0);
        f.memoryWrite(0x2000, PATTERN);
        REQUIRE_FALSE(f.bcu->userEeprom->isModified());
    }
}

TEST_CASE("MASK0701 memory lengths", "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;
    uint8_t buffer[16] = {};

    SECTION("length zero is an error")
    {
        REQUIRE_FALSE(f.bcu->processApciMemoryOperation(Mask0701Fixture::USER_EEPROM_FIRST, buffer, 0, true));
        REQUIRE_FALSE(f.bcu->processApciMemoryOperation(Mask0701Fixture::USER_EEPROM_FIRST, buffer, 0, false));
        REQUIRE(f.memoryRead(Mask0701Fixture::USER_EEPROM_FIRST, 0).count == 0);
    }

    SECTION("address overflow is an error")
    {
        REQUIRE_FALSE(f.bcu->processApciMemoryOperation(0xFFFFFFFF, buffer, 2, true));
    }

#if SBLIB_MAX_APDU_LENGTH <= SBLIB_STANDARD_APDU_MAX_LENGTH
    // with extended frames the response carries the 15 bytes in an extended frame, see test_prot_memory_lf.cpp
    SECTION("a number above 12 is answered with number 0")
    {
        const auto result = f.memoryRead(Mask0701Fixture::USER_EEPROM_FIRST, 15);
        REQUIRE(result.count == 0);
    }
#endif
}

TEST_CASE("MASK0701 memory operations over range boundaries", "[mask0701][memory][no_eeprom_pointer]")
{
    SECTION("end of the user EEPROM into unmapped memory: all or nothing on read, partly on write")
    {
        Mask0701Fixture f;
        constexpr uint32_t address = Mask0701Fixture::USER_EEPROM_LAST - 1;
        f.bcu->userEeprom->modified(false);

        REQUIRE(f.memoryRead(address, 4).count == 0);

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(address) == PATTERN[0]);
        REQUIRE(f.mirrorByte(address + 1) == PATTERN[1]);
        REQUIRE(f.bcu->userEeprom->isModified()); // partly written and marked as modified, although the operation failed
    }

    SECTION("end of the user RAM into unmapped memory: partly on write")
    {
        Mask0701Fixture f;
        constexpr uint32_t address = Mask0701Fixture::RAM_END - 1;

        REQUIRE(f.memoryRead(address, 4).count == 0);

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.bcu->userRam->userRamData[Mask0701Fixture::RAM_END - Mask0701Fixture::RAM_START] == PATTERN[1]);
    }

    SECTION("end of the MemMapper into unmapped memory: byte by byte, partly on write")
    {
        Mask0701Fixture f;
        constexpr uint32_t address = Mask0701Fixture::MAPPER_END - 1;

        REQUIRE(f.memoryRead(address, 4).count == 0);

        f.memoryWrite(address, PATTERN);
        const auto result = f.memoryRead(address, 2);
        REQUIRE(result.count == 2);
        REQUIRE(result.data == Data {PATTERN[0], PATTERN[1]});
    }

    SECTION("user EEPROM into a MemMapper range")
    {
        Mask0701Fixture f({{Mask0701Fixture::USER_EEPROM_LAST + 1, 0x100}});
        constexpr uint32_t address = Mask0701Fixture::USER_EEPROM_LAST - 1;

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(address) == PATTERN[0]);

        const auto result = f.memoryRead(address, 4);
        REQUIRE(result.count == 4);
        auto expected = PATTERN;
        if (Mask0701Fixture::flashBackend())
        {
            // The extension in the flash shares the cache with the user EEPROM: writing it wrote the last page of the
            // user EEPROM back, its last byte is the valid marker and reads as 0 since then
            expected[1] = 0;
        }
        REQUIRE(result.data == expected);
    }

    SECTION("MemMapper range into the user EEPROM")
    {
        Mask0701Fixture f({{Mask0701Fixture::USER_EEPROM_FIRST - 0x100, 0x100}});
        constexpr uint32_t address = Mask0701Fixture::USER_EEPROM_FIRST - 2;

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(Mask0701Fixture::USER_EEPROM_FIRST) == PATTERN[2]);

        const auto result = f.memoryRead(address, 4);
        REQUIRE(result.count == 4);
        REQUIRE(result.data == PATTERN);
    }

    SECTION("a MemMapper range hides the user EEPROM it overlaps")
    {
        Mask0701Fixture f({{Mask0701Fixture::USER_EEPROM_FIRST + 0x100, 0x100}});
        constexpr uint32_t address = Mask0701Fixture::USER_EEPROM_FIRST + 0x100;

        f.memoryWrite(address, PATTERN);
        REQUIRE(f.mirrorByte(address) == 0);
        REQUIRE(f.memoryRead(address, 4).data == PATTERN);
    }
}

TEST_CASE("MASK0701 memory write with auto response", "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;
    f.bcu->userRam->deviceControl() = DEVCTRL_MEM_AUTO_RESPONSE;

    SECTION("successful write is answered")
    {
        REQUIRE(f.memoryWrite(Mask0701Fixture::USER_EEPROM_FIRST + 0x20, PATTERN));
    }

    SECTION("failed write is answered with number 0")
    {
        // like Mask0701Fixture::memoryWrite(), but the response is checked as well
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

TEST_CASE("MASK0701 load control and load state addresses", "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;

    SECTION("load state address reads the load state bytes")
    {
        constexpr uint32_t LOAD_STATE_ADDRESS = 0xB6E9;
        for (uint8_t i = 0; i < InterfaceObjectCount; i++)
        {
            REQUIRE(f.bcu->userEeprom->setLoadState(i, static_cast<uint8_t>(0x10 + i)));
        }
        for (uint8_t i = 0; i < InterfaceObjectCount; i++)
        {
            REQUIRE(f.memoryRead(LOAD_STATE_ADDRESS + i, 1).data == Data {static_cast<uint8_t>(0x10 + i)});
        }
        REQUIRE(f.memoryRead(LOAD_STATE_ADDRESS + InterfaceObjectCount, 1).count == 0);

        // length is not limited, so this reads behind the load states into the table pointers
        f.bcu->userEeprom->setAddrTabAddr(0x4000);
        const auto result = f.memoryRead(LOAD_STATE_ADDRESS + 7, 3);
        REQUIRE(result.count == 3);
        REQUIRE(result.data == Data {0x17, 0x00, 0x40});
    }

    SECTION("load state address can't be written")
    {
        f.memoryWrite(0xB6E9, {LS_LOADED});
        REQUIRE(f.bcu->userEeprom->loadState(0) == LS_UNLOADED);
    }

    SECTION("load control of an unknown object is refused, the failed write is answered with number 0")
    {
        f.bcu->userRam->deviceControl() = DEVCTRL_MEM_AUTO_RESPONSE;
        REQUIRE(f.loadControlMem(InterfaceObjectCount, LC_START_LOADING) == true);
        REQUIRE(f.loadControlMem(OT_ADDR_TABLE, LC_START_LOADING) == true);
    }
}

namespace
{
    /// A BCU2 user EEPROM that ends right behind the load states (0x100-0x477)
    class LoadStatesAtTheEnd final : public UserEepromBCU2
    {
    public:
        LoadStatesAtTheEnd() : UserEepromBCU2(0x100, 0x378, 1024) {}
    };
}

TEST_CASE("Load states are read inside the user EEPROM only", "[mask0701][memory][no_eeprom_pointer]")
{
    LoadStatesAtTheEnd eeprom;
    for (uint8_t i = 0; i < InterfaceObjectCount; i++)
    {
        REQUIRE(eeprom.setLoadState(i, static_cast<uint8_t>(0x10 + i)));
    }
    Data buffer(63, 0xEE); // 63 is the largest number of a memory read with long frames

    SECTION("up to the last byte")
    {
        REQUIRE(eeprom.readLoadStates(0, buffer.data(), InterfaceObjectCount));
        REQUIRE(buffer[0] == 0x10);
        REQUIRE(buffer[InterfaceObjectCount - 1] == 0x17);
        REQUIRE(buffer[InterfaceObjectCount] == 0xEE);
    }

    SECTION("a length behind the end is refused and nothing is copied")
    {
        REQUIRE_FALSE(eeprom.readLoadStates(0, buffer.data(), InterfaceObjectCount + 1));
        REQUIRE_FALSE(eeprom.readLoadStates(InterfaceObjectCount - 1, buffer.data(), 63));
        REQUIRE(buffer == Data(63, 0xEE));
    }
}

TEST_CASE("MASK0701 readUserMemory reaches the range of the MemMapper", "[mask0701][memory][no_eeprom_pointer]")
{
    // With the SPI backend the fixture keeps the range as an extension of the user memory, the result is the same
    Mask0701Fixture f;
    f.memoryWrite(Mask0701Fixture::MAPPER_START + 0x10, {0x44, 0x55});
    uint8_t read[2] = {};
    REQUIRE(f.bcu->readUserMemory(Mask0701Fixture::MAPPER_START + 0x10, read, sizeof(read)));
    REQUIRE(read[0] == 0x44);
    REQUIRE(read[1] == 0x55);
    REQUIRE_FALSE(f.bcu->readUserMemory(Mask0701Fixture::MAPPER_END, read, sizeof(read))); // over its end
}

namespace
{
/** Backend of an extension in RAM that counts its calls */
class CountingBackend final : public UserEepromBackend
{
public:
    CountingBackend(const uint32_t size, const bool readableInInterrupt) :
        UserEepromBackend(size, readableInInterrupt),
        bytes(size, 0)
    {
    }

    void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
    {
        std::copy_n(bytes.begin() + offset, length, buffer);
    }

    bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
    {
        const bool changed = !std::equal(buffer, buffer + length, bytes.begin() + offset);
        std::copy_n(buffer, length, bytes.begin() + offset);
        return changed;
    }

    bool flush() override
    {
        flushes++;
        return true;
    }

    void loop() override { loops++; }

    std::vector<uint8_t> bytes;
    unsigned int flushes = 0;
    unsigned int loops = 0;
};

constexpr uint32_t EXTENSION_START = 0x7000; //!< behind the MemMapper range of the fixture, in no other memory
constexpr uint32_t EXTENSION_SIZE = 0x100;
}

TEST_CASE("MASK0701 with an extension of the user memory", "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;
    CountingBackend backend(EXTENSION_SIZE, true);
    UserMemoryExtension extension(EXTENSION_START, EXTENSION_SIZE, &backend);
    f.bcu->setUserMemoryExtension(&extension);
    REQUIRE(f.bcu->userEeprom->writeUserEeprom()); // begin() changed it

    SECTION("the com object table can be in the extension")
    {
        f.memoryWrite(EXTENSION_START, {0x02, 0x00, 0x11, 0x22, 0x33});
        REQUIRE(f.bcu->userEeprom->setCommsTabAddr(EXTENSION_START));
        uint8_t read[3] = {};
        REQUIRE(f.bcu->comObjects->readObjectConfigTable(2, read, sizeof(read)));
        REQUIRE(read[0] == 0x11);
        REQUIRE(read[2] == 0x33);
    }

    SECTION("two writes shortly after each other are flushed once, after the write delay")
    {
        // millis() and the clock of the emulated chip together (the chip sets millis() to its clock), forwards only
        const uint64_t start = std::max<uint64_t>(millis(), Mask0701Fixture::spiChip().timeNs / 1'000'000) + 1000;
        const auto at = [start](const uint64_t ms) {
            Mask0701Fixture::spiChip().timeNs = (start + ms) * 1'000'000;
            setMillis(static_cast<unsigned int>(start + ms));
        };
        at(0);
        f.memoryWrite(EXTENSION_START, {0x11});
        at(20);
        f.memoryWrite(EXTENSION_START + 1, {0x22});
        f.bcu->loop();
        REQUIRE(backend.flushes == 0);
        at(60); // 40 ms after the second write
        f.bcu->loop();
        REQUIRE(backend.flushes == 0);
        at(80);
        f.bcu->loop();
        REQUIRE(backend.flushes == 1);
        REQUIRE_FALSE(extension.isModified());
        f.bcu->loop();
        REQUIRE(backend.flushes == 1);
    }

    SECTION("the loop gives the backend of the extension a step")
    {
        const unsigned int loops = backend.loops;
        f.bcu->loop();
        REQUIRE(backend.loops == loops + 1);
    }

    SECTION("readable in an interrupt: the group addresses stay where they are")
    {
        const UserEepromBackend* eepromBackend = f.bcu->userEeprom->backend();
        const bool spiUserEeprom = (eepromBackend != nullptr) && !eepromBackend->readableInInterrupt();
        REQUIRE(static_cast<AddrTablesBCU2*>(f.bcu->addrTables)->groupAddressCacheEnabled == spiUserEeprom);
    }
}

TEST_CASE("MASK0701 with an extension that can't be read in an interrupt keeps the group addresses in RAM",
          "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;
    auto* tables = static_cast<AddrTablesBCU2*>(f.bcu->addrTables);
    const bool before = tables->groupAddressCacheEnabled; // already with an SPI user EEPROM
    const UserEepromBackend* eepromBackend = f.bcu->userEeprom->backend();
    REQUIRE(before == ((eepromBackend != nullptr) && !eepromBackend->readableInInterrupt()));

    CountingBackend backend(EXTENSION_SIZE, false);
    UserMemoryExtension extension(EXTENSION_START, EXTENSION_SIZE, &backend);
    f.bcu->setUserMemoryExtension(&extension);
    REQUIRE(tables->groupAddressCacheEnabled);
    REQUIRE(tables->groupAddresses != nullptr);
}

TEST_CASE("MASK0701 table pointers after a download", "[mask0701][memory][no_eeprom_pointer]")
{
    Mask0701Fixture f;
    f.downloadTables();
    UserEeprom& eeprom = *f.bcu->userEeprom;

    SECTION("the pointers to the tables are little endian")
    {
        CHECK(eeprom.read<uint16_t>(Mask0701Fixture::ADDR_TAB_ADDR, ByteOrder::LittleEndian) ==
              Mask0701Fixture::ADDR_TABLE);
        CHECK(eeprom.read<uint16_t>(Mask0701Fixture::ASSOC_TAB_ADDR, ByteOrder::LittleEndian) ==
              Mask0701Fixture::ASSOC_TABLE);
        CHECK(eeprom.read<uint16_t>(Mask0701Fixture::COMMS_TAB_ADDR, ByteOrder::LittleEndian) ==
              Mask0701Fixture::COM_TABLE);
        CHECK(f.bcu->userEeprom->addrTabAddr() == Mask0701Fixture::ADDR_TABLE);
        CHECK(f.bcu->userEeprom->assocTabAddr() == Mask0701Fixture::ASSOC_TABLE);
        CHECK(f.bcu->userEeprom->commsTabAddr() == Mask0701Fixture::COM_TABLE);
    }

    SECTION("the pointers inside of the com object table are big endian")
    {
        CHECK(eeprom.read<uint16_t>(Mask0701Fixture::COM_TABLE + 1, ByteOrder::BigEndian) ==
              Mask0701Fixture::FLAGS_TABLE);
        CHECK(eeprom.read<uint16_t>(Mask0701Fixture::COM_TABLE + 3, ByteOrder::BigEndian) ==
              Mask0701Fixture::OBJECT_RAM);
    }
}

TEST_CASE("MASK0701 A_Memory_Read reads the user EEPROM like read()", "[mask0701][memory][no_eeprom_pointer]")
{
    constexpr uint8_t BlockSize = 12;
    Mask0701Fixture f;
    f.downloadTables();
    const UserEeprom& eeprom = *f.bcu->userEeprom;
    constexpr uint32_t First = Mask0701Fixture::USER_EEPROM_FIRST;
    constexpr uint32_t Last = Mask0701Fixture::USER_EEPROM_LAST;
    for (uint32_t address = First; address + BlockSize <= Last; address += BlockSize)
    {
        Data buffer(BlockSize);
        REQUIRE(eeprom.read(address, buffer.data(), BlockSize));
        CHECK(f.memoryRead(address, BlockSize).data == buffer);
    }
}

TEST_CASE("MASK0701 A_Memory_Read/Write on the user RAM like read() and write()",
          "[mask0701][memory][no_eeprom_pointer]")
{
    // the same writes over both ways on two devices have to leave the same state, also the byte at offset 60h
    constexpr uint8_t BlockSize = 12;
    constexpr uint32_t RamSize = Mask0701Fixture::RAM_END - Mask0701Fixture::RAM_START + 1;
    Data bytes(RamSize);
    std::generate(bytes.begin(), bytes.end(), [i = 0]() mutable { return static_cast<uint8_t>(++i * 3); });

    Mask0701Fixture f;
    Mask0701Fixture other;
    UserRam& ram = *f.bcu->userRam;
    const UserRam& otherRam = *other.bcu->userRam;
    for (uint32_t pos = 0; pos + BlockSize <= bytes.size(); pos += BlockSize)
    {
        const Data part(bytes.begin() + pos, bytes.begin() + pos + BlockSize);
        REQUIRE(ram.write(Mask0701Fixture::RAM_START + pos, part.data(), BlockSize));
        other.memoryWrite(Mask0701Fixture::RAM_START + pos, part);
    }
    CHECK(ram.status() == other.bcu->userRam->status());

    for (uint32_t pos = 0; pos + BlockSize <= bytes.size(); pos += BlockSize)
    {
        Data buffer(BlockSize);
        Data otherBuffer(BlockSize);
        REQUIRE(ram.read(Mask0701Fixture::RAM_START + pos, buffer.data(), BlockSize));
        REQUIRE(otherRam.read(Mask0701Fixture::RAM_START + pos, otherBuffer.data(), BlockSize));
        CHECK(buffer == Data(bytes.begin() + pos, bytes.begin() + pos + BlockSize));
        CHECK(otherBuffer == buffer);
        CHECK(other.memoryRead(Mask0701Fixture::RAM_START + pos, BlockSize).data == buffer);
    }
}
