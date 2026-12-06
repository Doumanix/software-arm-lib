/*
 * userRam.h
 *
 *  Created on: 18.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USERRAM_BCU2_H_
#define SBLIB_KNX_USERRAM_BCU2_H_

#include <cstdint>
#include <sblib/eib/userRamBCU1.h>

/**
 * The BCU 2 user RAM
 */
class UserRamBCU2 : public UserRamBCU1
{
public:
    explicit UserRamBCU2() : UserRamBCU2(0, 0x100) {}

protected:
    UserRamBCU2(const uint32_t start, const uint32_t size)
        : UserRamBCU1(start, size) {}
};

#endif /* SBLIB_KNX_USERRAM_BCU2_H_ */
