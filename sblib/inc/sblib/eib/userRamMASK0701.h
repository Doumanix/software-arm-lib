/*
 * userRam.h
 *
 *  Created on: 18.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USERRAM_MASK0701_H_
#define SBLIB_KNX_USERRAM_MASK0701_H_

#include <cstdint>
#include <sblib/eib/userRamBCU2.h>

/**
 * The mask version 0x0701 user RAM
 */
class UserRamMASK0701 : public UserRamBCU2
{
public:
    explicit UserRamMASK0701() : UserRamMASK0701(0x5FC, 0x304) {}

protected:
    UserRamMASK0701(const uint32_t start, const uint32_t size)
        : UserRamBCU2(start, size) {}
};

#endif /* SBLIB_KNX_USERRAM_MASK0701_H_ */
