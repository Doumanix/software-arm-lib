/*
 *  property_types.cpp - BCU 2 property types of EIB objects.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/utils.h>
#include <sblib/eib/property_types.h>
#include <sblib/eib/bcu_base.h>
#include <sblib/eib/bcu_default.h>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/userEepromBCU2.h>

#include <cstring>

#if defined(INCLUDE_SERIAL)
#   include <sblib/serial.h>
#endif

/**
 * PropertyDataType sizes in bytes
 */
const uint8_t propertySizes[] =
{
    1, 1, 1, 2, 2, 2, 3, 3, 4, 4,                                          // PDT_CONTROL -> PDT_UNSIGNED_LONG
    4, 8, 10, 3, 5, 8, 0,                                                  // PDT_FLOAT - >PDT_VARIABLE_LENGTH
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, // PDT_GENERIC_01 -> PDT_GENERIC_20
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                                          // PDT_RESERVED_0x25 -> PDT_RESERVED_0x2e
    0, 2, 6, 1, 1, 2, 1, 1,                                                // PDT_UTF_8 -> PDT_SCALING
    0, 0, 0, 0, 0,                                                         // PDT_RESERVED_0x37 -> PDT_RESERVED_0x3b
    0, 0, 0, 0                                                             // PDT_NE_VL -> PDT_ESCAPE
};

namespace
{
    uint8_t haltedRunState = 0; //!< Value of PID_RUN_STATE_CONTROL while the application object is not loaded
}


int PropertyDef::size() const
{
    extern const uint8_t propertySizes[];
    return propertySizes[control & PC_TYPE_MASK];
}

uint8_t* PropertyDef::valuePointer(BcuBase* bcu) const
{
    if (control & PC_POINTER)
    {
        const int offs = valAddr & PPT_OFFSET_MASK;

        switch (valAddr & PPT_MASK)
        {
            case PPT_USER_RAM:
                DB_PROPERTIES(serial.println("RAM"););
                return bcu->userRam->userRamData + offs; ///\todo check this was correct replaced or not
            case PPT_USER_RAM_SHADOW:
                DB_PROPERTIES(serial.println("RAM shadow"););
                if ((offs == UserRam::RunStateShadowIndex) && !static_cast<BCU2*>(bcu)->applicationLoaded())
                {
                    // Halted while the application object is not loaded (KNX 03_05_01 4.24.2.3.3 e). Nothing writes
                    // through this pointer: BCU 2, MASK0701 and MASK0705 have a read-only run state (minimum
                    // implementation, 4.24.2.1), SYSTEM B takes a write as run state event (4.24.2.3.2, 06 Profiles
                    // A.2.6) in PropertiesSYSTEMB::propertyValueWriteTelegram()
                    haltedRunState = 0;
                    return &haltedRunState;
                }
                return bcu->userRam->userRamData + bcu->userRam->size() + offs;
            case PPT_USER_EEPROM:
                DB_PROPERTIES(serial.println("EEPROM"););
                if (((BcuDefault*)bcu)->userEeprom->mirror() == nullptr)
                {
                    fatalError(); // no pointer into a user EEPROM without the RAM mirror
                }
                return ((BcuDefault*)bcu)->userEeprom->mirror() + offs;
            case PPT_USER_EEPROM_FIELD:
                DB_PROPERTIES(serial.println("EEPROM field"););
                if (((BcuDefault*)bcu)->userEeprom->mirror() == nullptr)
                {
                    fatalError(); // no pointer into a user EEPROM without the RAM mirror
                }
                return ((BcuDefault*)bcu)->userEeprom->mirror()
                       + static_cast<UserEepromBCU2*>(((BcuDefault*)bcu)->userEeprom)->fieldOffset(offs);
            default:
                fatalError(); // invalid property pointer type encountered
                break;
        }
    }

    return (uint8_t*) &valAddr;
}

Memory* PropertyDef::valueMemory(BcuBase* bcu) const
{
    Memory* memory = nullptr;

    if (control & PC_POINTER)
    {
        switch (valAddr & PPT_MASK)
        {
            case PPT_USER_RAM:
                memory = bcu->userRam;
                break;
            case PPT_USER_RAM_SHADOW:
                break; // no memory service reaches the shadow bytes, the value goes through valuePointer()
            case PPT_USER_EEPROM:
            case PPT_USER_EEPROM_FIELD:
                memory = ((BcuDefault*)bcu)->userEeprom;
                break;
            default:
                fatalError(); // invalid property pointer type encountered
                break;
        }
    }

    return memory;
}

uint32_t PropertyDef::valueAddress(BcuBase* bcu) const
{
    const Memory* memory = valueMemory(bcu);
    uint32_t address = 0;
    uint32_t offset = valAddr & PPT_OFFSET_MASK;

    if (memory)
    {
        if ((valAddr & PPT_MASK) == PPT_USER_EEPROM_FIELD)
        {
            offset = static_cast<UserEepromBCU2*>(((BcuDefault*)bcu)->userEeprom)->fieldOffset(offset);
        }

        address = memory->startAddr() + offset;
    }

    return address;
}

bool PropertyDef::readValue(BcuBase* bcu, const uint32_t offset, uint8_t* buffer, const uint32_t length) const
{
    const Memory* memory = valueMemory(bcu);
    if (memory)
    {
        return memory->read(valueAddress(bcu) + offset, buffer, length);
    }

    // a constant value stays in valAddr, a shadow byte behind the user RAM
    memcpy(buffer, valuePointer(bcu) + offset, length);
    return true;
}

bool PropertyDef::writeValue(BcuBase* bcu, const uint32_t offset, const uint8_t* buffer, const uint32_t length) const
{
    Memory* memory = valueMemory(bcu);
    if (memory)
    {
        return memory->write(valueAddress(bcu) + offset, buffer, length);
    }

    memcpy(valuePointer(bcu) + offset, buffer, length);
    return true;
}
