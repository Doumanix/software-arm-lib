/*
 * Tests of A_UserMemory_Read and A_UserMemory_Write (KNX 03_03_07 v02.01.01 3.5.6.2 and 3.5.6.3, Figures 79 to 81) at
 * SystemBServices. The user memory is the allocation range of the store (SystemBServices, services.h), here
 * 1200h..12FFh with the address extension 0: the store holds octets in front of it (its head) and behind it, so only
 * the bounds of the user memory reject them. Table 1 (p. 9) allows the services only with T_Data_Connected.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/knx_tpdu.h>
#include <sblib/eib/systemb/services.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    // The TPCI octet of T_Data_Connected with the sequence number 0 and of T_Data_Individual (KNX 03_03_04
    // Figure 3), each with the upper 2 bits of the APCI 10110000xxb (Table 1)
    constexpr uint8_t TPCI_CONNECTED = 0x42;
    constexpr uint8_t TPCI_INDIVIDUAL = 0x02;
    constexpr uint8_t READ_APCI_LOW = 0xC0;
    constexpr uint8_t WRITE_APCI_LOW = 0xC2;
    constexpr uint8_t RESPONSE_APCI_HIGH = 0x02;
    constexpr uint8_t RESPONSE_APCI_LOW = 0xC1;

    // The octet behind the APCI: the address extension in bit 7..4, the number in bit 3..0 (Figure 79)
    constexpr uint8_t EXTENSION_Pos = 4;
    constexpr uint8_t NUMBER_FIELD_MAX = 0x0F;
    constexpr uint8_t BITS_PER_OCTET = 8;
    /// 3.5.6.2 Error handling: a number above Maximum APDU Length - 4 is illegal, and the number has 4 bit
    constexpr uint8_t APDU_LENGTH_WITHOUT_DATA = 4;
    constexpr uint8_t MAX_NUMBER =
            std::min<uint32_t>(SBLIB_MAX_APDU_LENGTH - APDU_LENGTH_WITHOUT_DATA, NUMBER_FIELD_MAX);

    constexpr uint16_t FIRST = ALLOCATION_START;  //!< first address of the user memory
    constexpr uint16_t LAST = ALLOCATION_END - 1; //!< last address of the user memory

    /** A user memory request (T_Data_Connected) of @p number octets at @p address with the data @p data */
    std::vector<uint8_t> request(const uint8_t apciLow, const uint8_t extension, const uint8_t number,
                                 const uint16_t address, const std::vector<uint8_t>& data = {})
    {
        std::vector<uint8_t> apdu = {TPCI_CONNECTED, apciLow,
                                     static_cast<uint8_t>((extension << EXTENSION_Pos) | number),
                                     static_cast<uint8_t>(address >> BITS_PER_OCTET), static_cast<uint8_t>(address)};
        apdu.insert(apdu.end(), data.begin(), data.end());
        return apdu;
    }

    /** The A_UserMemory_Response at @p address with the data @p data, their size is the number */
    std::vector<uint8_t> response(const uint8_t extension, const uint16_t address, const std::vector<uint8_t>& data)
    {
        return request(RESPONSE_APCI_LOW, extension, static_cast<uint8_t>(data.size()), address, data);
    }

    /** Sends @p apdu to the services of @p core */
    SystemBServiceResult send(ServicesFixture& core, const ApciCommand apciCmd, const std::vector<uint8_t>& apdu)
    {
        return core.request(apciCmd, apdu.data(), lengthOf(apdu.size()));
    }

    /** Checks the response of @p core against @p expected, the first octet without the TPCI bits */
    void checkResponse(const ServicesFixture& core, std::vector<uint8_t> expected)
    {
        expected[APDU_APCI_HIGH_INDEX] = RESPONSE_APCI_HIGH;
        REQUIRE(core.responseLength == lengthOf(expected.size()));
        CHECK(memcmp(core.response, expected.data(), expected.size()) == 0);
    }

    /** A_UserMemory_Read that is answered by an A_UserMemory_Response (3.5.6.2) */
    void checkRead(ServicesFixture& core, const uint8_t extension, const uint8_t number, const uint16_t address,
                   const std::vector<uint8_t>& data)
    {
        REQUIRE(send(core, APCI_USER_MEMORY_READ_PDU, request(READ_APCI_LOW, extension, number, address)) ==
                SystemBServiceResult::Response);
        checkResponse(core, response(extension, address, data));
    }

    /** The octets 01h, 02h, ... of the store from @p address, written through its public interface */
    std::vector<uint8_t> fillStore(ServicesFixture& core, const uint16_t address, const uint8_t count)
    {
        std::vector<uint8_t> data(count);
        for (uint8_t octet = 0; octet < count; octet++)
        {
            data[octet] = static_cast<uint8_t>(octet + 1);
        }
        REQUIRE(core.store.write(address, data.data(), count));
        return data;
    }

    /** The octet of the store at @p address, read through its public interface */
    uint8_t storedOctet(const ServicesFixture& core, const uint16_t address)
    {
        uint8_t octet = 0;
        REQUIRE(core.store.read(address, &octet, 1));
        return octet;
    }

    /** A_UserMemory_Write in verify mode that is answered with the number 0 (3.5.6.3 Error handling) */
    void checkWriteRejected(ServicesFixture& core, const uint8_t extension, const uint16_t address,
                            const std::vector<uint8_t>& data)
    {
        const auto number = static_cast<uint8_t>(data.size());
        REQUIRE(send(core, APCI_USER_MEMORY_WRITE_PDU, request(WRITE_APCI_LOW, extension, number, address, data)) ==
                SystemBServiceResult::Response);
        checkResponse(core, response(extension, address, {}));
    }
} // namespace

