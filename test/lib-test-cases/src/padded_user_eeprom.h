/*
 * BCU1 user EEPROM with a RAM mirror larger than the user EEPROM, for the table boundary tests
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_PADDED_USER_EEPROM_H_
#define TEST_SBLIB_PADDED_USER_EEPROM_H_

#include <sblib/eib/userEepromBCU1.h>
#include <sblib/eib/userEepromBackend.h>
#include <cstring>

/**
 * RAM mirror with padding behind the user EEPROM, never persisted.
 *
 * @details A pointer read past the end of the user EEPROM stays inside the allocation and reads zeros, so the tests
 *          can observe it without undefined behavior.
 */
class PaddedMirror final : public UserEepromBackend
{
public:
    /**
     * @param size       Size of the user EEPROM in bytes
     * @param mirrorSize Size of the allocated mirror in bytes, at least @p size
     */
    PaddedMirror(const uint32_t size, const uint32_t mirrorSize) : UserEepromBackend(size, new uint8_t[mirrorSize]()) {}

    void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
    {
        memcpy(buffer, mirror() + offset, length);
    }

    bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
    {
        if (memcmp(mirror() + offset, buffer, length) == 0)
        {
            return false;
        }
        memcpy(mirror() + offset, buffer, length);
        return true;
    }

    bool flush() override { return true; }
    void reload() override {}
};

/** BCU1 user EEPROM (256 bytes at 0x100) on a @ref PaddedMirror of @p mirrorSize bytes. */
class PaddedEepromBCU1 final : public UserEepromBCU1
{
public:
    explicit PaddedEepromBCU1(const uint32_t mirrorSize) :
        UserEepromBCU1(0x100, 256, new PaddedMirror(256, mirrorSize))
    {}
};

#endif /* TEST_SBLIB_PADDED_USER_EEPROM_H_ */
