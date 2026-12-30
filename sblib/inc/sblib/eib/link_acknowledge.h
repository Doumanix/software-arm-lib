/**************************************************************************//**
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX
 * @ingroup SBLIB_MAIN_GROUP
 * @brief
 * @details
 *
 *
 * @{
 *
 * @file   link_acknowledge.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_LINK_ACKNOWLEDGE_H_
#define SBLIB_EIB_LINK_ACKNOWLEDGE_H_

#include <cstdint>

/**
 * @brief The layer-2 acknowledge of a received frame (KNX 03_02_02 v01.03.03 2.2.7 Figure 37, p. 32).
 *
 * @details The values are ordered by the priority of KNX 03_03_03 v02.01.01 2.4.2.4.4 Table 1 (p. 14): no
 *          acknowledge lowest, ACK medium, NACK and BUSY highest. Which one of NACK and BUSY wins is left to the
 *          implementation (example 2); here BUSY wins.
 */
enum class LinkAcknowledge : uint8_t
{
    None, //!< No acknowledge
    Ack,  //!< ACK, the frame is taken
    Nack, //!< NACK, the sender repeats the frame
    Busy  //!< BUSY, the sender repeats the frame after a wait
};

/**
 * @brief The acknowledge of two courses of action for the same frame (KNX 03_03_03 v02.01.01 2.4.2.4.4, p. 14).
 *
 * @details The conditions build an OR: if one course of action requires an acknowledge, the frame is
 *          acknowledged. Of different acknowledges the one with the highest priority of Table 1 is sent.
 * @param first  - The acknowledge of one course of action.
 * @param second - The acknowledge of the other course of action.
 * @return The acknowledge to send.
 */
[[nodiscard]] constexpr LinkAcknowledge strongerAcknowledge(const LinkAcknowledge first, const LinkAcknowledge second)
{
    LinkAcknowledge stronger = first;
    if (static_cast<uint8_t>(second) > static_cast<uint8_t>(first))
    {
        stronger = second;
    }
    return stronger;
}

#endif /* SBLIB_EIB_LINK_ACKNOWLEDGE_H_ */
/** @}*/