// 3.5.6.2: the octets from the start address; the first and the last address of the user memory are readable, the
// address in front and behind it and a part outside of it are answered with the number 0 (Error handling)
TEST_CASE("SystemBServices A_UserMemory_Read at the bounds of the user memory", "[systemb][services][user-data]")
{
    ServicesFixture core;
    const std::vector<uint8_t> first = fillStore(core, FIRST, 2);
    const std::vector<uint8_t> last = fillStore(core, LAST, 1);

    checkRead(core, 0, 2, FIRST, first);
    checkRead(core, 0, 1, LAST, last);
    checkRead(core, 0, 1, LAST + 1, {});
    checkRead(core, 0, 1, FIRST - 1, {});
    checkRead(core, 0, 2, LAST, {});
}

// 3.5.6.2: between 1 and 15 octets; the number 0 and a number above Maximum APDU Length - 4 are illegal, the
// response has the number 0
TEST_CASE("SystemBServices A_UserMemory_Read number 0 and the largest number", "[systemb][services][user-data]")
{
    ServicesFixture core;
    const std::vector<uint8_t> data = fillStore(core, FIRST, MAX_NUMBER);

    checkRead(core, 0, MAX_NUMBER, FIRST, data);
    checkRead(core, 0, 0, FIRST, {});
    if (MAX_NUMBER < NUMBER_FIELD_MAX)
    {
        checkRead(core, 0, MAX_NUMBER + 1, FIRST, {});
    }
}

// 3.5.6.2: the 20 bit address of the address extension and the address; 1FFFFh + 2 and F_FFFFh + 2 are no user
// memory, also without an overflow of the 16 bit address in the response
TEST_CASE("SystemBServices A_UserMemory_Read with an address extension", "[systemb][services][user-data]")
{
    ServicesFixture core;
    static_cast<void>(fillStore(core, FIRST, 1));

    checkRead(core, 1, 1, FIRST, {});
    checkRead(core, NUMBER_FIELD_MAX, 2, 0xFFFF, {});
}

// 3.5.6.3: without verify mode there is no response; with it the data are read back after the write
TEST_CASE("SystemBServices A_UserMemory_Write", "[systemb][services][user-data]")
{
    ServicesFixture core;
    const std::vector<uint8_t> data = {0xA5, 0x5A};

    SECTION("without verify")
    {
        CHECK(send(core, APCI_USER_MEMORY_WRITE_PDU, request(WRITE_APCI_LOW, 0, 2, LAST - 1, data)) ==
              SystemBServiceResult::NoResponse);
        checkRead(core, 0, 2, LAST - 1, data);
    }

    SECTION("with verify")
    {
        core.setVerifyMode();
        REQUIRE(send(core, APCI_USER_MEMORY_WRITE_PDU, request(WRITE_APCI_LOW, 0, 2, FIRST, data)) ==
                SystemBServiceResult::Response);
        checkResponse(core, response(0, FIRST, data));
    }

    SECTION("the largest number")
    {
        core.setVerifyMode();
        const std::vector<uint8_t> largest(MAX_NUMBER, 0x3C);
        REQUIRE(send(core, APCI_USER_MEMORY_WRITE_PDU, request(WRITE_APCI_LOW, 0, MAX_NUMBER, FIRST, largest)) ==
                SystemBServiceResult::Response);
        checkResponse(core, response(0, FIRST, largest));
    }
}

