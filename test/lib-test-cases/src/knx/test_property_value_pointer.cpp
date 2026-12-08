/*
 * Tests of PropertyDef::valuePointer() with a user EEPROM with and without the RAM mirror
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "probe_backend.h"
#include "../fatal_error_throws.h"
#include <iap_emu.h>
#include <sblib/eib/mask0701.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
TEST_CASE("Property values have no pointer into a user EEPROM without the RAM mirror", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    MASK0701 bcu(new ProbeBackend(UserEepromMASK0701::SIZE));
    constexpr auto TEST_PROPERTY = static_cast<PropertyID>(0xF0); // not in the property tables
    constexpr uint16_t EEPROM_OFFSET = 0x10;          //!< a byte of the user EEPROM
    constexpr uint16_t LOAD_STATE_FIELD = 0x370;      //!< the field of the load states (userEepromBCU2.h)
    constexpr uint16_t CONSTANT_VALUE = 0x1234;
    const PropertyDef eepromValue = {TEST_PROPERTY, PDT_GENERIC_02 | PC_POINTER, PPT_USER_EEPROM + EEPROM_OFFSET};
    const PropertyDef eepromField = {TEST_PROPERTY, PDT_GENERIC_02 | PC_POINTER,
                                     PPT_USER_EEPROM_FIELD + LOAD_STATE_FIELD};
    const PropertyDef constantValue = {TEST_PROPERTY, PDT_GENERIC_02, CONSTANT_VALUE};

    CHECK_THROWS(eepromValue.valuePointer(&bcu));
    CHECK_THROWS(eepromField.valuePointer(&bcu));
    CHECK_NOTHROW(constantValue.valuePointer(&bcu));

    MASK0701 mirrorBcu;
    CHECK(eepromValue.valuePointer(&mirrorBcu) == mirrorBcu.userEeprom->userEepromData + EEPROM_OFFSET);
}
#endif
