/*
 * Tests for the memory.h
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_memory.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header


struct TestRange
{
    uint32_t start;
    uint32_t size;
};

static std::vector<TestRange> testRanges = {
    { 0, 1 },              // lower limit
    { 0, UINT32_MAX },     // upper limit size
    { UINT32_MAX - 1, 1 }, // upper limit address
    { 0x100, 256 },        // BCU 1
    { 0x100, 1024 },       // BCU 2
    { 0x3f00, 3072 },      // Mask 0x0701, 0x0705
    { 0x3300, 3072 }       // System B
};

TEST_CASE("Memory Constructor", "[UserEeprom]")
{
    TestMemory* testMemory;
    // Test declared ranges
    for (const auto& [start, size] : testRanges)
    {
        testMemory = new TestMemory(start, size);
        REQUIRE(testMemory->startAddr() == start);
        REQUIRE(testMemory->size() == size);
        REQUIRE(testMemory->endAddr() == start + size - 1);
        delete testMemory;
    }

    // Test some arbitrary ranges
    for (uint32_t start = 0; start < 0xffff; start += 131) // 131 is some arbitrary increment
    {
        for (uint32_t size = 1; size < 0xffff; size += 251) // 251 is some arbitrary increment
        {
            testMemory = new TestMemory(start, size);
            REQUIRE(testMemory->startAddr() == start);
            REQUIRE(testMemory->size() == size);
            REQUIRE(testMemory->endAddr() == start + size - 1);
            delete testMemory;
        }
    }
}

TEST_CASE("Memory normalizeAddress", "[UserEeprom]")
{
    // Test declared ranges
    for (const auto& [start, size] : testRanges)
    {
        TestMemory testMemory(start, size);
        const uint32_t maxIterations = std::min(testMemory.endAddr(), static_cast<uint32_t>(0xffff));
        for (uint32_t i = start; i <= maxIterations; i++)
        {
            uint32_t addressToTest = i + start;
            testMemory.normalizeAddress(&addressToTest);
            REQUIRE(addressToTest == i);
        }
    }
}

TEST_CASE("Memory inRange(start, end)", "[UserEeprom]")
{
    // Test declared ranges
    for (const auto& [start, size] : testRanges)
    {
        TestMemory testMemory(start, size);
        REQUIRE(testMemory.inRange(start - 1, start) == false);
        REQUIRE(testMemory.inRange(start, start) == true);
        REQUIRE(testMemory.inRange(start, testMemory.endAddr()) == true);
        REQUIRE(testMemory.inRange(start, testMemory.endAddr() - 1) == (size > 1));
        REQUIRE(testMemory.inRange(start, testMemory.endAddr()) == true);
        const uint32_t maxIterations = std::min(testMemory.endAddr(), static_cast<uint32_t>(0xffff));
        for (uint32_t i = start; i <= maxIterations; i++)
        {
            REQUIRE(testMemory.inRange(i, maxIterations) == true);
        }

        for (uint32_t i = 0; i <= maxIterations; i--)
        {
            REQUIRE(testMemory.inRange(start, testMemory.endAddr() - i) == true);
        }
    }
}

TEST_CASE("Memory inRange(address)", "[UserEeprom]")
{
    // Test declared ranges
    for (const auto& [start, size] : testRanges)
    {
        TestMemory testMemory(start, size);
        REQUIRE(testMemory.inRange(start - 1) == false);
        REQUIRE(testMemory.inRange(testMemory.endAddr() + 1) == false);

        const uint32_t maxIterations = std::min(testMemory.endAddr(), static_cast<uint32_t>(0xffff));
        for (uint32_t i = start; i <= maxIterations; i++)
        {
            REQUIRE(testMemory.inRange(i) == true);
        }

        for (uint32_t i = 0; i <= maxIterations; i--)
        {
            REQUIRE(testMemory.inRange(testMemory.endAddr() - i) == true);
        }
    }
}

TEST_CASE("Memory overridden dummys", "[UserEeprom]")
{
    // Test declared ranges
    for (const auto& [start, size] : testRanges)
    {
        TestMemory testMemory(start, size);
        // These checks are just too check that the methods are implemented.
        REQUIRE(testMemory[start] == 0);
        REQUIRE(testMemory.getUInt8(start) == 0);
        REQUIRE(testMemory.getUInt16(start) == 0);
    }
}

namespace
{
    constexpr uint32_t ArrayStart = 0x200; //!< start of the memory under test, with addresses in front of it
    constexpr uint32_t ArraySize = 100;    //!< size of the memory under test
    constexpr uint8_t Untouched = 0xAA;    //!< every byte of a new memory

    /** A memory in a plain array: the access methods of @ref Memory without the behaviour of a derived class */
    class ArrayMemory final : public Memory
    {
    public:
        ArrayMemory() :
            Memory(ArrayStart, ArraySize)
        {
            memset(bytes, Untouched, sizeof(bytes));
        }

        uint8_t& operator[](const uint32_t address) override { return bytes[address - ArrayStart]; }
        uint8_t& operator[](const uint32_t address) const override { return bytes[address - ArrayStart]; }

    protected:
        [[nodiscard]] bool readBlock(const uint32_t address, uint8_t* dst, const uint32_t count) const override
        {
            if (!rangeValid(address, count))
            {
                return false;
            }
            memcpy(dst, bytes + (address - ArrayStart), count);
            return true;
        }

        [[nodiscard]] bool writeBlock(const uint32_t address, const uint8_t* src, const uint32_t count) override
        {
            if (!rangeValid(address, count))
            {
                return false;
            }
            memcpy(bytes + (address - ArrayStart), src, count);
            return true;
        }

    private:
        mutable uint8_t bytes[ArraySize];
    };

    /** @return the byte that @ref fillPattern writes at @p index */
    constexpr uint8_t patternByte(const uint32_t index)
    {
        return static_cast<uint8_t>(index + 1);
    }

    /** Writes @ref patternByte into every byte of @p memory */
    void fillPattern(ArrayMemory& memory)
    {
        for (uint32_t i = 0; i < memory.size(); i++)
        {
            memory[memory.startAddr() + i] = patternByte(i);
        }
    }

    /** @return true if every byte of @p memory is still the one of @ref fillPattern */
    bool patternUnchanged(const ArrayMemory& memory)
    {
        std::vector<uint8_t> content(memory.size());
        if (!memory.read(memory.startAddr(), content.data(), memory.size()))
        {
            return false;
        }
        for (uint32_t i = 0; i < memory.size(); i++)
        {
            if (content[i] != patternByte(i))
            {
                return false;
            }
        }
        return true;
    }
}

