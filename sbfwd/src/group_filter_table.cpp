/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   group_filter_table.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/group_filter_table.h"
#include "sblib/ram_function.h"
#include <cstring>

namespace
{
    constexpr uint8_t BIT_INDEX_Msk = GroupFilterTable::ADDRESSES_PER_OCTET - 1; //!< Bit of an address in its octet
    constexpr uint8_t OCTET_INDEX_Pos = 3; //!< The octet of an address: the address without the bit index
    static_assert((1U << OCTET_INDEX_Pos) == GroupFilterTable::ADDRESSES_PER_OCTET, "8 addresses per octet");
} // namespace

void GroupFilterTable::clear()
{
    memset(bits, 0, sizeof(bits));
}

void GroupFilterTable::set(const uint16_t groupAddress, const bool positive)
{
    const uint8_t bit = static_cast<uint8_t>(1U << (groupAddress & BIT_INDEX_Msk));
    uint8_t& octet = bits[groupAddress >> OCTET_INDEX_Pos];
    if (positive)
    {
        octet |= bit;
    }
    else
    {
        octet &= static_cast<uint8_t>(~bit);
    }
}

SBLIB_RAM_FUNCTION bool GroupFilterTable::positive(const uint16_t groupAddress) const
{
    return (bits[groupAddress >> OCTET_INDEX_Pos] & (1U << (groupAddress & BIT_INDEX_Msk))) != 0;
}

/** @}*/
