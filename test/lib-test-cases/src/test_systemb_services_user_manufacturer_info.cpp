/*
 * Tests of A_UserManufacturerInfo_Read (KNX 03_03_07 v02.01.01 3.5.6.5 Figures 84 and 85) at SystemBServices: the
 * response holds the manufacturer identification in one octet and two manufacturer specific octets. Table 1 (p. 9)
 * allows the service only with T_Data_Connected.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    // The TPCI octet of T_Data_Connected with the sequence number 0 and of T_Data_Individual (KNX 03_03_04
    // Figure 3), each with the upper 2 bits of the APCI 1011000101b (Table 1)
    constexpr uint8_t TPCI_CONNECTED = 0x42;
    constexpr uint8_t TPCI_INDIVIDUAL = 0x02;
    constexpr uint8_t READ_APCI_LOW = 0xC5;
    constexpr uint8_t RESPONSE_APCI_HIGH = 0x02;
    constexpr uint8_t RESPONSE_APCI_LOW = 0xC6;

    constexpr uint16_t SPECIFIC_INFO = 0x1234; //!< the manufacturer specific octets of the host
    constexpr uint16_t MANUFACTURER_SELFBUS = 0x004C;
    constexpr uint16_t MANUFACTURER_ABOVE_255 = 0x0183;
    constexpr uint8_t BITS_PER_OCTET = 8;

    /** Stores the manufacturer code @p code in PID_MANUFACTURER_ID of the device object, the high octet first */
    void storeManufacturer(ServicesFixture& core, const uint16_t code)
    {
        const uint8_t octets[] = {static_cast<uint8_t>(code >> BITS_PER_OCTET), static_cast<uint8_t>(code)};
        REQUIRE(core.store.write(START + MANUFACTURER_ID_OFFSET, octets, sizeof(octets)));
    }
} // namespace

// Figure 85: manufacturer_id (here the Selfbus code 004Ch) and the two manufacturer specific octets of the host
TEST_CASE("SystemBServices A_UserManufacturerInfo_Read", "[systemb][services][user-data]")
{
    ServicesFixture core;
    storeManufacturer(core, MANUFACTURER_SELFBUS);
    core.host.specificInfo = SPECIFIC_INFO;
    const uint8_t read[] = {TPCI_CONNECTED, READ_APCI_LOW};

    REQUIRE(core.request(APCI_USER_MANUFACTURER_INFO_READ_PDU, read, lengthOf(sizeof(read))) ==
            SystemBServiceResult::Response);
    const uint8_t expected[] = {RESPONSE_APCI_HIGH, RESPONSE_APCI_LOW, 0x4C, 0x12, 0x34};
    REQUIRE(core.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(core.response, expected, sizeof(expected)) == 0);
}

// Table 1: the service is not allowed with T_Data_Individual, the request is ignored
TEST_CASE("SystemBServices ignores a connectionless A_UserManufacturerInfo_Read", "[systemb][services][user-data]")
{
    ServicesFixture core;
    storeManufacturer(core, MANUFACTURER_SELFBUS);
    const uint8_t read[] = {TPCI_INDIVIDUAL, READ_APCI_LOW};
    CHECK(core.request(APCI_USER_MANUFACTURER_INFO_READ_PDU, read, lengthOf(sizeof(read))) ==
          SystemBServiceResult::NoResponse);
}

// Interpretation of 3.5.6.5 Limitations: a manufacturer code above 255 doesn't fit into the one octet, the request is
// ignored instead of answered with a part of the code
TEST_CASE("SystemBServices A_UserManufacturerInfo_Read with a manufacturer code above 255",
          "[systemb][services][user-data][interpretation]")
{
    ServicesFixture core;
    storeManufacturer(core, MANUFACTURER_ABOVE_255);
    const uint8_t read[] = {TPCI_CONNECTED, READ_APCI_LOW};
    CHECK(core.request(APCI_USER_MANUFACTURER_INFO_READ_PDU, read, lengthOf(sizeof(read))) ==
          SystemBServiceResult::NoResponse);
}