TEST_CASE("Memory getUInt16 and getUInt32 are big endian", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    const uint32_t first = memory.startAddr();
    const std::vector<uint8_t> bytes = {0x12, 0x34, 0x56, 0x78, 0xFF, 0x00, 0x80, 0x01};
    REQUIRE(memory.write(first, bytes.data(), static_cast<uint32_t>(bytes.size())));

    CHECK(memory.getUInt8(first + 1) == 0x34);
    CHECK(memory.getUInt16(first) == 0x1234);
    CHECK(memory.getUInt16(first + 2) == 0x5678);
    CHECK(memory.getUInt32(first) == 0x12345678);
    CHECK(memory.getUInt32(first + 1) == 0x345678FF);
    CHECK(memory.getUInt32(first + 4) == 0xFF008001);
}

TEST_CASE("Memory getters outside of the memory return 0", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    fillPattern(memory);
    const uint32_t first = memory.startAddr();
    const uint32_t last = memory.endAddr();

    CHECK(memory.getUInt32(last - 3) == 0x61626364); // the bytes 97 to 100 of the pattern
    CHECK(memory.getUInt32(last - 2) == 0);
    CHECK(memory.getUInt32(last + 1) == 0);
    CHECK(memory.getUInt32(first - 1) == 0);
    CHECK(memory.getUInt32(UINT32_MAX) == 0);
    CHECK(memory.getUInt16(last) == 0);
    CHECK(memory.getUInt8(last + 1) == 0);
}

TEST_CASE("Memory read copies a range", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    fillPattern(memory);
    const uint32_t first = memory.startAddr();
    const uint32_t last = memory.endAddr();
    std::vector<uint8_t> buffer(memory.size() + 1, Untouched);

    SECTION("inside")
    {
        REQUIRE(memory.read(first + 2, buffer.data(), 4));
        CHECK(buffer[0] == patternByte(2));
        CHECK(buffer[3] == patternByte(5));
        CHECK(buffer[4] == Untouched);
    }
    SECTION("up to the last byte")
    {
        REQUIRE(memory.read(last - 15, buffer.data(), 16));
        CHECK(buffer[15] == patternByte(memory.size() - 1));
    }
    SECTION("the whole memory")
    {
        REQUIRE(memory.read(first, buffer.data(), memory.size()));
        CHECK(buffer[0] == patternByte(0));
        CHECK(buffer[memory.size() - 1] == patternByte(memory.size() - 1));
        CHECK(buffer[memory.size()] == Untouched);
    }
    SECTION("zero bytes, also outside of the memory")
    {
        CHECK(memory.read(first, buffer.data(), 0));
        CHECK(memory.read(last + 1, buffer.data(), 0));
        CHECK(buffer[0] == Untouched);
    }
}

