/*
 * Protocol tests of the extended memory services (KNX 03_03_07 v02.01.01 3.4.9) on a SYSTEM B (mask version 07B0h)
 * with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES: the extended services reach the memory of the BCU that
 * A_Memory_Read and A_Memory_Write (3.5.3, 3.5.4) reach, no more and no less. The ranges lie at the edges of the user
 * EEPROM, of the user RAM and of the status address 0060h, and above FFFFh, where those services have no address.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "prot_frames.h"
#include "knx/probe_backend.h"
#include "systemb_test_constants.h"
#include <protocol.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/eib/userRam.h>
#include <sblib/mem_mapper.h>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace protFrames;

namespace
{
    constexpr uint32_t STATUS_ADDRESS = 0x0060;
    constexpr uint8_t RANGE_COUNT_MAX = 10; //!< a response of 10 octets fits into a standard frame
    constexpr uint8_t PATTERN_FIRST = 0x10;
    constexpr uint8_t STATUS_PATTERN = 0x5C; //!< the octet at 0060h that the tests read

    // The octets of a standard frame that the BCU sends, counted from its first octet: the control octet, the two
    // addresses, the length octet, and then the TPCI octet with the APDU
    constexpr size_t TPDU_AT = 6;
    constexpr uint8_t BITS_PER_OCTET = 8;

    // A_Memory_Read, A_Memory_Write and A_Memory_Response (3.5.3 Figures 74 and 75, 3.5.4 Figure 76): the TPCI octet of
    // the requests is the same, the APCI bits 9..8 are 00b
    constexpr uint8_t MEMORY_TPCI = 0x02;
    constexpr uint8_t MEMORY_RESPONSE_TPCI = 0x42; //!< T_Data_Connected, sequence number 0, APCI bit 9..8
    constexpr uint8_t MEMORY_NUMBER_Msk = 0x3F;
    constexpr size_t MEMORY_NUMBER_AT = TPDU_AT + 1;
    constexpr size_t MEMORY_DATA_AT = TPDU_AT + 4;

    // A_MemoryExtended_Read and its response (3.4.9.1 Figures 66 and 67); A_MemoryExtended_Write has the same TPCI
    // octet
    constexpr uint8_t EXT_TPCI = 0x01;
    constexpr uint8_t EXT_READ_APCI = 0xFD;
    constexpr uint8_t EXT_RESPONSE_TPCI = 0x41;
    constexpr uint8_t EXT_RESPONSE_APCI = 0xFE;
    constexpr size_t EXT_RETURN_CODE_AT = TPDU_AT + 2;
    constexpr size_t EXT_DATA_AT = TPDU_AT + 6;
    constexpr uint8_t ADDRESS_BIT_16 = 0x01; //!< the octet 23..16 of an address above FFFFh

    /// A range of the memory and whether the range is in the memory that A_Memory_Read reaches
    struct Range
    {
        uint32_t address;
        uint8_t count;
        bool inMemory;
    };

    /// Runs the test steps on a SYSTEM B
    void run(void (*steps)())
    {
        runProtocolScenario(BCU_07B0, "SYSTEM B extended memory services", steps);
    }

    /// The octet that the memory holds at @p address after fillMemory(): the pattern, at 0060h the status
    constexpr uint8_t patternAt(const uint32_t address)
    {
        if (address == STATUS_ADDRESS)
        {
            return STATUS_PATTERN;
        }
        return static_cast<uint8_t>(PATTERN_FIRST + address);
    }

    /// Sets the @p count octets of the memory from @p first to the pattern, so a read shows which octets it reads
    void fillMemory(const uint32_t first, const uint32_t count)
    {
        for (uint32_t address = first; address < first + count; address++)
        {
            if (address == STATUS_ADDRESS)
            {
                bcuUnderTest->userRam->status() = patternAt(address);
            }
            else if (bcuUnderTest->userEeprom->inRange(address))
            {
                REQUIRE(bcuUnderTest->userEeprom->setUInt8(address, patternAt(address)));
            }
            else
            {
                REQUIRE(bcuUnderTest->userRam->setUInt8(address, patternAt(address)));
            }
        }
    }

    /// The octets that A_Memory_Read answers for @p range, empty if it answers the number 0 (3.5.3)
    Frame memoryRead(const Range& range)
    {
        const Frame answer = connectedExchange({MEMORY_TPCI, range.count,
                                               static_cast<uint8_t>(range.address >> BITS_PER_OCTET),
                                               static_cast<uint8_t>(range.address)});
        REQUIRE(answer.size() >= MEMORY_DATA_AT);
        REQUIRE(answer[TPDU_AT] == MEMORY_RESPONSE_TPCI);
        const size_t number = answer[MEMORY_NUMBER_AT] & MEMORY_NUMBER_Msk;
        return Frame(answer.begin() + MEMORY_DATA_AT, answer.begin() + MEMORY_DATA_AT + number);
    }

    /// The A_MemoryExtended_Read of @p count octets from @p address: the response of the BCU
    Frame extendedRead(const uint32_t address, const uint8_t count)
    {
        const Frame answer = connectedExchange({EXT_TPCI, EXT_READ_APCI, count,
                                               static_cast<uint8_t>(address >> (2 * BITS_PER_OCTET)),
                                               static_cast<uint8_t>(address >> BITS_PER_OCTET),
                                               static_cast<uint8_t>(address)});
        REQUIRE(answer.size() >= EXT_DATA_AT);
        REQUIRE(answer[TPDU_AT] == EXT_RESPONSE_TPCI);
        REQUIRE(answer[TPDU_AT + 1] == EXT_RESPONSE_APCI);
        return answer;
    }

    /// The data of the response of an A_MemoryExtended_Read
    Frame extendedData(const Frame& answer)
    {
        return Frame(answer.begin() + EXT_DATA_AT, answer.end());
    }

    /// The ranges at the edges of the user EEPROM, the user RAM and the status address, and of 0000h and FFFFh
    std::vector<Range> edgeRanges()
    {
        const uint32_t eepromStart = bcuUnderTest->userEeprom->startAddr();
        const uint32_t eepromEnd = bcuUnderTest->userEeprom->endAddr();
        const uint32_t ramStart = bcuUnderTest->userRam->startAddr();
        const uint32_t ramEnd = bcuUnderTest->userRam->endAddr();
        return {
                {eepromStart, 1, true},
                {eepromStart, RANGE_COUNT_MAX, true},
                {eepromStart - 1, 1, false},
                {eepromStart - 1, 2, false},
                {eepromEnd, 1, true},
                {eepromEnd - 1, 2, true},
                {eepromEnd, 2, false},
                {eepromEnd + 1, 1, false},
                {ramStart, 1, true},
                {ramStart, RANGE_COUNT_MAX, true},
                {ramStart - 1, 1, false},
                {ramStart - 1, 2, false},
                {ramEnd, 1, true},
                {ramEnd - 1, 2, true},
                {ramEnd, 2, false},
                {ramEnd + 1, 1, false},
                {STATUS_ADDRESS, 1, true},
                {STATUS_ADDRESS, 2, false},
                {STATUS_ADDRESS - 1, 2, false},
                {0x0000, 1, false},
                {0xFFFF, 1, false},
                {0xFFFF, 2, false},
                {0x010000, 1, false},
        };
    }

    /// The MemMapper of the test: two pages of virtual addresses, flash like the other tests of the mapper
    constexpr uint32_t MAPPER_FLASH_BASE = 0xE000;
    constexpr uint32_t MAPPER_FLASH_SIZE = 0x1000;
    constexpr uint32_t MAPPER_START = 0x4000; //!< behind the user EEPROM (3300h to 3EFFh), clear of the user RAM
    constexpr uint32_t MAPPER_SIZE = 2 * FLASH_PAGE_SIZE;
    constexpr uint32_t MAPPER_END = MAPPER_START + MAPPER_SIZE - 1;

    /// The ranges at the edges of the mapped pages, over the border of the two pages, and with only the start mapped
    std::vector<Range> mapperRanges()
    {
        return {
                {MAPPER_START, 1, true},
                {MAPPER_START, RANGE_COUNT_MAX, true},
                {MAPPER_START - 1, 1, false},
                {MAPPER_START - 1, 2, false},
                {MAPPER_START + FLASH_PAGE_SIZE - 1, 2, true},
                {MAPPER_END, 1, true},
                {MAPPER_END - 1, 2, true},
                {MAPPER_END, 2, false},
                {MAPPER_END - 4, RANGE_COUNT_MAX, false},
                {MAPPER_END + 1, 1, false},
        };
    }

    /// The memory extension of the test: right behind the user EEPROM, so ranges run from one into the other
    constexpr uint32_t EXTENSION_START = 0x3F00;
    constexpr uint32_t EXTENSION_SIZE = 256;
    constexpr uint32_t EXTENSION_END = EXTENSION_START + EXTENSION_SIZE - 1;

    /// The ranges at the edges of the extension, over the border to the user EEPROM, and with only the start inside
    std::vector<Range> extensionRanges()
    {
        const uint32_t eepromEnd = bcuUnderTest->userEeprom->endAddr();
        REQUIRE(eepromEnd + 1 == EXTENSION_START);
        return {
                {EXTENSION_START, 1, true},
                {EXTENSION_START, RANGE_COUNT_MAX, true},
                {EXTENSION_START - 1, 1, true},
                {EXTENSION_START - 1, 2, true},
                {eepromEnd - 3, RANGE_COUNT_MAX, true},
                {EXTENSION_END, 1, true},
                {EXTENSION_END - 1, 2, true},
                {EXTENSION_END, 2, false},
                {EXTENSION_END - 4, RANGE_COUNT_MAX, false},
                {EXTENSION_END + 1, 1, false},
        };
    }

    /// The octets that the memory holds in @p range after fillMemory()
    Frame patternOf(const Range& range)
    {
        Frame octets;
        for (uint32_t address = range.address; address < range.address + range.count; address++)
        {
            octets.push_back(patternAt(address));
        }
        return octets;
    }

    /// Both services read the range or both refuse it. A range that is read answers the pattern that the memory was
    /// filled with, and a refused range is E_ADDRESS_VOID with no data
    void compareReads(const std::vector<Range>& ranges)
    {
        for (const Range& range : ranges)
        {
            INFO("address " << range.address << " count " << static_cast<int>(range.count));
            const Frame viaMemoryRead = memoryRead(range);
            const Frame answer = extendedRead(range.address, range.count);
            CHECK((viaMemoryRead.size() == range.count) == range.inMemory);
            if (range.inMemory)
            {
                CHECK(answer[EXT_RETURN_CODE_AT] == RETURN_CODE_SUCCESS);
                CHECK(extendedData(answer) == patternOf(range));
                CHECK(viaMemoryRead == patternOf(range));
            }
            else
            {
                CHECK(answer[EXT_RETURN_CODE_AT] == RETURN_CODE_VOID);
                CHECK(extendedData(answer).empty());
            }
        }
    }

    /// The user EEPROM, the user RAM and the status address
    void sameRangeAsMemoryRead()
    {
        const uint32_t eepromStart = bcuUnderTest->userEeprom->startAddr();
        const uint32_t eepromEnd = bcuUnderTest->userEeprom->endAddr();
        const uint32_t ramStart = bcuUnderTest->userRam->startAddr();
        const uint32_t ramEnd = bcuUnderTest->userRam->endAddr();
        const uint32_t firsts[] = {eepromStart, eepromEnd + 1 - RANGE_COUNT_MAX, ramStart,
                                   ramEnd + 1 - RANGE_COUNT_MAX};
        for (const uint32_t first : firsts)
        {
            fillMemory(first, RANGE_COUNT_MAX);
        }
        fillMemory(STATUS_ADDRESS, 1);
        compareReads(edgeRanges());
    }

    /// The mapped pages of a MemMapper
    void sameRangeAsMemoryReadWithMapper()
    {
        MemMapper mapper(MAPPER_FLASH_BASE, MAPPER_FLASH_SIZE, false);
        REQUIRE(mapper.addRange(MAPPER_START, MAPPER_SIZE) == MemMapper::Error::Success);
        for (uint32_t address = MAPPER_START; address <= MAPPER_END; address++)
        {
            uint8_t octet = patternAt(address);
            REQUIRE(mapper.writeMemPtr(address, &octet, 1) == MemMapper::Error::Success);
        }
        bcuUnderTest->setMemMapper(&mapper);
        compareReads(mapperRanges());
        bcuUnderTest->setMemMapper(nullptr);
    }

    /// The memory extension, also over its border to the user EEPROM
    void sameRangeAsMemoryReadWithExtension()
    {
        ProbeBackend backend(EXTENSION_SIZE);
        UserMemoryExtension extension(EXTENSION_START, EXTENSION_SIZE, &backend);
        for (uint32_t address = EXTENSION_START; address <= EXTENSION_END; address++)
        {
            REQUIRE(extension.setUInt8(address, patternAt(address)));
        }
        fillMemory(bcuUnderTest->userEeprom->endAddr() + 1 - RANGE_COUNT_MAX, RANGE_COUNT_MAX);
        static_cast<SYSTEMB*>(bcuUnderTest)->setUserMemoryExtension(&extension);
        compareReads(extensionRanges());
        static_cast<SYSTEMB*>(bcuUnderTest)->setUserMemoryExtension(nullptr);
    }

    // A_Memory_Write (3.5.4 Figure 76) and A_MemoryExtended_Write with its response (3.4.9.2 Figures 69 to 71)
    constexpr uint8_t MEMORY_WRITE_APCI_Msk = 0x80; //!< the APCI bits 7..6 of A_Memory_Write in front of the number
    constexpr uint8_t EXT_WRITE_APCI = 0xFB;
    constexpr uint8_t EXT_WRITE_RESPONSE_APCI = 0xFC;
    constexpr size_t EXT_WRITE_RESPONSE_SIZE = TPDU_AT + 6; //!< the frame ends with the address, it has no data
    constexpr uint8_t WRITTEN_PATTERN = 0xC0;
    constexpr uint8_t BEFORE_PATTERN = 0x30;

    /// Sets the verify mode: A_Memory_Write is answered with the number of the octets it wrote, 0 if it failed (3.5.4)
    void setVerifyMode()
    {
        bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
    }

    /// A_Memory_Write of @p count octets of @p pattern from @p address
    /// @return the number that the response holds, @p count if the octets are written, 0 if not
    size_t memoryWrite(const uint32_t address, const uint8_t count, const uint8_t pattern)
    {
        Frame request = {MEMORY_TPCI, static_cast<uint8_t>(MEMORY_WRITE_APCI_Msk | count),
                         static_cast<uint8_t>(address >> BITS_PER_OCTET), static_cast<uint8_t>(address)};
        request.insert(request.end(), count, pattern);
        const Frame answer = connectedExchange(request);
        REQUIRE(answer.size() >= MEMORY_DATA_AT);
        return answer[MEMORY_NUMBER_AT] & MEMORY_NUMBER_Msk;
    }

    /// The response to an A_MemoryExtended_Write of @p range with the octets @p pattern
    Frame extendedWrite(const Range& range, const uint8_t pattern)
    {
        Frame request = {EXT_TPCI,
                         EXT_WRITE_APCI,
                         range.count,
                         static_cast<uint8_t>(range.address >> (2 * BITS_PER_OCTET)),
                         static_cast<uint8_t>(range.address >> BITS_PER_OCTET),
                         static_cast<uint8_t>(range.address)};
        request.insert(request.end(), range.count, pattern);
        const Frame answer = connectedExchange(request);
        REQUIRE(answer.size() == EXT_WRITE_RESPONSE_SIZE);
        REQUIRE(answer[TPDU_AT] == EXT_RESPONSE_TPCI);
        REQUIRE(answer[TPDU_AT + 1] == EXT_WRITE_RESPONSE_APCI);
        return answer;
    }

    /// The octets of @p range that A_Memory_Read reaches, in the order of the addresses, one request for each octet
    Frame memoryOf(const Range& range)
    {
        Frame octets;
        for (uint32_t address = range.address; address < range.address + range.count; address++)
        {
            const Frame data = memoryRead({address, 1, true});
            octets.insert(octets.end(), data.begin(), data.end());
        }
        return octets;
    }

    /// Both services write the same range or both refuse it. A write that is refused changes no octet of the range,
    /// which A_Memory_Write does not guarantee (it writes the octets in front of the first one that is not there).
    void compareWrites(const std::vector<Range>& ranges)
    {
        setVerifyMode();
        for (const Range& range : ranges)
        {
            INFO("address " << range.address << " count " << static_cast<int>(range.count));
            for (uint32_t address = range.address; address < range.address + range.count; address++)
            {
                (void) memoryWrite(address, 1, BEFORE_PATTERN);
            }
            const Frame before = memoryOf(range);

            const Frame answer = extendedWrite(range, WRITTEN_PATTERN);
            const Frame after = memoryOf(range);
            if (range.inMemory)
            {
                CHECK(answer[EXT_RETURN_CODE_AT] == RETURN_CODE_SUCCESS);
                CHECK(after == Frame(range.count, WRITTEN_PATTERN));
            }
            else
            {
                CHECK(answer[EXT_RETURN_CODE_AT] == RETURN_CODE_VOID);
                CHECK(after == before);
            }
            CHECK((memoryWrite(range.address, range.count, WRITTEN_PATTERN) == range.count) == range.inMemory);
        }
    }

    /// The user EEPROM, the user RAM and the status address
    void sameRangeAsMemoryWrite()
    {
        compareWrites(edgeRanges());
    }

    /// The mapped pages of a MemMapper
    void sameRangeAsMemoryWriteWithMapper()
    {
        MemMapper mapper(MAPPER_FLASH_BASE, MAPPER_FLASH_SIZE, false);
        REQUIRE(mapper.addRange(MAPPER_START, MAPPER_SIZE) == MemMapper::Error::Success);
        bcuUnderTest->setMemMapper(&mapper);
        compareWrites(mapperRanges());
        bcuUnderTest->setMemMapper(nullptr);
    }

    /// The memory extension, also over its border to the user EEPROM
    void sameRangeAsMemoryWriteWithExtension()
    {
        ProbeBackend backend(EXTENSION_SIZE);
        UserMemoryExtension extension(EXTENSION_START, EXTENSION_SIZE, &backend);
        static_cast<SYSTEMB*>(bcuUnderTest)->setUserMemoryExtension(&extension);
        compareWrites(extensionRanges());
        static_cast<SYSTEMB*>(bcuUnderTest)->setUserMemoryExtension(nullptr);
    }

    /// A write to an address above FFFFh does not reach the memory at its low 16 bit
    void noWriteAbove16Bit()
    {
        setVerifyMode();
        const uint32_t eepromStart = bcuUnderTest->userEeprom->startAddr();
        const uint32_t ramStart = bcuUnderTest->userRam->startAddr();
        for (const uint32_t low : {eepromStart, ramStart, STATUS_ADDRESS})
        {
            INFO("low 16 bit " << low);
            REQUIRE(memoryWrite(low, 1, BEFORE_PATTERN) == 1);

            const Range range = {(static_cast<uint32_t>(ADDRESS_BIT_16) << 16) | low, 1, false};
            const Frame answer = extendedWrite(range, WRITTEN_PATTERN);
            CHECK(answer[EXT_RETURN_CODE_AT] == RETURN_CODE_VOID);
            CHECK(memoryOf({low, 1, true}) == Frame(1, BEFORE_PATTERN));
        }
    }

    /// An address above FFFFh is not the one that A_Memory_Read reaches with the low 16 bit
    void noAddressAbove16Bit()
    {
        const uint32_t eepromStart = bcuUnderTest->userEeprom->startAddr();
        const uint32_t ramStart = bcuUnderTest->userRam->startAddr();
        fillMemory(eepromStart, 1);
        fillMemory(ramStart, 1);

        for (const uint32_t low : {eepromStart, ramStart, STATUS_ADDRESS})
        {
            const Range range = {low, 1, true};
            INFO("low 16 bit " << low);
            REQUIRE(memoryRead(range).size() == 1);

            const Frame answer = extendedRead((static_cast<uint32_t>(ADDRESS_BIT_16) << 16) | low, 1);
            CHECK(answer[EXT_RETURN_CODE_AT] == RETURN_CODE_VOID);
            CHECK(extendedData(answer).empty());
        }
    }
} // namespace

// Every range of the table is read by both services or by none, and the data are the same
TEST_CASE("SYSTEM B A_MemoryExtended_Read reaches the memory of A_Memory_Read", "[protocol][APCI][memory][ext]")
{
    run(sameRangeAsMemoryRead);
}

// A MemMapper: the mapped pages, the border of two pages and a range that only starts in a mapped page
TEST_CASE("SYSTEM B A_MemoryExtended_Read reaches the pages of the MemMapper", "[protocol][APCI][memory][ext]")
{
    run(sameRangeAsMemoryReadWithMapper);
}

// A memory extension behind the user EEPROM: its edges, the border to the user EEPROM, a range that starts inside
TEST_CASE("SYSTEM B A_MemoryExtended_Read reaches the memory extension", "[protocol][APCI][memory][ext]")
{
    run(sameRangeAsMemoryReadWithExtension);
}

// A_Memory_Read has 16 bit, so 013300h is not the user EEPROM at 3300h (TSSJ 5.2.6: an address that is not there)
TEST_CASE("SYSTEM B A_MemoryExtended_Read does not cut an address to 16 bit", "[protocol][APCI][memory][ext]")
{
    run(noAddressAbove16Bit);
}

// Every range of the table is written by both services or by none; a range that is not there as a whole is
// E_ADDRESS_VOID and nothing of it is written
TEST_CASE("SYSTEM B A_MemoryExtended_Write reaches the memory of A_Memory_Write", "[protocol][APCI][memory][ext]")
{
    run(sameRangeAsMemoryWrite);
}

// A MemMapper: the mapped pages, the border of two pages and a range that only starts in a mapped page
TEST_CASE("SYSTEM B A_MemoryExtended_Write reaches the pages of the MemMapper", "[protocol][APCI][memory][ext]")
{
    run(sameRangeAsMemoryWriteWithMapper);
}

// A memory extension behind the user EEPROM: its edges, the border to the user EEPROM, a range that starts inside
TEST_CASE("SYSTEM B A_MemoryExtended_Write reaches the memory extension", "[protocol][APCI][memory][ext]")
{
    run(sameRangeAsMemoryWriteWithExtension);
}

// A_Memory_Write has 16 bit, so 013300h is not the user EEPROM at 3300h
TEST_CASE("SYSTEM B A_MemoryExtended_Write does not cut an address to 16 bit", "[protocol][APCI][memory][ext]")
{
    run(noWriteAbove16Bit);
}
