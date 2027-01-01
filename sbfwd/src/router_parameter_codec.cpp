/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   router_parameter_codec.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/router_parameter_codec.h"

namespace
{
    // PID_MAIN_LCCONFIG and PID_SUB_LCCONFIG (KNX 03_05_01 v01.10.01 4.5.5, p. 92-93)
    constexpr uint8_t PHYS_FRAME_Pos = 0;
    constexpr uint8_t PHYS_FRAME_Msk = 0x03;
    constexpr uint8_t PHYS_REPEAT_Msk = 0x04;
    constexpr uint8_t BROADCAST_LOCK_Msk = 0x08;
    constexpr uint8_t BROADCAST_REPEAT_Msk = 0x10;
    constexpr uint8_t GROUP_IACK_ROUT_Msk = 0x20; //!< 0: all multicast frames acknowledged, 1: normal mode
    constexpr uint8_t PHYS_IACK_Pos = 6;
    constexpr uint8_t PHYS_IACK_Msk = 0xC0;

    // PID_MAIN_LCGRPCONFIG and PID_SUB_LCGRPCONFIG (KNX 03_05_01 v01.10.01 4.5.6, p. 93-94)
    constexpr uint8_t GROUP_6FFF_Pos = 0;
    constexpr uint8_t GROUP_6FFF_Msk = 0x03;
    constexpr uint8_t GROUP_7000_Pos = 2;
    constexpr uint8_t GROUP_7000_Msk = 0x0C;
    constexpr uint8_t GROUP_REPEAT_Msk = 0x10;

    // The values of the fields of two bits: 0 "not used"; PHYS_FRAME, GROUP_6FFF and GROUP_7000 1 UNLOCK, 2 LOCK,
    // 3 ROUT; PHYS_IACK 1 normal mode, 2 all acknowledged, 3 all NACK
    constexpr uint8_t NOT_USED = 0;
    constexpr uint8_t UNLOCK = 1;
    constexpr uint8_t LOCK = 2;
    constexpr uint8_t ROUT = 3;
    constexpr uint8_t ACK_NORMAL = 1;
    constexpr uint8_t ACK_ALL = 2;
    constexpr uint8_t ACK_NACK = 3;

    /** The field @p mask at @p position of @p octet */
    uint8_t field(const uint8_t octet, const uint8_t mask, const uint8_t position)
    {
        return static_cast<uint8_t>((octet & mask) >> position);
    }

    /** @p mask if @p set, else 0 */
    uint8_t flag(const bool set, const uint8_t mask)
    {
        uint8_t bits = 0;
        if (set)
        {
            bits = mask;
        }
        return bits;
    }

    uint8_t codeOf(const PhysRouting routing)
    {
        if (routing == PhysRouting::Unlock)
        {
            return UNLOCK;
        }
        if (routing == PhysRouting::Lock)
        {
            return LOCK;
        }
        return ROUT;
    }

    uint8_t codeOf(const GroupRouting routing)
    {
        if (routing == GroupRouting::Route)
        {
            return UNLOCK;
        }
        if (routing == GroupRouting::Block)
        {
            return LOCK;
        }
        return ROUT;
    }

    uint8_t codeOf(const PhysAck acknowledge)
    {
        if (acknowledge == PhysAck::All)
        {
            return ACK_ALL;
        }
        if (acknowledge == PhysAck::Nack)
        {
            return ACK_NACK;
        }
        return ACK_NORMAL;
    }

    /** The PHYS_FRAME of the code @p code, 1 to 3 */
    PhysRouting physRoutingOf(const uint8_t code)
    {
        if (code == UNLOCK)
        {
            return PhysRouting::Unlock;
        }
        if (code == LOCK)
        {
            return PhysRouting::Lock;
        }
        return PhysRouting::Rout;
    }

    /** The GROUP_6FFF or GROUP_7000 of the code @p code, 1 to 3 */
    GroupRouting groupRoutingOf(const uint8_t code)
    {
        if (code == UNLOCK)
        {
            return GroupRouting::Route;
        }
        if (code == LOCK)
        {
            return GroupRouting::Block;
        }
        return GroupRouting::FilterTable;
    }

    /** The PHYS_IACK of the code @p code, 1 to 3 */
    PhysAck physAckOf(const uint8_t code)
    {
        if (code == ACK_ALL)
        {
            return PhysAck::All;
        }
        if (code == ACK_NACK)
        {
            return PhysAck::Nack;
        }
        return PhysAck::Normal;
    }
} // namespace

uint8_t RouterParameterCodec::encodeConfig(const CouplerNetworkLayer::SideParameters& side)
{
    uint8_t octet = static_cast<uint8_t>(codeOf(side.physRouting) << PHYS_FRAME_Pos);
    octet |= flag(side.physRepeat, PHYS_REPEAT_Msk);
    octet |= flag(side.broadcastLock, BROADCAST_LOCK_Msk);
    octet |= flag(side.broadcastRepeat, BROADCAST_REPEAT_Msk);
    octet |= flag(!side.groupAckAll, GROUP_IACK_ROUT_Msk);
    octet |= static_cast<uint8_t>(codeOf(side.physAck) << PHYS_IACK_Pos);
    return octet;
}

bool RouterParameterCodec::decodeConfig(const uint8_t octet, CouplerNetworkLayer::SideParameters& side)
{
    const uint8_t physFrame = field(octet, PHYS_FRAME_Msk, PHYS_FRAME_Pos);
    const uint8_t physAck = field(octet, PHYS_IACK_Msk, PHYS_IACK_Pos);
    if ((physFrame == NOT_USED) || (physAck == NOT_USED))
    {
        return false;
    }
    side.physRouting = physRoutingOf(physFrame);
    side.physRepeat = (octet & PHYS_REPEAT_Msk) != 0;
    side.broadcastLock = (octet & BROADCAST_LOCK_Msk) != 0;
    side.broadcastRepeat = (octet & BROADCAST_REPEAT_Msk) != 0;
    side.groupAckAll = (octet & GROUP_IACK_ROUT_Msk) == 0;
    side.physAck = physAckOf(physAck);
    return true;
}

uint8_t RouterParameterCodec::encodeGroupConfig(const CouplerNetworkLayer::SideParameters& side)
{
    uint8_t octet = static_cast<uint8_t>(codeOf(side.groupLow) << GROUP_6FFF_Pos);
    octet |= static_cast<uint8_t>(codeOf(side.groupHigh) << GROUP_7000_Pos);
    octet |= flag(side.groupRepeat, GROUP_REPEAT_Msk);
    return octet;
}

bool RouterParameterCodec::decodeGroupConfig(const uint8_t octet, CouplerNetworkLayer::SideParameters& side)
{
    const uint8_t low = field(octet, GROUP_6FFF_Msk, GROUP_6FFF_Pos);
    const uint8_t high = field(octet, GROUP_7000_Msk, GROUP_7000_Pos);
    if ((low == NOT_USED) || (high == NOT_USED))
    {
        return false;
    }
    side.groupLow = groupRoutingOf(low);
    side.groupHigh = groupRoutingOf(high);
    side.groupRepeat = (octet & GROUP_REPEAT_Msk) != 0;
    return true;
}

/** @}*/
