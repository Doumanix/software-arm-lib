/*
 * Fixture of the tests of the extended memory services of the System B core (CMake option
 * SBLIB_SYSTEMB_EXTENDED_SERVICES): a host with the memory map of the TSSJ (KNX 08_TSSJ v1.11 2.5.2, 5), the objects 0
 * to 5 of the core and the services. The requests and responses are APDUs from the TPCI octet on, as in the telegrams
 * of the TSSJ; the lengths count the octets behind the TPCI octet.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_EXTENDED_MEMORY_FIXTURE_H_
#define TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_EXTENDED_MEMORY_FIXTURE_H_

#include "systemb_services_fixture.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace systemBServicesExtendedMemoryFixture
{
    using namespace systemBServicesFixture;

    // The memory map of the TSSJ (5, footnote 13): 0A000h to 0AFFFh read and write, 0B000h to 0BFFFh read only, 0C000h
    // to 0CFFFh write only, one block behind the other
    constexpr uint32_t READ_WRITE_START = 0x0A000;
    constexpr uint32_t READ_ONLY_START = 0x0B000;
    constexpr uint32_t WRITE_ONLY_START = 0x0C000;
    constexpr uint32_t MEMORY_END = 0x0D000; //!< behind the last octet
    constexpr uint32_t BLOCK_SIZE = 0x1000;
    constexpr uint32_t MEMORY_SIZE = MEMORY_END - READ_WRITE_START;

    /// The number of data octets of a response that fills the APDU up to SBLIB_MAX_APDU_LENGTH: the octets behind the
    /// APCI are the Return Code and the address (3.4.9.1 Figure 68)
    constexpr uint8_t RESPONSE_HEADER_LENGTH = 5;
    constexpr uint8_t READ_CAPACITY = SBLIB_MAX_APDU_LENGTH - RESPONSE_HEADER_LENGTH;

    // Octets of a response of A_MemoryExtended_Read from the TPCI octet on (3.4.9.1 Figure 67): the Return Code and
    // the first data octet (octet 12 of the spec)
    constexpr uint8_t RESPONSE_RETURN_CODE_AT = 2;
    constexpr uint8_t RESPONSE_DATA_AT = 6;

    /** What a range of the memory of the test allows */
    enum class Block : uint8_t
    {
        Void,
        ReadWrite,
        ReadOnly,
        WriteOnly
    };

    /**
     * Host of the test with the memory map of the TSSJ. It counts what the core asks and does, and keeps the address
     * that it was asked for, so a test sees an address that was cut.
     */
    class MemoryHost final : public FakeHost
    {
    public:
        explicit MemoryHost(SystemBStore& store) :
            FakeHost(store)
        {}

        SystemBReturnCode memoryAccess(const uint32_t address, const uint32_t count,
                                       const SystemBMemoryAccess access) override
        {
            accessCalls++;
            lastAccessAddress = address;
            lastAccessCount = count;
            // the fault of the first octet counts
            for (uint32_t octet = 0; octet < count; octet++)
            {
                const Block block = blockAt(address + octet);
                if (block == Block::Void)
                {
                    return SystemBReturnCode::AddressVoid;
                }
                if ((block == Block::WriteOnly) && (access == SystemBMemoryAccess::Read))
                {
                    return SystemBReturnCode::AccessWriteOnly;
                }
                if ((block == Block::ReadOnly) && (access == SystemBMemoryAccess::Write))
                {
                    return SystemBReturnCode::AccessReadOnly;
                }
            }
            return SystemBReturnCode::Success;
        }

        bool readMemory(const uint32_t address, uint8_t* dst, const uint32_t count) override
        {
            readCalls++;
            lastReadAddress = address;
            if (failReads || (blockAt(address) == Block::Void) || (blockAt(address + count - 1) == Block::Void))
            {
                return false;
            }
            memcpy(dst, memory + (address - READ_WRITE_START), count);
            return true;
        }

        bool writeMemory(const uint32_t address, const uint8_t* src, const uint32_t count) override
        {
            writeCalls++;
            lastWriteAddress = address;
            if (failWrites || (blockAt(address) == Block::Void) || (blockAt(address + count - 1) == Block::Void))
            {
                return false;
            }
            memcpy(memory + (address - READ_WRITE_START), src, count);
            return true;
        }

        /// @return what the block of the memory map at @p address allows
        static Block blockAt(const uint32_t address)
        {
            if ((address < READ_WRITE_START) || (address >= MEMORY_END))
            {
                return Block::Void;
            }
            if (address < READ_ONLY_START)
            {
                return Block::ReadWrite;
            }
            if (address < WRITE_ONLY_START)
            {
                return Block::ReadOnly;
            }
            return Block::WriteOnly;
        }

        uint8_t memory[MEMORY_SIZE] = {};
        bool failReads = false;  //!< the memory can't be read although memoryAccess() allowed it
        bool failWrites = false; //!< the memory can't be written although memoryAccess() allowed it
        int accessCalls = 0;
        int readCalls = 0;
        int writeCalls = 0;
        uint32_t lastAccessAddress = 0;
        uint32_t lastAccessCount = 0;
        uint32_t lastReadAddress = 0;
        uint32_t lastWriteAddress = 0;
    };

    /** The objects 0 to 5 of the core, a host with the memory map of the TSSJ, the services and a response buffer */
    struct MemoryFixture : CoreFixture
    {
        MemoryHost memoryHost{store};
        SystemBServices services{store, list, memoryHost, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// A request of @p apduLength octets behind the TPCI octet
        SystemBServiceResult request(const ApciCommand apciCmd, const uint8_t* apdu, const uint8_t apduLength)
        {
            return services.processApci(apciCmd, apdu, apduLength, response, responseLength);
        }

        /// Sends @p apdu and checks that the response is @p expected
        template<size_t RequestSize, size_t ExpectedSize>
        void exchange(const ApciCommand apciCmd, const uint8_t (&apdu)[RequestSize],
                      const uint8_t (&expected)[ExpectedSize])
        {
            REQUIRE(request(apciCmd, apdu, lengthOf(RequestSize)) == SystemBServiceResult::Response);
            REQUIRE(responseLength == lengthOf(ExpectedSize));
            CHECK(memcmp(response, expected, ExpectedSize) == 0);
        }

        /// Sets the memory of the test at @p address to the octets @p data
        template<size_t Size>
        void setMemory(const uint32_t address, const uint8_t (&data)[Size])
        {
            memcpy(memoryHost.memory + (address - READ_WRITE_START), data, Size);
        }
    };
} // namespace systemBServicesExtendedMemoryFixture

#endif /* TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_EXTENDED_MEMORY_FIXTURE_H_ */