TEST_CASE("Memory read over the limits copies nothing", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    fillPattern(memory);
    const uint32_t first = memory.startAddr();
    const uint32_t last = memory.endAddr();
    std::vector<uint8_t> buffer(memory.size() + 1, Untouched);

    CHECK_FALSE(memory.read(last - 14, buffer.data(), 16));
    CHECK_FALSE(memory.read(last + 1, buffer.data(), 1));
    CHECK_FALSE(memory.read(first - 1, buffer.data(), 2));
    CHECK_FALSE(memory.read(first, buffer.data(), memory.size() + 1));
    CHECK_FALSE(memory.read(first, buffer.data(), UINT32_MAX));
    CHECK_FALSE(memory.read(UINT32_MAX, buffer.data(), 2));
    CHECK(buffer == std::vector<uint8_t>(memory.size() + 1, Untouched));
}

TEST_CASE("Memory setUInt8, setUInt16 and setUInt32 are big endian", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    fillPattern(memory);
    const uint32_t first = memory.startAddr();

    CHECK(memory.setUInt8(first, 0xA5));
    CHECK(memory.setUInt16(first + 1, 0x1234));
    CHECK(memory.setUInt32(first + 3, 0x89ABCDEF));

    std::vector<uint8_t> bytes(8);
    REQUIRE(memory.read(first, bytes.data(), 8));
    CHECK(bytes == std::vector<uint8_t> {0xA5, 0x12, 0x34, 0x89, 0xAB, 0xCD, 0xEF, patternByte(7)});
}

TEST_CASE("Memory write and fill change only their range", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    fillPattern(memory);
    const uint32_t first = memory.startAddr();
    const uint32_t last = memory.endAddr();

    SECTION("write")
    {
        const std::vector<uint8_t> source = {0xDE, 0xAD, 0xBE, 0xEF, 0x01};
        CHECK(memory.write(first + 10, source.data(), static_cast<uint32_t>(source.size())));
        std::vector<uint8_t> bytes(source.size() + 2);
        REQUIRE(memory.read(first + 9, bytes.data(), static_cast<uint32_t>(bytes.size())));
        CHECK(bytes == std::vector<uint8_t> {patternByte(9), 0xDE, 0xAD, 0xBE, 0xEF, 0x01, patternByte(15)});
    }
    SECTION("fill of more bytes than one piece")
    {
        constexpr uint32_t FillStart = 10;
        constexpr uint32_t FillCount = 40;
        constexpr uint8_t FillValue = 0x5C;
        CHECK(memory.fill(first + FillStart, FillCount, FillValue));
        CHECK(memory.getUInt8(first + FillStart - 1) == patternByte(FillStart - 1));
        for (uint32_t i = FillStart; i < FillStart + FillCount; i++)
        {
            CHECK(memory.getUInt8(first + i) == FillValue);
        }
        CHECK(memory.getUInt8(first + FillStart + FillCount) == patternByte(FillStart + FillCount));
    }
    SECTION("fill of the whole memory")
    {
        CHECK(memory.fill(first, memory.size(), 0x33));
        CHECK(memory.getUInt8(first) == 0x33);
        CHECK(memory.getUInt8(last) == 0x33);
    }
    SECTION("up to the last byte")
    {
        CHECK(memory.setUInt32(last - 3, 0x01020304));
        CHECK(memory.setUInt16(last - 1, 0x0506));
        CHECK(memory.setUInt8(last, 0x07));
        CHECK(memory.fill(last - 4, 1, 0x42));
        CHECK(memory.getUInt32(last - 3) == 0x01020507);
        CHECK(memory.getUInt8(last - 4) == 0x42);
    }
    SECTION("zero bytes, also outside of the memory")
    {
        const uint8_t source = 0xFF;
        CHECK(memory.write(first, &source, 0));
        CHECK(memory.fill(first, 0, 0xFF));
        CHECK(memory.write(last + 1, &source, 0));
        CHECK(patternUnchanged(memory));
    }
}

