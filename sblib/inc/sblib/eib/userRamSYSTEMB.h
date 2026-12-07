/*
 * userRam.h
 *
 *  Created on: 18.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USERRAM_SYSTEMB_H_
#define SBLIB_KNX_USERRAM_SYSTEMB_H_

#include <cstdint>
#include <sblib/eib/userRamMASK0701.h>

/**
 * The SYSTEM B user RAM
 */
class UserRamSYSTEMB : public UserRamMASK0701
{
public:
    explicit UserRamSYSTEMB() : UserRamSYSTEMB(0x5FC, 0x304) {}

protected:
    UserRamSYSTEMB(const uint32_t start, const uint32_t size)
        : UserRamMASK0701(start, size) {}
};

#endif /* SBLIB_KNX_USERRAM_SYSTEMB_H_ */
