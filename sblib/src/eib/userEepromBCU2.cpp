/*
 *  userEepromBCU2.cpp - The BCU 2 user EEPROM.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/eib/userEepromBCU2.h>

bool UserEepromBCU2::setLoadState(const uint32_t objectIdx, const uint8_t value)
{
    if ((value != LOAD_STATE_LOADED) && (loadState(objectIdx) == LOAD_STATE_LOADED))
    {
        loadedLeft = true;
    }
    const bool written = setUInt8(startAddr() + fieldOffset(loadStateOffset) + objectIdx, value);
    if (objectIdx >= LOAD_STATE_COUNT)
    {
        return written;
    }
    const auto bit = static_cast<uint8_t>(1u << objectIdx);
    if (written)
    {
        errorsInRam &= static_cast<uint8_t>(~bit);
        return true;
    }
    if (value != LOAD_STATE_ERROR)
    {
        return false;
    }
    errorsInRam |= bit;
    return true;
}