TEST_CASE("Memory write over the limits changes nothing", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    fillPattern(memory);
    const uint32_t first = memory.startAddr();
    const uint32_t last = memory.endAddr();
    const std::vector<uint8_t> source(memory.size() + 1, 0);

    CHECK_FALSE(memory.setUInt8(last + 1, 1));
    CHECK_FALSE(memory.setUInt8(first - 1, 1));
    CHECK_FALSE(memory.setUInt8(UINT32_MAX, 1));
    CHECK_FALSE(memory.setUInt16(last, 1));
    CHECK_FALSE(memory.setUInt32(last - 2, 1));
    CHECK_FALSE(memory.write(last - 14, source.data(), 16));
    CHECK_FALSE(memory.write(first - 1, source.data(), 2));
    CHECK_FALSE(memory.write(first, source.data(), memory.size() + 1));
    CHECK_FALSE(memory.write(UINT32_MAX, source.data(), 2));
    CHECK_FALSE(memory.fill(last - 19, 40, 0));
    CHECK_FALSE(memory.fill(first - 10, 40, 0));
    CHECK_FALSE(memory.fill(first, UINT32_MAX, 0));
    CHECK(patternUnchanged(memory));
}

TEST_CASE("Memory read and write of uint8_t, uint16_t and uint32_t in both byte orders", "[memory][no_eeprom_pointer]")
{
    ArrayMemory memory;
    const uint32_t address = memory.startAddr() + 1; // odd on purpose, there is no alignment restriction
    const std::vector<uint8_t> bytes = {0x12, 0x34, 0x56, 0x78};
    REQUIRE(memory.write(address, bytes.data(), 4));
    std::vector<uint8_t> buffer(4);

    SECTION("read")
    {
        CHECK(memory.read<uint8_t>(address, ByteOrder::LittleEndian) == 0x12);
        CHECK(memory.read<uint8_t>(address, ByteOrder::BigEndian) == 0x12);
        CHECK(memory.read<uint16_t>(address, ByteOrder::LittleEndian) == 0x3412);
        CHECK(memory.read<uint16_t>(address, ByteOrder::BigEndian) == 0x1234);
        CHECK(memory.read<uint32_t>(address, ByteOrder::LittleEndian) == 0x78563412);
        CHECK(memory.read<uint32_t>(address, ByteOrder::BigEndian) == 0x12345678);
    }
    SECTION("write uint32_t")
    {
        CHECK(memory.write<uint32_t>(address, 0xA1B2C3D4, ByteOrder::BigEndian));
        REQUIRE(memory.read(address, buffer.data(), 4));
        CHECK(buffer == std::vector<uint8_t> {0xA1, 0xB2, 0xC3, 0xD4});
        CHECK(memory.write<uint32_t>(address, 0xA1B2C3D4, ByteOrder::LittleEndian));
        REQUIRE(memory.read(address, buffer.data(), 4));
        CHECK(buffer == std::vector<uint8_t> {0xD4, 0xC3, 0xB2, 0xA1});
    }
    SECTION("write uint16_t and uint8_t")
    {
        CHECK(memory.write<uint16_t>(address, 0xE5F6, ByteOrder::BigEndian));
        REQUIRE(memory.read(address, buffer.data(), 4));
        CHECK(buffer == std::vector<uint8_t> {0xE5, 0xF6, 0x56, 0x78});
        CHECK(memory.write<uint16_t>(address, 0xE5F6, ByteOrder::LittleEndian));
        CHECK(memory.write<uint8_t>(address + 2, 0x7A, ByteOrder::BigEndian));
        REQUIRE(memory.read(address, buffer.data(), 4));
        CHECK(buffer == std::vector<uint8_t> {0xF6, 0xE5, 0x7A, 0x78});
    }
    SECTION("outside of the memory")
    {
        const uint32_t last = memory.endAddr();
        CHECK(memory.read<uint32_t>(last - 1, ByteOrder::BigEndian) == 0);
        CHECK_FALSE(memory.write<uint32_t>(last - 1, 1, ByteOrder::BigEndian));
        CHECK_FALSE(memory.write<uint16_t>(UINT32_MAX, 1, ByteOrder::LittleEndian));
    }
}