// 3.5.6.3 Error handling: a write outside of the user memory or partly outside of it fails completely, with verify
// mode the number is 0. In front of the user memory is the head of the store (load states, MCBs, keys), behind it the
// rest of the store: both stay unchanged. The number 0 writes nothing.
TEST_CASE("SystemBServices A_UserMemory_Write outside of the user memory", "[systemb][services][user-data]")
{
    ServicesFixture core;
    core.setVerifyMode();
    const std::vector<uint8_t> data = {0xA5, 0x5A};

    SECTION("behind the user memory")
    {
        const std::vector<uint8_t> last = fillStore(core, LAST, 2); // the last octet and the one behind it
        checkWriteRejected(core, 0, LAST + 1, {0xA5});
        checkWriteRejected(core, 0, LAST, data);
        CHECK(storedOctet(core, LAST) == last.front());
        CHECK(storedOctet(core, LAST + 1) == last.back());
    }

    SECTION("in front of the user memory, in the head of the store")
    {
        const std::vector<uint8_t> head = fillStore(core, FIRST - 1, 2); // the last octet of the head and the first
        checkWriteRejected(core, 0, FIRST - 1, {0xA5});
        checkWriteRejected(core, 0, FIRST - 1, data);
        CHECK(storedOctet(core, FIRST - 1) == head.front());
        CHECK(storedOctet(core, FIRST) == head.back());
    }

    SECTION("with an address extension and with the number 0")
    {
        checkWriteRejected(core, NUMBER_FIELD_MAX, 0xFFFF, data);
        checkWriteRejected(core, 0, FIRST, {});
    }
}

// 3.5.6.3 Error handling: a number that doesn't match the data and a number above Maximum APDU Length - 4 are
// ignored, also in verify mode
TEST_CASE("SystemBServices ignores an A_UserMemory_Write with an illegal number", "[systemb][services][user-data]")
{
    ServicesFixture core;
    core.setVerifyMode();
    CHECK(send(core, APCI_USER_MEMORY_WRITE_PDU, request(WRITE_APCI_LOW, 0, 3, FIRST, {0xA5, 0x5A})) ==
          SystemBServiceResult::NoResponse);
    if (MAX_NUMBER < NUMBER_FIELD_MAX)
    {
        const std::vector<uint8_t> tooMany(MAX_NUMBER + 1, 0x3C);
        CHECK(send(core, APCI_USER_MEMORY_WRITE_PDU, request(WRITE_APCI_LOW, 0, MAX_NUMBER + 1, FIRST, tooMany)) ==
              SystemBServiceResult::NoResponse);
    }
    checkRead(core, 0, 1, FIRST, {0x00}); // nothing written
}

// Table 1: only T_Data_Connected, a T_Data_Individual is ignored
TEST_CASE("SystemBServices ignores a connectionless A_UserMemory_Read and _Write", "[systemb][services][user-data]")
{
    ServicesFixture core;
    core.setVerifyMode();
    std::vector<uint8_t> read = request(READ_APCI_LOW, 0, 1, FIRST);
    read[APDU_TPCI_INDEX] = TPCI_INDIVIDUAL;
    CHECK(send(core, APCI_USER_MEMORY_READ_PDU, read) == SystemBServiceResult::NoResponse);

    std::vector<uint8_t> write = request(WRITE_APCI_LOW, 0, 1, FIRST, {0xA5});
    write[APDU_TPCI_INDEX] = TPCI_INDIVIDUAL;
    CHECK(send(core, APCI_USER_MEMORY_WRITE_PDU, write) == SystemBServiceResult::NoResponse);
    checkRead(core, 0, 1, FIRST, {0x00}); // nothing written
}

// Figures 79 and 81: a request without the address low is ignored, before the address is read
TEST_CASE("SystemBServices ignores an A_UserMemory_Read and _Write without the address low",
          "[systemb][services][user-data]")
{
    ServicesFixture core;
    core.setVerifyMode();
    std::vector<uint8_t> read = request(READ_APCI_LOW, 0, 1, FIRST);
    read.pop_back();
    CHECK(send(core, APCI_USER_MEMORY_READ_PDU, read) == SystemBServiceResult::NoResponse);

    std::vector<uint8_t> write = request(WRITE_APCI_LOW, 0, 0, FIRST);
    write.pop_back();
    CHECK(send(core, APCI_USER_MEMORY_WRITE_PDU, write) == SystemBServiceResult::NoResponse);
}
