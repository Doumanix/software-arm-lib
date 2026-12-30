/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   group_filter_table.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_GROUP_FILTER_TABLE_H_
#define SBFWD_GROUP_FILTER_TABLE_H_

#include <cstdint>

/**
 * @brief The filter table of a coupler: one bit for each standard group address.
 *
 * @details A set bit means that the evaluation of the filter table for this group address is positive
 *          (KNX 03_03_03 v02.01.01 2.4.2.4.5.2.2 Figure 5, p. 18). The table holds every group address of the 16 bit
 *          range on its own. How the table is loaded (load state, properties of the router object) is not part of
 *          this class.
 *          sbfwd is meant for the RP2350: the table alone needs 8 KiB, all the RAM of the LPC1115.
 */
class GroupFilterTable
{
public:
    /** Number of standard group addresses: 16 bit */
    static constexpr uint32_t GROUP_ADDRESS_COUNT = 0x10000;

    /** Number of group addresses in one octet of the table */
    static constexpr uint8_t ADDRESSES_PER_OCTET = 8;

    /** Size of the table in octets */
    static constexpr uint32_t SIZE = GROUP_ADDRESS_COUNT / ADDRESSES_PER_OCTET;

    /** @brief Clear all bits: the evaluation is negative for every group address. */
    void clear();

    /**
     * @brief Set the evaluation of one group address.
     * @param groupAddress - The group address.
     * @param positive     - True if frames to it are routed by the filter table.
     */
    void set(uint16_t groupAddress, bool positive);

    /**
     * @brief The evaluation of the filter table for a group address. Callable in the bus interrupt.
     * @param groupAddress - The group address.
     * @return True if the evaluation is positive.
     */
    [[nodiscard]] bool positive(uint16_t groupAddress) const;

private:
    uint8_t bits[SIZE] = {}; //!< Bit (address % 8) of octet (address / 8) belongs to an address
};

#endif /* SBFWD_GROUP_FILTER_TABLE_H_ */
/** @}*/
