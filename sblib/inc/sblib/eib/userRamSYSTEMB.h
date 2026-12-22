/*
 * userRam.h
 *
 *  Created on: 18.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USERRAM_SYSTEMB_H_
#define SBLIB_KNX_USERRAM_SYSTEMB_H_

#include <cstdint>
#include "sblib/eib/userRamMASK0701.h"

/**
 * The SYSTEM B user RAM
 */
class UserRamSYSTEMB : public UserRamMASK0701
{
public:
    static constexpr uint32_t USER_RAM_START = 0x5FC; //!< start address of the user RAM
    static constexpr uint32_t USER_RAM_SIZE = 0x304;  //!< size of the user RAM

    explicit UserRamSYSTEMB() : UserRamSYSTEMB(USER_RAM_START, USER_RAM_SIZE) {}

protected:
    UserRamSYSTEMB(const uint32_t start, const uint32_t size)
        : UserRamMASK0701(start, size) {}
};

#endif /* SBLIB_KNX_USERRAM_SYSTEMB_H_ */
