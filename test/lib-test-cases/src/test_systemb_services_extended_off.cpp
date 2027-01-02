/*
 * Tests of SystemBServices without the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES: the core does not serve the
 * extended property services (KNX 03_03_07 v02.01.01 3.4.5), so the caller processes them. The cases with the option
 * are in test_systemb_services_extended_read.cpp, ..._write.cpp and ..._description.cpp.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

// 03_03_07 v02.01.01 2.2: an Application Layer service that is not supported is ignored; the core answers
// NotHandled, as it does for any APCI it does not know
TEST_CASE("SystemBServices does not handle the extended property services without the option",
          "[systemb][services][ext]")
{
    ServicesFixture core;
    const ApciCommand services[] = {APCI_PROPERTY_EXT_VALUE_READ_PDU, APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU,
                                    APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU,
                                    APCI_MEMORY_EXT_READ_PDU, APCI_MEMORY_EXT_WRITE_PDU,
                                    APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU,
                                    APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU};

    const uint8_t request[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x01, 0x00, 0x01, 0x01};
    for (const ApciCommand service : services)
    {
        INFO("APCI " << static_cast<int>(service));
        CHECK(core.request(service, request, lengthOf(sizeof(request))) == SystemBServiceResult::NotHandled);
    }
}
