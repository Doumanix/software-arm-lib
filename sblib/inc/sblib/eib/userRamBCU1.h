/*
 * userRam.h
 *
 *  Created on: 18.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USERRAM_BCU1_H_
#define SBLIB_KNX_USERRAM_BCU1_H_

#include <cstdint>
#include "sblib/eib/userRam.h"
#include "sblib/ram_function.h"

/**
 * The BCU 1 user RAM
 * @details Can be accessed by name, like userRam.status() and as an array, like
 *          userRam[addr]. Please note that a possible  @ref startAddress is subtracted.
 *
 * @note see KNX Spec. 2.1 - BCU 1 (256 bytes) : 9/4/1 3.1.10.2 p.11ff
 */
class UserRamBCU1 : public UserRam
{
public:
    explicit UserRamBCU1() : UserRamBCU1(0, 0x100) {}


    static constexpr uint32_t _user2Offset = 0xC8; ///\todo properties still need this to be public

protected:
    UserRamBCU1(const uint32_t start, const uint32_t size)
        : UserRam(start, size) {}

    /**
     * @brief Called by the bus interrupt through UserRam::readBlock(): in RAM on the RP2350 (SBLIB_RAM_FUNCTION)
     */
    [[nodiscard]] SBLIB_RAM_FUNCTION uint32_t statusOffset() const override { return _statusOffset; }

    /**
     * BCU 1 system status (address 0x60). See enum @ref BcuStatus
     */
    static constexpr uint32_t _statusOffset = 0x60; //!< KNX 3/5/1 4.26.3.2, 9/4/1 3.1.10.2.1.2; @ref isStatusAddress
};

#endif /* SBLIB_KNX_USERRAM_BCU1_H_ */
