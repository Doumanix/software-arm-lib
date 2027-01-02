/*
 * Tests of SystemBServices: A_MemoryExtended_Read (KNX 03_03_07 v02.01.01 3.4.9.1) with the cases of 08_TSSJ v1.11
 * 5.2, except 5.2.2 (access levels). The requests and responses are APDUs from the TPCI octet on, as in the telegrams
 * of the TSSJ. Built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_memory_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedMemoryFixture;

namespace
{
    constexpr uint8_t READ_RESPONSE_HIGH = 0x01; //!< the first octet of a response, the transport layer adds its TPCI
    constexpr uint8_t TSSJ_COUNT_OVER_FRAME = 0xFA; //!< 250 octets: more than an L_Data_Extended frame holds (5.2.5)
    constexpr uint8_t TSSJ_COUNT_OF_FRAME = 0xF9;   //!< 249 octets, the largest response of a frame of 254 octets
} // namespace

// TSSJ 5.2.1: 6 octets from 0A000h, the memory holds 12 34 56 78 9A BC
TEST_CASE("SystemBServices A_MemoryExtended_Read of a readable range", "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    const uint8_t content[] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC};
    f.setMemory(READ_WRITE_START, content);

    const uint8_t read[] = {0x01, 0xFD, 0x06, 0x00, 0xA0, 0x00};
    const uint8_t expected[] = {0x01, 0xFE, RETURN_CODE_SUCCESS, 0x00, 0xA0, 0x00, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.lastReadAddress == READ_WRITE_START);
}

// TSSJ 5.2.3: the block of 0C000h is write only, a read is answered with E_ACCESS_WRITE_ONLY (FAh) and no data
TEST_CASE("SystemBServices A_MemoryExtended_Read of a write only range", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t read[] = {0x41, 0xFD, 0x06, 0x00, 0xC0, 0x00};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_WRITE_ONLY, 0x00, 0xC0, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.readCalls == 0);
}

// TSSJ 5.2.4: 6 octets from 0BFFFh, the first one is read only memory, the others are write only
TEST_CASE("SystemBServices A_MemoryExtended_Read of a range that is partly write only",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t read[] = {0x41, 0xFD, 0x06, 0x00, 0xBF, 0xFF};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_WRITE_ONLY, 0x00, 0xBF, 0xFF};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.readCalls == 0);
}

// TSSJ 5.2.5 (1): 0 octets are E_ERROR (FFh), the host is not asked
TEST_CASE("SystemBServices A_MemoryExtended_Read of 0 octets", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t read[] = {0x01, 0xFD, 0x00, 0x00, 0xA0, 0x00};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_ERROR, 0x00, 0xA0, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.accessCalls == 0);
    CHECK(f.memoryHost.readCalls == 0);
}

// TSSJ 5.2.5 (3): 250 octets don't fit into any frame, E_LENGTH_EXCEEDS_MAX_APDU_LENGTH (F4h) and no data
TEST_CASE("SystemBServices A_MemoryExtended_Read of more octets than a frame holds", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t read[] = {0x01, 0xFD, TSSJ_COUNT_OVER_FRAME, 0x00, 0xA0, 0x00};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_LENGTH_EXCEEDS, 0x00, 0xA0, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.accessCalls == 0);
    CHECK(f.memoryHost.readCalls == 0);
}

// TSSJ 5.2.5 (5) with the APDU of 254 octets: 249 octets are the largest number that a response holds. The response
// fills the APDU up to SBLIB_MAX_APDU_LENGTH, and the first and the last octet of the data are the first and the last
// of the memory (one octet more, 250, is the case of 5.2.5 (3) above)
TEST_CASE("SystemBServices A_MemoryExtended_Read of the largest number of the frame",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    for (uint32_t idx = 0; idx < BLOCK_SIZE; idx++)
    {
        f.memoryHost.memory[idx] = static_cast<uint8_t>(idx);
    }

    const uint8_t read[] = {0x01, 0xFD, TSSJ_COUNT_OF_FRAME, 0x00, 0xA0, 0x00};
    REQUIRE(f.request(APCI_MEMORY_EXT_READ_PDU, read, lengthOf(sizeof(read))) == SystemBServiceResult::Response);
    CHECK(f.response[RESPONSE_RETURN_CODE_AT] == RETURN_CODE_SUCCESS);
    CHECK(f.responseLength == SBLIB_MAX_APDU_LENGTH);
    CHECK(f.response[RESPONSE_DATA_AT] == 0x00);
    CHECK(f.response[RESPONSE_DATA_AT + TSSJ_COUNT_OF_FRAME - 1] == static_cast<uint8_t>(TSSJ_COUNT_OF_FRAME - 1));
}

// TSSJ 5.2.6: the addresses 00000h and FA000h are not there, E_ADDRESS_VOID (FDh) and no data
TEST_CASE("SystemBServices A_MemoryExtended_Read of an address that is not there", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t readLow[] = {0x01, 0xFD, 0x06, 0x00, 0x00, 0x00};
    const uint8_t voidLow[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0x00, 0x00, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, readLow, voidLow);

    const uint8_t readHigh[] = {0x01, 0xFD, 0x06, 0x0F, 0xA0, 0x00};
    const uint8_t voidHigh[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0x0F, 0xA0, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, readHigh, voidHigh);
    CHECK(f.memoryHost.readCalls == 0);
}

// A range that crosses the edge of the memory: the first octet that can't be read decides the Return Code. In front of
// the memory it is void; 0CFFFh is the last octet and write only, the octet behind it is void
TEST_CASE("SystemBServices A_MemoryExtended_Read of a range at the edge of the memory",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t readInFront[] = {0x01, 0xFD, 0x02, 0x00, 0x9F, 0xFF};
    const uint8_t voidInFront[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0x00, 0x9F, 0xFF};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, readInFront, voidInFront);

    const uint8_t readBehind[] = {0x01, 0xFD, 0x02, 0x00, 0xCF, 0xFF};
    const uint8_t writeOnlyFirst[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_WRITE_ONLY, 0x00, 0xCF, 0xFF};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, readBehind, writeOnlyFirst);
    CHECK(f.memoryHost.readCalls == 0);
}

// An address above FFFFh is never cut to 16 bit: 01A000h is not there although A000h is memory (TSSJ 5.2.6)
TEST_CASE("SystemBServices A_MemoryExtended_Read does not cut the address to 16 bit",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t read[] = {0x01, 0xFD, 0x06, 0x01, 0xA0, 0x00};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0x01, 0xA0, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.lastAccessAddress == 0x01A000);
    CHECK(f.memoryHost.readCalls == 0);
}

// start plus number: the last octet of the 24 bit address space is asked of the host, one more is not there and the
// host is not asked (the sum doesn't wrap around to the start of the memory)
TEST_CASE("SystemBServices A_MemoryExtended_Read at the end of the 24 bit address space",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t last[] = {0x01, 0xFD, 0x01, 0xFF, 0xFF, 0xFF};
    const uint8_t voidLast[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0xFF, 0xFF, 0xFF};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, last, voidLast);
    CHECK(f.memoryHost.accessCalls == 1);
    CHECK(f.memoryHost.lastAccessAddress == MEMORY_EXT_ADDRESS_MAX);

    const uint8_t behind[] = {0x01, 0xFD, 0x02, 0xFF, 0xFF, 0xFF};
    const uint8_t voidBehind[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0xFF, 0xFF, 0xFF};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, behind, voidBehind);
    CHECK(f.memoryHost.accessCalls == 1);

    // the largest number that a response holds, from an address that ends one octet behind the address space
    constexpr uint32_t WRAP_START = MEMORY_EXT_ADDRESS_MAX - READ_CAPACITY + 2;
    const uint8_t wrap[] = {0x01, 0xFD, READ_CAPACITY, static_cast<uint8_t>(WRAP_START >> 16),
                            static_cast<uint8_t>(WRAP_START >> 8), static_cast<uint8_t>(WRAP_START)};
    const uint8_t voidWrap[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, static_cast<uint8_t>(WRAP_START >> 16),
                                static_cast<uint8_t>(WRAP_START >> 8), static_cast<uint8_t>(WRAP_START)};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, wrap, voidWrap);
    CHECK(f.memoryHost.accessCalls == 1);
}

// A host that allowed the range but can't read it: E_MEMORY_ERROR (F1h) and no data
TEST_CASE("SystemBServices A_MemoryExtended_Read that the memory fails", "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    f.memoryHost.failReads = true;

    const uint8_t read[] = {0x01, 0xFD, 0x06, 0x00, 0xA0, 0x00};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_MEMORY_ERROR, 0x00, 0xA0, 0x00};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
    CHECK(f.memoryHost.readCalls == 1);
}

// A host that doesn't override memoryAccess() (FakeHost): the default allows the range up to FFFFh and readMemory()
// decides (the memory of the fake host is at 0100h); above FFFFh the default answers E_ADDRESS_VOID
TEST_CASE("SystemBServices A_MemoryExtended_Read of a host without an override", "[systemb][services][ext][memory]")
{
    ServicesFixture f;
    const uint8_t content[] = {0xC3, 0x3C};
    REQUIRE(f.host.writeMemory(HOST_MEMORY_START, content, sizeof(content)));

    const uint8_t read[] = {0x01, 0xFD, 0x02, 0x00, 0x01, 0x00};
    const uint8_t expected[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_SUCCESS, 0x00, 0x01, 0x00, 0xC3, 0x3C};
    REQUIRE(f.request(APCI_MEMORY_EXT_READ_PDU, read, lengthOf(sizeof(read))) == SystemBServiceResult::Response);
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    const uint8_t unreachable[] = {0x01, 0xFD, 0x02, 0x00, 0x02, 0x00};
    const uint8_t memoryError[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_MEMORY_ERROR, 0x00, 0x02, 0x00};
    REQUIRE(f.request(APCI_MEMORY_EXT_READ_PDU, unreachable, lengthOf(sizeof(unreachable))) ==
            SystemBServiceResult::Response);
    REQUIRE(f.responseLength == lengthOf(sizeof(memoryError)));
    CHECK(memcmp(f.response, memoryError, sizeof(memoryError)) == 0);

    // 010100h is 0100h cut to 16 bit
    const uint8_t above[] = {0x01, 0xFD, 0x02, 0x01, 0x01, 0x00};
    const uint8_t voidAbove[] = {READ_RESPONSE_HIGH, 0xFE, RETURN_CODE_VOID, 0x01, 0x01, 0x00};
    REQUIRE(f.request(APCI_MEMORY_EXT_READ_PDU, above, lengthOf(sizeof(above))) == SystemBServiceResult::Response);
    REQUIRE(f.responseLength == lengthOf(sizeof(voidAbove)));
    CHECK(memcmp(f.response, voidAbove, sizeof(voidAbove)) == 0);
}

// A request without the number or the address is ignored (the PDU has 6 octets from the TPCI octet on, Figure 66)
TEST_CASE("SystemBServices A_MemoryExtended_Read that is too short", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const uint8_t read[] = {0x01, 0xFD, 0x06, 0x00, 0xA0, 0x00};
    for (uint8_t size = 1; size < sizeof(read); size++)
    {
        INFO("size " << static_cast<int>(size));
        CHECK(f.request(APCI_MEMORY_EXT_READ_PDU, read, lengthOf(size)) == SystemBServiceResult::NoResponse);
    }
    CHECK(f.memoryHost.accessCalls == 0);
}
