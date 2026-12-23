/*
 * Tests of SystemBServices with requests that are too short for their address, index or number octets: the services
 * ignore them before they read these octets. test_systemb_services.cpp has these cases for A_Memory_Read, A_Restart
 * Master Reset, A_Key_Write, A_PropertyValue_Read and A_PropertyDescription_Read.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <algorithm>
#include <cstdint>
#include <iterator>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

// KNX 03_03_07 3.5.4 Figure 76: A_Memory_Write (0280h | number) holds the address high and low in front of the data.
// Without the address low it is ignored, also in verify mode, and nothing is written.
TEST_CASE("SystemBServices ignores an A_Memory_Write without the address low", "[systemb][services]")
{
    ServicesFixture core;
    core.setVerifyMode();
    const uint8_t write[] = {0x02, 0x81, 0x01};
    CHECK(core.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::NoResponse);
    const bool unwritten = std::all_of(std::begin(core.host.memory), std::end(core.host.memory),
                                       [](const uint8_t octet) { return octet == 0; });
    CHECK(unwritten);
}

// KNX 03_03_07 3.4.4.2 Figure 48: A_PropertyValue_Write (03D7h) holds the object index, the property id, nr_of_elem
// with the start index high and the start index low in front of the value. Without the start index low it is ignored.
TEST_CASE("SystemBServices ignores an A_PropertyValue_Write without the start index low", "[systemb][services]")
{
    ServicesFixture core;
    const uint8_t write[] = {0x03, 0xD7, 0x00, 0x36, 0x10};
    CHECK(core.request(APCI_PROPERTY_VALUE_WRITE_PDU, write, lengthOf(sizeof(write))) ==
          SystemBServiceResult::NoResponse);
}
