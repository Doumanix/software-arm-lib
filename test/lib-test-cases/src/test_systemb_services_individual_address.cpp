/*
 * Tests of A_IndividualAddress_Read and A_IndividualAddress_Write (KNX 03_03_07 v02.01.01 3.2.3 Figures 10 and 11,
 * 3.2.2 Figure 9) at SystemBServices::processBroadcast(). Only a device in programming mode serves them (3.2.3: "only
 * if the device is in programming mode", 3.2.2: "shall ignore the A_IndividualAddress_Write.ind primitive if the device
 * is not in programming mode"); the programming mode comes from the host. Runs in the host test of the core without
 * the BCU.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_transport_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBTransportFixture;

namespace
{
    // the APDU buffer: the TPCI octet and SBLIB_MAX_APDU_LENGTH octets behind it
    constexpr uint16_t APDU_SIZE = 1 + SBLIB_MAX_APDU_LENGTH;

    /** The services of the core with the host of the test and a response buffer */
    struct IndividualAddressFixture
    {
        TransportFixture core;
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// The broadcast request @p apdu, its length counts the octets behind the TPCI octet
        SystemBServiceResult request(const ApciCommand apciCmd, const Frame& apdu)
        {
            return core.services.processBroadcast(apciCmd, apdu.data(), static_cast<uint8_t>(apdu.size() - 1),
                                                  response, responseLength);
        }

        /// @return the response APDU
        Frame responseApdu() const { return Frame(response, response + 1 + responseLength); }
    };
} // namespace

TEST_CASE("SystemBServices A_IndividualAddress_Read", "[systemb][services][individual-address]")
{
    IndividualAddressFixture f;

    SECTION("in programming mode: the response")
    {
        f.core.host.programming = true;
        REQUIRE(f.request(APCI_INDIVIDUAL_ADDRESS_READ_PDU, individualAddressReadApdu()) ==
                SystemBServiceResult::Response);
        REQUIRE(f.responseApdu() == individualAddressResponseApdu());
    }

    SECTION("not in programming mode: no response")
    {
        REQUIRE(f.request(APCI_INDIVIDUAL_ADDRESS_READ_PDU, individualAddressReadApdu()) ==
                SystemBServiceResult::NoResponse);
    }

    SECTION("without the APCI octet behind the TPCI octet: no response")
    {
        f.core.host.programming = true;
        Frame apdu = individualAddressReadApdu();
        apdu.pop_back();
        REQUIRE(f.request(APCI_INDIVIDUAL_ADDRESS_READ_PDU, apdu) == SystemBServiceResult::NoResponse);
    }
}

TEST_CASE("SystemBServices A_IndividualAddress_Write", "[systemb][services][individual-address]")
{
    IndividualAddressFixture f;

    SECTION("in programming mode: the host gets the new address, no response")
    {
        f.core.host.programming = true;
        REQUIRE(f.request(APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, individualAddressWriteApdu()) ==
                SystemBServiceResult::NoResponse);
        REQUIRE(f.core.host.ownAddress == WRITTEN_ADDRESS);
        REQUIRE(f.core.host.addressWrites == 1);
    }

    SECTION("not in programming mode: the address stays")
    {
        f.request(APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, individualAddressWriteApdu());
        REQUIRE(f.core.host.addressWrites == 0);
    }

    SECTION("too short for the new address: the address stays")
    {
        f.core.host.programming = true;
        Frame apdu = individualAddressWriteApdu();
        apdu.pop_back();
        f.request(APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, apdu);
        REQUIRE(f.core.host.addressWrites == 0);
    }
}
