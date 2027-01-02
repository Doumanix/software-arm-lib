/*
 * Tests of SystemBServices: A_MemoryExtended_Write (KNX 03_03_07 v02.01.01 3.4.9.2) with the cases of 08_TSSJ v1.11
 * 5.1, except 5.1.3 (access levels). The requests and responses are APDUs from the TPCI octet on, as in the telegrams
 * of the TSSJ. Built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_memory_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedMemoryFixture;

namespace
{
    using Octets = std::vector<uint8_t>;

    constexpr uint8_t WRITE_REQUEST_TPCI = 0x01;
    constexpr uint8_t WRITE_REQUEST_APCI = 0xFB;
    constexpr uint8_t WRITE_RESPONSE_TPCI = 0x01; //!< the first octet of a response, the transport layer adds its TPCI
    constexpr uint8_t WRITE_RESPONSE_APCI = 0xFC;
    constexpr uint8_t TSSJ_COUNT_OF_FRAME = 0xF9;   //!< 249 octets, the most that a frame of 254 octets holds (5.1.2)
    constexpr uint8_t TSSJ_COUNT_OVER_FRAME = 0xFA; //!< one more than the data of the request (5.1.6)
    constexpr uint8_t UNWRITTEN = 0xEE;             //!< the content of the memory of a test that shows a write
    constexpr uint8_t ADDRESS_HIGH_Pos = 16;
    constexpr uint8_t ADDRESS_MIDDLE_Pos = 8;
    constexpr uint8_t SIX_OCTETS = 6;
    constexpr size_t RESPONSE_SIZE = 6; //!< the octets of a response from the TPCI octet on (3.4.9.2 Figure 70)

    /// The request A_MemoryExtended_Write from the TPCI octet on: @p count is the number of the request, which a test
    /// sets apart from the number of the data octets
    Octets writeRequest(const uint8_t count, const uint32_t address, const Octets& data)
    {
        Octets request = {WRITE_REQUEST_TPCI,
                          WRITE_REQUEST_APCI,
                          count,
                          static_cast<uint8_t>(address >> ADDRESS_HIGH_Pos),
                          static_cast<uint8_t>(address >> ADDRESS_MIDDLE_Pos),
                          static_cast<uint8_t>(address)};
        request.insert(request.end(), data.begin(), data.end());
        return request;
    }

    /// The data 01h, 02h, ... of @p count octets
    Octets counting(const uint8_t count)
    {
        Octets data;
        for (uint8_t idx = 1; idx <= count; idx++)
        {
            data.push_back(idx);
        }
        return data;
    }

    /// The response to a write of the address: the Return Code and the address, no data
    Octets writeResponse(const uint8_t returnCode, const uint32_t address)
    {
        return {WRITE_RESPONSE_TPCI,
                WRITE_RESPONSE_APCI,
                returnCode,
                static_cast<uint8_t>(address >> ADDRESS_HIGH_Pos),
                static_cast<uint8_t>(address >> ADDRESS_MIDDLE_Pos),
                static_cast<uint8_t>(address)};
    }

    /// Sends @p request and checks the response
    void exchange(MemoryFixture& f, const Octets& request, const Octets& expected)
    {
        REQUIRE(f.request(APCI_MEMORY_EXT_WRITE_PDU, request.data(), lengthOf(request.size())) ==
                SystemBServiceResult::Response);
        REQUIRE(f.responseLength == lengthOf(expected.size()));
        CHECK(Octets(f.response, f.response + expected.size()) == expected);
    }

    /// @return the octets of the memory of the test from @p address
    Octets memoryAt(const MemoryFixture& f, const uint32_t address, const size_t count)
    {
        const uint8_t* first = f.memoryHost.memory + (address - READ_WRITE_START);
        return Octets(first, first + count);
    }

    /// Sets the whole memory of the test to UNWRITTEN, so a write shows
    void fillUnwritten(MemoryFixture& f)
    {
        std::fill_n(f.memoryHost.memory, MEMORY_SIZE, UNWRITTEN);
    }
} // namespace

// TSSJ 5.1.1: 6 octets to 0A000h, the response is E_SUCCESS (00h) with the address and no data (the response with the
// CRC, the second one of the TSSJ, is not required); the octets are read back by A_MemoryExtended_Read
TEST_CASE("SystemBServices A_MemoryExtended_Write of a writable range", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    exchange(f, writeRequest(SIX_OCTETS, READ_WRITE_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_SUCCESS, READ_WRITE_START));
    CHECK(memoryAt(f, READ_WRITE_START, SIX_OCTETS) == counting(SIX_OCTETS));
    CHECK(f.memoryHost.lastWriteAddress == READ_WRITE_START);

    const uint8_t read[] = {0x01, 0xFD, SIX_OCTETS, 0x00, 0xA0, 0x00};
    const uint8_t expected[] = {0x01, 0xFE, 0x00, 0x00, 0xA0, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    f.exchange(APCI_MEMORY_EXT_READ_PDU, read, expected);
}

// TSSJ 5.1.2: the largest write of a frame of 254 octets, 249 octets to 0A000h
TEST_CASE("SystemBServices A_MemoryExtended_Write of the largest number of the frame",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    exchange(f, writeRequest(TSSJ_COUNT_OF_FRAME, READ_WRITE_START, counting(TSSJ_COUNT_OF_FRAME)),
             writeResponse(RETURN_CODE_SUCCESS, READ_WRITE_START));
    CHECK(memoryAt(f, READ_WRITE_START, TSSJ_COUNT_OF_FRAME) == counting(TSSJ_COUNT_OF_FRAME));
}

// TSSJ 5.1.4: the block of 0B000h is read only, E_ACCESS_READ_ONLY (FBh); the host is not asked to write
TEST_CASE("SystemBServices A_MemoryExtended_Write of a read only range", "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    fillUnwritten(f);

    exchange(f, writeRequest(SIX_OCTETS, READ_ONLY_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_READ_ONLY, READ_ONLY_START));
    CHECK(f.memoryHost.writeCalls == 0);
    CHECK(memoryAt(f, READ_ONLY_START, SIX_OCTETS) == Octets(SIX_OCTETS, UNWRITTEN));
}

// TSSJ 5.1.5: 6 octets from 0AFFFh start in the last octet that is writable and run into read only memory; the same
// from 0BFFFh, the last octet of the read only block. Nothing is written, not even the octet at 0AFFFh
TEST_CASE("SystemBServices A_MemoryExtended_Write of a range that is partly read only",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    fillUnwritten(f);

    exchange(f, writeRequest(SIX_OCTETS, READ_ONLY_START - 1, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_READ_ONLY, READ_ONLY_START - 1));
    exchange(f, writeRequest(SIX_OCTETS, WRITE_ONLY_START - 1, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_READ_ONLY, WRITE_ONLY_START - 1));
    CHECK(f.memoryHost.writeCalls == 0);
    CHECK(memoryAt(f, READ_ONLY_START - 1, 1) == Octets(1, UNWRITTEN));
    CHECK(memoryAt(f, WRITE_ONLY_START - 1, 1) == Octets(1, UNWRITTEN));
}

// A write only block is writable, 0C000h and its last octet 0CFFFh
TEST_CASE("SystemBServices A_MemoryExtended_Write of a write only range", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    exchange(f, writeRequest(SIX_OCTETS, WRITE_ONLY_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_SUCCESS, WRITE_ONLY_START));
    CHECK(memoryAt(f, WRITE_ONLY_START, SIX_OCTETS) == counting(SIX_OCTETS));

    exchange(f, writeRequest(1, MEMORY_END - 1, counting(1)), writeResponse(RETURN_CODE_SUCCESS, MEMORY_END - 1));
    CHECK(memoryAt(f, MEMORY_END - 1, 1) == counting(1));
}

// TSSJ 5.1.6: a number that is not the number of the data octets is E_ERROR (FFh) and nothing is written: 0 with one
// octet, 5 and 7 with 6 octets, and 250 with the 249 octets that a frame holds
TEST_CASE("SystemBServices A_MemoryExtended_Write with a number that does not match the data",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    fillUnwritten(f);

    exchange(f, writeRequest(0, READ_WRITE_START, counting(1)), writeResponse(RETURN_CODE_ERROR, READ_WRITE_START));
    exchange(f, writeRequest(SIX_OCTETS - 1, READ_WRITE_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_ERROR, READ_WRITE_START));
    exchange(f, writeRequest(SIX_OCTETS + 1, READ_WRITE_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_ERROR, READ_WRITE_START));
    exchange(f, writeRequest(TSSJ_COUNT_OVER_FRAME, READ_WRITE_START, counting(TSSJ_COUNT_OF_FRAME)),
             writeResponse(RETURN_CODE_ERROR, READ_WRITE_START));
    CHECK(f.memoryHost.accessCalls == 0);
    CHECK(f.memoryHost.writeCalls == 0);
    CHECK(memoryAt(f, READ_WRITE_START, TSSJ_COUNT_OF_FRAME) == Octets(TSSJ_COUNT_OF_FRAME, UNWRITTEN));
}

// 0 octets with no data at all is E_ERROR as well, the request has the 6 octets of its header
TEST_CASE("SystemBServices A_MemoryExtended_Write of 0 octets", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    exchange(f, writeRequest(0, READ_WRITE_START, {}), writeResponse(RETURN_CODE_ERROR, READ_WRITE_START));
    CHECK(f.memoryHost.accessCalls == 0);
    CHECK(f.memoryHost.writeCalls == 0);
}

// TSSJ 5.1.7: the addresses 00000h and FA000h are not there, E_ADDRESS_VOID (FDh)
TEST_CASE("SystemBServices A_MemoryExtended_Write to an address that is not there", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    exchange(f, writeRequest(SIX_OCTETS, 0x000000, counting(SIX_OCTETS)), writeResponse(RETURN_CODE_VOID, 0x000000));
    exchange(f, writeRequest(SIX_OCTETS, 0x0FA000, counting(SIX_OCTETS)), writeResponse(RETURN_CODE_VOID, 0x0FA000));
    CHECK(f.memoryHost.writeCalls == 0);
}

// A range that starts in front of the memory is void as a whole, the octets that are memory are not written
TEST_CASE("SystemBServices A_MemoryExtended_Write of a range that starts in front of the memory",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    fillUnwritten(f);

    exchange(f, writeRequest(SIX_OCTETS, READ_WRITE_START - 1, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_VOID, READ_WRITE_START - 1));
    CHECK(f.memoryHost.writeCalls == 0);
    CHECK(memoryAt(f, READ_WRITE_START, SIX_OCTETS - 1) == Octets(SIX_OCTETS - 1, UNWRITTEN));
}

// A range that ends behind the memory: 0CFFFh is writable, the octet behind it is void; nothing is written
TEST_CASE("SystemBServices A_MemoryExtended_Write of a range that ends behind the memory",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    fillUnwritten(f);

    exchange(f, writeRequest(2, MEMORY_END - 1, counting(2)), writeResponse(RETURN_CODE_VOID, MEMORY_END - 1));
    CHECK(f.memoryHost.writeCalls == 0);
    CHECK(memoryAt(f, MEMORY_END - 1, 1) == Octets(1, UNWRITTEN));
}

// An address above FFFFh is never cut to 16 bit: 01A000h is not there although A000h is writable (TSSJ 5.1.7)
TEST_CASE("SystemBServices A_MemoryExtended_Write does not cut the address to 16 bit",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    fillUnwritten(f);

    exchange(f, writeRequest(SIX_OCTETS, 0x01A000, counting(SIX_OCTETS)), writeResponse(RETURN_CODE_VOID, 0x01A000));
    CHECK(f.memoryHost.lastAccessAddress == 0x01A000);
    CHECK(f.memoryHost.writeCalls == 0);
    CHECK(memoryAt(f, READ_WRITE_START, SIX_OCTETS) == Octets(SIX_OCTETS, UNWRITTEN));
}

// start plus number: the last octet of the 24 bit address space is asked of the host, one more is not there and the
// host is not asked (the sum doesn't wrap around to the start of the memory)
TEST_CASE("SystemBServices A_MemoryExtended_Write at the end of the 24 bit address space",
          "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    exchange(f, writeRequest(1, MEMORY_EXT_ADDRESS_MAX, counting(1)),
             writeResponse(RETURN_CODE_VOID, MEMORY_EXT_ADDRESS_MAX));
    CHECK(f.memoryHost.accessCalls == 1);
    CHECK(f.memoryHost.lastAccessAddress == MEMORY_EXT_ADDRESS_MAX);

    exchange(f, writeRequest(2, MEMORY_EXT_ADDRESS_MAX, counting(2)),
             writeResponse(RETURN_CODE_VOID, MEMORY_EXT_ADDRESS_MAX));
    exchange(f, writeRequest(SIX_OCTETS, MEMORY_EXT_ADDRESS_MAX - SIX_OCTETS + 2, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_VOID, MEMORY_EXT_ADDRESS_MAX - SIX_OCTETS + 2));
    CHECK(f.memoryHost.accessCalls == 1);
    CHECK(f.memoryHost.writeCalls == 0);
}

// A host that allowed the range but can't write it: E_MEMORY_ERROR (F1h)
TEST_CASE("SystemBServices A_MemoryExtended_Write that the memory fails", "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    f.memoryHost.failWrites = true;

    exchange(f, writeRequest(SIX_OCTETS, READ_WRITE_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_MEMORY_ERROR, READ_WRITE_START));
    CHECK(f.memoryHost.writeCalls == 1);
}

// The verify mode has no influence on the service (3.4.9.2): the response has no data, like without it
TEST_CASE("SystemBServices A_MemoryExtended_Write ignores the verify mode", "[systemb][services][ext][memory]")
{
    MemoryFixture f;
    f.memoryHost.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL_VERIFY;

    exchange(f, writeRequest(SIX_OCTETS, READ_WRITE_START, counting(SIX_OCTETS)),
             writeResponse(RETURN_CODE_SUCCESS, READ_WRITE_START));
    CHECK(memoryAt(f, READ_WRITE_START, SIX_OCTETS) == counting(SIX_OCTETS));
}

// A host that doesn't override memoryAccess() (FakeHost): the default allows the range up to FFFFh and writeMemory()
// decides (the memory of the fake host is at 0100h); above FFFFh the default answers E_ADDRESS_VOID
TEST_CASE("SystemBServices A_MemoryExtended_Write to a host without an override", "[systemb][services][ext][memory]")
{
    ServicesFixture f;
    const Octets data = counting(2);

    Octets request = writeRequest(2, HOST_MEMORY_START, data);
    REQUIRE(f.request(APCI_MEMORY_EXT_WRITE_PDU, request.data(), lengthOf(request.size())) ==
            SystemBServiceResult::Response);
    CHECK(Octets(f.response, f.response + RESPONSE_SIZE) == writeResponse(RETURN_CODE_SUCCESS, HOST_MEMORY_START));
    CHECK(f.host.memory[0] == data[0]);
    CHECK(f.host.memory[1] == data[1]);

    // 0200h is behind the memory of the fake host: allowed by the default, failed by the host
    request = writeRequest(2, HOST_MEMORY_START + HOST_MEMORY_SIZE, data);
    REQUIRE(f.request(APCI_MEMORY_EXT_WRITE_PDU, request.data(), lengthOf(request.size())) ==
            SystemBServiceResult::Response);
    CHECK(Octets(f.response, f.response + RESPONSE_SIZE) ==
          writeResponse(RETURN_CODE_MEMORY_ERROR, HOST_MEMORY_START + HOST_MEMORY_SIZE));

    // 010100h is 0100h cut to 16 bit
    const uint32_t above = 0x010000 | HOST_MEMORY_START;
    f.host.memory[0] = UNWRITTEN;
    request = writeRequest(2, above, data);
    REQUIRE(f.request(APCI_MEMORY_EXT_WRITE_PDU, request.data(), lengthOf(request.size())) ==
            SystemBServiceResult::Response);
    CHECK(Octets(f.response, f.response + RESPONSE_SIZE) == writeResponse(RETURN_CODE_VOID, above));
    CHECK(f.host.memory[0] == UNWRITTEN);
}

// A request without the number or the address is ignored (the PDU has 6 octets from the TPCI octet on, Figure 69)
TEST_CASE("SystemBServices A_MemoryExtended_Write that is too short", "[systemb][services][ext][memory]")
{
    MemoryFixture f;

    const Octets request = writeRequest(0, READ_WRITE_START, {});
    for (size_t size = 1; size < request.size(); size++)
    {
        INFO("size " << size);
        CHECK(f.request(APCI_MEMORY_EXT_WRITE_PDU, request.data(), lengthOf(size)) == SystemBServiceResult::NoResponse);
    }
    CHECK(f.memoryHost.accessCalls == 0);
}
