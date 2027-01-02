/*
 * Tests of SystemBServices: the data property services on a property of the data type PDT_FUNCTION or PDT_CONTROL.
 * A_PropertyExtValue_Read, _WriteCon and _WriteUnCon (KNX 03_03_07 v02.01.01 3.4.5, 08_TSSJ v1.11 4.1.11, 4.2.13,
 * 4.3.12) and the description (3.4.8.3). The old services on such a property are in
 * test_systemb_services_function_property.cpp. Built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    constexpr uint8_t FUNCTION_PROPERTY_INDEX = 3; //!< PID_FUNCTION_TEST in USER_PROPERTIES
    constexpr uint8_t CONTROL_PROPERTY_INDEX = 4;  //!< PID_READ_ONLY_CONTROL in USER_PROPERTIES
    constexpr uint8_t TYPE_FUNCTION = 0x3E;        //!< PDT_FUNCTION (KNX 03_07_03 v01.04.01 4)
    constexpr uint8_t TYPE_CONTROL = 0x00;         //!< PDT_CONTROL
    constexpr uint8_t USER_OBJECT_INDEX = FIRST_USER_OBJECT;
} // namespace

// TSSJ 4.1.11: A_PropertyExtValue_Read of PID_MODE_FUNCTION (0033h, a function property) is E_DATA_TYPE_CONFLICT (FEh)
// without data and with nr_of_elem 0; the function is not called
TEST_CASE("SystemBServices A_PropertyExtValue_Read of a function property", "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x11, 0x00, 0x10, 0x33, 0x01, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);

    CHECK(f.modeHandler.reads == 0);
    CHECK(f.modeHandler.calls == 0);
}

// TSSJ 4.2.13: A_PropertyExtValue_WriteCon to PID_MODE_FUNCTION is E_DATA_TYPE_CONFLICT (FEh), also though the property
// is not write enabled, and the function is not called
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to a function property", "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x11, 0x00, 0x10, 0x33, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.modeHandler.writes == 0);
    CHECK(f.modeHandler.calls == 0);
}

// TSSJ 4.3.12: A_PropertyExtValue_WriteUnCon to PID_MODE_FUNCTION is not answered, and the mode stays off (the state
// read answers off)
TEST_CASE("SystemBServices A_PropertyExtValue_WriteUnCon to a function property", "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xD0, 0x00, 0x11, 0x00, 0x10, 0x33, 0x01, 0x00, 0x01, 0x00, 0x00, 0x01};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write, lengthOf(sizeof(write))) ==
          SystemBServiceResult::NoResponse);

    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, MODE_OFF};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);
    CHECK(f.modeHandler.writes == 0);
}

// 3.4.8.3: A_PropertyExtDescription_Read of a function and of a PDT_CONTROL property has max_nr_of_elem 1, whatever
// the handler reports (5); the write level 0 as the property is not write enabled
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a function and a control property",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t readFunction[] = {0x01, 0xD2, 0xC3, 0x51, 0x00, 0x10, PID_FUNCTION_TEST, 0x00, 0x00};
    const uint8_t function[] = {0x01, 0xD3, 0xC3, 0x51, 0x00, 0x10, PID_FUNCTION_TEST, 0x00,
                                FUNCTION_PROPERTY_INDEX, 0x00, 0x00, 0x00, 0x00, TYPE_FUNCTION, 0x00, 0x01,
                                ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readFunction, function);

    const uint8_t readControl[] = {0x01, 0xD2, 0xC3, 0x51, 0x00, 0x10, PID_READ_ONLY_CONTROL, 0x00, 0x00};
    const uint8_t control[] = {0x01, 0xD3, 0xC3, 0x51, 0x00, 0x10, PID_READ_ONLY_CONTROL, 0x00,
                               CONTROL_PROPERTY_INDEX, 0x00, 0x00, 0x00, 0x00, TYPE_CONTROL, 0x00, 0x01,
                               ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readControl, control);
}
