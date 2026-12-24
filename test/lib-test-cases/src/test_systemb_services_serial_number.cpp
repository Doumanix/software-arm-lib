/*
 * Tests of A_IndividualAddressSerialNumber_Read and A_IndividualAddressSerialNumber_Write (KNX 03_03_07 v02.01.01
 * 3.2.4 Figures 12 and 13, 3.2.5 Figure 14) at SystemBServices::processBroadcast(). Only the device with the serial
 * number of the request serves it (3.2.4: "if the KNX Serial Number received is equal to the KNX Serial Number of the
 * device"), the serial number is PID_SERIAL_NUMBER of the device object. Before it serves a request the core asks the
 * host whether the link is idle (SystemBHost::linkIdle()). Runs in the host test of the core without the BCU.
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
    // the octets of the write without the 4 reserved ones and without the low octet of the new address (Figure 14)
    constexpr uint8_t RESERVED_OCTETS = 4;
    // A_NetworkParameter_Read: T_Data_Broadcast with the APCI 1111011010b (03_03_07 Table 1), its parameters are
    // not needed for the test
    constexpr uint8_t NETWORK_PARAMETER_READ_APCI_HIGH = 0x03;
    constexpr uint8_t NETWORK_PARAMETER_READ_APCI_LOW = 0xDA;

    /** The services of the core with the host of the test and a response buffer */
    struct SerialNumberFixture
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

TEST_CASE("SystemBServices A_IndividualAddressSerialNumber_Read", "[systemb][services][serial-number]")
{
    SerialNumberFixture f;

    SECTION("the own serial number: the response with the serial number")
    {
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU, serialNumberReadApdu(OWN_SERIAL_NUMBER)) ==
                SystemBServiceResult::Response);
        REQUIRE(f.responseApdu() == serialNumberResponseApdu());
        REQUIRE(f.core.host.linkQuestions == 1);
    }

    SECTION("another serial number: no response, the host is not asked")
    {
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU, serialNumberReadApdu(OTHER_SERIAL_NUMBER)) ==
                SystemBServiceResult::NoResponse);
        REQUIRE(f.core.host.linkQuestions == 0);
    }

    SECTION("the link of the host is not idle: no response")
    {
        f.core.host.idle = false;
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU, serialNumberReadApdu(OWN_SERIAL_NUMBER)) ==
                SystemBServiceResult::NoResponse);
        REQUIRE(f.core.host.linkQuestions == 1);
    }

    SECTION("too short for the serial number: no response")
    {
        Frame apdu = serialNumberReadApdu(OWN_SERIAL_NUMBER);
        apdu.pop_back();
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU, apdu) == SystemBServiceResult::NoResponse);
    }
}

TEST_CASE("SystemBServices A_IndividualAddressSerialNumber_Write", "[systemb][services][serial-number]")
{
    SerialNumberFixture f;

    SECTION("the own serial number: the host gets the new address, no response")
    {
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, serialNumberWriteApdu(OWN_SERIAL_NUMBER)) ==
                SystemBServiceResult::NoResponse);
        REQUIRE(f.core.host.ownAddress == NEW_ADDRESS);
        REQUIRE(f.core.host.addressWrites == 1);
    }

    SECTION("another serial number: the address stays")
    {
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, serialNumberWriteApdu(OTHER_SERIAL_NUMBER)) ==
                SystemBServiceResult::NoResponse);
        REQUIRE(f.core.host.addressWrites == 0);
        REQUIRE(f.core.host.linkQuestions == 0);
    }

    SECTION("the link of the host is not idle: the address stays")
    {
        f.core.host.idle = false;
        REQUIRE(f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, serialNumberWriteApdu(OWN_SERIAL_NUMBER)) ==
                SystemBServiceResult::NoResponse);
        REQUIRE(f.core.host.addressWrites == 0);
        REQUIRE(f.core.host.linkQuestions == 1);
    }

    SECTION("without the reserved octets: the host gets the new address")
    {
        Frame apdu = serialNumberWriteApdu(OWN_SERIAL_NUMBER);
        apdu.resize(apdu.size() - RESERVED_OCTETS);
        f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, apdu);
        REQUIRE(f.core.host.ownAddress == NEW_ADDRESS);
    }

    SECTION("too short for the new address: the address stays")
    {
        Frame apdu = serialNumberWriteApdu(OWN_SERIAL_NUMBER);
        apdu.resize(apdu.size() - RESERVED_OCTETS - 1);
        f.request(APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, apdu);
        REQUIRE(f.core.host.addressWrites == 0);
    }
}

TEST_CASE("SystemBServices leaves other broadcasts to the caller", "[systemb][services][serial-number]")
{
    // A_NetworkParameter_Read (03_03_07 3.2.6) is not a service of the core
    SerialNumberFixture f;
    const Frame networkParameterRead = {NETWORK_PARAMETER_READ_APCI_HIGH, NETWORK_PARAMETER_READ_APCI_LOW};
    REQUIRE(f.request(APCI_NETWORKPARAMETER_READ_PDU, networkParameterRead) == SystemBServiceResult::NotHandled);
}
