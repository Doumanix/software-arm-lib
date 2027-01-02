/*
 * Tests of SystemBHost::memoryAccess without an override (CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES): the host of
 * a device that doesn't know the extended memory services (KNX 03_03_07 v02.01.01 3.4.9) reaches what A_Memory_Read
 * and A_Memory_Write reach (3.5.3, 3.5.4: an address of 16 bit).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    constexpr uint32_t SERVICE_COUNT_MAX = 250; //!< the largest number of octets of a request (3.4.9.1, 3.4.9.2)
    constexpr uint32_t LAST_ADDRESS_16_BIT = 0xFFFF;
    constexpr uint32_t FIRST_ADDRESS_ABOVE_16_BIT = 0x10000;
    constexpr uint32_t ADDRESS_CUT_TO_A000 = 0x01A000; //!< 24 bit, cut to 16 bit it is A000h
    constexpr uint32_t LAST_ADDRESS_24_BIT = 0xFFFFFF;
    constexpr uint32_t LARGEST_COUNT = 0xFFFFFFFF;

    struct Range
    {
        uint32_t address;
        uint32_t count;
    };

    constexpr Range RANGES_IN_16_BIT[] = {
        {0x0000, 1}, {HOST_MEMORY_START, HOST_MEMORY_SIZE}, {0xA000, SERVICE_COUNT_MAX}, {LAST_ADDRESS_16_BIT, 1},
        {LAST_ADDRESS_16_BIT - SERVICE_COUNT_MAX + 1, SERVICE_COUNT_MAX}, {0x0000, LAST_ADDRESS_16_BIT + 1}};

    constexpr Range RANGES_ABOVE_16_BIT[] = {
        {FIRST_ADDRESS_ABOVE_16_BIT, 1}, {ADDRESS_CUT_TO_A000, 1}, {ADDRESS_CUT_TO_A000, SERVICE_COUNT_MAX},
        {LAST_ADDRESS_24_BIT, 1}, {LARGEST_COUNT, 1}};

    constexpr Range RANGES_ACROSS_16_BIT[] = {
        {LAST_ADDRESS_16_BIT, 2},
        {LAST_ADDRESS_16_BIT - 1, 3},
        {LAST_ADDRESS_16_BIT - SERVICE_COUNT_MAX + 1, SERVICE_COUNT_MAX + 1},
        {0x0000, LAST_ADDRESS_16_BIT + 2}, {0x0000, LARGEST_COUNT}, {0x0001, LAST_ADDRESS_16_BIT + 1}};
} // namespace

// What A_Memory_Read and A_Memory_Write can ask for stays Success; the host decides with readMemory() and
// writeMemory() (the core answers E_MEMORY_ERROR if they fail)
TEST_CASE("SystemBHost memoryAccess without an override allows a range within 16 bit", "[systemb][host][ext]")
{
    CoreFixture f;

    for (const Range& range : RANGES_IN_16_BIT)
    {
        INFO("address " << range.address << " count " << range.count);
        CHECK(f.host.memoryAccess(range.address, range.count, SystemBMemoryAccess::Read) == SystemBReturnCode::Success);
        CHECK(f.host.memoryAccess(range.address, range.count, SystemBMemoryAccess::Write) ==
              SystemBReturnCode::Success);
    }
}

// A device that is written for the 16 bit address could cut a larger one, so the default doesn't serve an address
// above FFFFh (E_ADDRESS_VOID)
TEST_CASE("SystemBHost memoryAccess without an override voids an address above 16 bit", "[systemb][host][ext]")
{
    CoreFixture f;

    for (const Range& range : RANGES_ABOVE_16_BIT)
    {
        INFO("address " << range.address << " count " << range.count);
        CHECK(f.host.memoryAccess(range.address, range.count, SystemBMemoryAccess::Read) ==
              SystemBReturnCode::AddressVoid);
        CHECK(f.host.memoryAccess(range.address, range.count, SystemBMemoryAccess::Write) ==
              SystemBReturnCode::AddressVoid);
    }
}

// the range counts as a whole: start plus count must not pass FFFFh, and not overflow 32 bit
TEST_CASE("SystemBHost memoryAccess without an override voids a range that ends above 16 bit", "[systemb][host][ext]")
{
    CoreFixture f;

    for (const Range& range : RANGES_ACROSS_16_BIT)
    {
        INFO("address " << range.address << " count " << range.count);
        CHECK(f.host.memoryAccess(range.address, range.count, SystemBMemoryAccess::Read) ==
              SystemBReturnCode::AddressVoid);
        CHECK(f.host.memoryAccess(range.address, range.count, SystemBMemoryAccess::Write) ==
              SystemBReturnCode::AddressVoid);
    }
}
