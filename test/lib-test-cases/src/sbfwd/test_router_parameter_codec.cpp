/*
 * The octets of the parameter properties PID 52-55 of the Router Object (RouterParameterCodec, sbfwd)
 *
 * Every octet is written from the bit tables of KNX 03_05_01 v01.10.01 4.5.5 (PID_MAIN_LCCONFIG and PID_SUB_LCCONFIG,
 * p. 92-93) and 4.5.6 (PID_MAIN_LCGRPCONFIG and PID_SUB_LCGRPCONFIG, p. 93-94), not taken from the code.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sbfwd/router_parameter_codec.h"

#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // PID 52/53, p. 92-93: bits 0-1 PHYS_FRAME, 2 PHYS_REPEAT, 3 BROADCAST_LOCK, 4 BROADCAST_REPEAT,
    // 5 GROUP_IACK_ROUT, 6-7 PHYS_IACK
    constexpr uint8_t PHYS_FRAME_Pos = 0;
    constexpr uint8_t PHYS_FRAME_Msk = 0x03;
    constexpr uint8_t PHYS_REPEAT_Msk = 0x04;
    constexpr uint8_t BROADCAST_LOCK_Msk = 0x08;
    constexpr uint8_t BROADCAST_REPEAT_Msk = 0x10;
    constexpr uint8_t GROUP_IACK_ROUT_Msk = 0x20;
    constexpr uint8_t PHYS_IACK_Pos = 6;
    constexpr uint8_t PHYS_IACK_Msk = 0xC0;
    // PID 54/55, p. 93-94: bits 0-1 GROUP_6FFF, 2-3 GROUP_7000, 4 GROUP_REPEAT, 5-7 not used ("Shall be 0")
    constexpr uint8_t GROUP_6FFF_Pos = 0;
    constexpr uint8_t GROUP_6FFF_Msk = 0x03;
    constexpr uint8_t GROUP_7000_Pos = 2;
    constexpr uint8_t GROUP_7000_Msk = 0x0C;
    constexpr uint8_t GROUP_REPEAT_Msk = 0x10;
    constexpr uint8_t GROUP_RESERVED_Msk = 0xE0;
    constexpr uint8_t GROUP_USED_Msk = GROUP_6FFF_Msk | GROUP_7000_Msk | GROUP_REPEAT_Msk;

    // The codes of the fields of two bits
    constexpr uint8_t NOT_USED = 0;
    constexpr uint8_t UNLOCK = 1; //!< PHYS_UNLOCK, GROUP_UNLOCK6FFF, GROUP_UNLOCK7000
    constexpr uint8_t LOCK = 2;   //!< PHYS_LOCK, GROUP_LOCK6FFF, GROUP_LOCK7000
    constexpr uint8_t ROUT = 3;   //!< PHYS_ROUT, GROUP_ROUT6FFF, GROUP_ROUT7000
    constexpr uint8_t IACK_NORMAL = 1;
    constexpr uint8_t IACK_ALL = 2;
    constexpr uint8_t IACK_NACK = 3;

    //! The octet of PID 52/53 with all default values (d): PHYS_FRAME 3, PHYS_REPEAT 1, BROADCAST_LOCK 0,
    //! BROADCAST_REPEAT 1, GROUP_IACK_ROUT 1, PHYS_IACK 1
    constexpr uint8_t CONFIG_DEFAULT = static_cast<uint8_t>((ROUT << PHYS_FRAME_Pos) | PHYS_REPEAT_Msk |
                                                            BROADCAST_REPEAT_Msk | GROUP_IACK_ROUT_Msk |
                                                            (IACK_NORMAL << PHYS_IACK_Pos));
    //! The octet of PID 54/55 with all default values (d): GROUP_6FFF 3, GROUP_7000 1, GROUP_REPEAT 1
    constexpr uint8_t GROUP_CONFIG_DEFAULT =
            static_cast<uint8_t>((ROUT << GROUP_6FFF_Pos) | (UNLOCK << GROUP_7000_Pos) | GROUP_REPEAT_Msk);
    constexpr uint32_t OCTET_VALUES = 256; //!< all values of an octet

    /** @p octet with the field @p mask at @p position set to @p code */
    uint8_t withField(const uint8_t octet, const uint8_t mask, const uint8_t position, const uint8_t code)
    {
        return static_cast<uint8_t>((octet & ~mask) | (code << position));
    }

    /** Parameters of one side that differ from the defaults in every field */
    CouplerNetworkLayer::SideParameters changedSide()
    {
        CouplerNetworkLayer::SideParameters side;
        side.physRouting = PhysRouting::Lock;
        side.physRepeat = false;
        side.broadcastLock = true;
        side.broadcastRepeat = false;
        side.groupAckAll = true;
        side.physAck = PhysAck::Nack;
        side.groupLow = GroupRouting::Block;
        side.groupHigh = GroupRouting::FilterTable;
        side.groupRepeat = false;
        return side;
    }

    /** Whether all fields of @p actual are those of @p expected */
    bool sameSide(const CouplerNetworkLayer::SideParameters& actual, const CouplerNetworkLayer::SideParameters& expected)
    {
        return (actual.physRouting == expected.physRouting) && (actual.physRepeat == expected.physRepeat) &&
               (actual.broadcastLock == expected.broadcastLock) &&
               (actual.broadcastRepeat == expected.broadcastRepeat) && (actual.groupAckAll == expected.groupAckAll) &&
               (actual.physAck == expected.physAck) && (actual.groupLow == expected.groupLow) &&
               (actual.groupHigh == expected.groupHigh) && (actual.groupRepeat == expected.groupRepeat);
    }

    /** The field @p mask at @p position of @p octet */
    uint8_t field(const uint8_t octet, const uint8_t mask, const uint8_t position)
    {
        return static_cast<uint8_t>((octet & mask) >> position);
    }

    /** The default octet of PID 52/53 with PHYS_FRAME @p code */
    uint8_t withPhysFrame(const uint8_t code)
    {
        return withField(CONFIG_DEFAULT, PHYS_FRAME_Msk, PHYS_FRAME_Pos, code);
    }

    /** The default octet of PID 52/53 with PHYS_IACK @p code */
    uint8_t withPhysAck(const uint8_t code)
    {
        return withField(CONFIG_DEFAULT, PHYS_IACK_Msk, PHYS_IACK_Pos, code);
    }

    /** The default octet of PID 54/55 with GROUP_6FFF @p code */
    uint8_t withGroupLow(const uint8_t code)
    {
        return withField(GROUP_CONFIG_DEFAULT, GROUP_6FFF_Msk, GROUP_6FFF_Pos, code);
    }

    /** The default octet of PID 54/55 with GROUP_7000 @p code */
    uint8_t withGroupHigh(const uint8_t code)
    {
        return withField(GROUP_CONFIG_DEFAULT, GROUP_7000_Msk, GROUP_7000_Pos, code);
    }
} // namespace

TEST_CASE("Router parameter codec: the default parameters are the default octets", "[sbfwd][routerParameters]")
{
    const CouplerNetworkLayer::SideParameters defaults;
    CHECK(RouterParameterCodec::encodeConfig(defaults) == CONFIG_DEFAULT);
    CHECK(RouterParameterCodec::encodeGroupConfig(defaults) == GROUP_CONFIG_DEFAULT);

    CouplerNetworkLayer::SideParameters side = changedSide();
    REQUIRE(RouterParameterCodec::decodeConfig(CONFIG_DEFAULT, side));
    REQUIRE(RouterParameterCodec::decodeGroupConfig(GROUP_CONFIG_DEFAULT, side));
    CHECK(sameSide(side, defaults));
}

TEST_CASE("Router parameter codec: each field of PID 52/53", "[sbfwd][routerParameters]")
{
    CouplerNetworkLayer::SideParameters side;
    // bits 0-1 PHYS_FRAME
    REQUIRE(RouterParameterCodec::decodeConfig(withPhysFrame(UNLOCK), side));
    CHECK(side.physRouting == PhysRouting::Unlock);
    REQUIRE(RouterParameterCodec::decodeConfig(withPhysFrame(LOCK), side));
    CHECK(side.physRouting == PhysRouting::Lock);
    REQUIRE(RouterParameterCodec::decodeConfig(withPhysFrame(ROUT), side));
    CHECK(side.physRouting == PhysRouting::Rout);
    // bit 2 PHYS_REPEAT: 0 no repetitions
    REQUIRE(RouterParameterCodec::decodeConfig(CONFIG_DEFAULT & ~PHYS_REPEAT_Msk, side));
    CHECK_FALSE(side.physRepeat);
    // bit 3 BROADCAST_LOCK: 1 blocked
    REQUIRE(RouterParameterCodec::decodeConfig(CONFIG_DEFAULT | BROADCAST_LOCK_Msk, side));
    CHECK(side.broadcastLock);
    // bit 4 BROADCAST_REPEAT: 0 no repetition
    REQUIRE(RouterParameterCodec::decodeConfig(CONFIG_DEFAULT & ~BROADCAST_REPEAT_Msk, side));
    CHECK_FALSE(side.broadcastRepeat);
    // bit 5 GROUP_IACK_ROUT: 0 all multicast frames acknowledged
    REQUIRE(RouterParameterCodec::decodeConfig(CONFIG_DEFAULT & ~GROUP_IACK_ROUT_Msk, side));
    CHECK(side.groupAckAll);
    // bits 6-7 PHYS_IACK
    REQUIRE(RouterParameterCodec::decodeConfig(withPhysAck(IACK_ALL), side));
    CHECK(side.physAck == PhysAck::All);
    REQUIRE(RouterParameterCodec::decodeConfig(withPhysAck(IACK_NACK), side));
    CHECK(side.physAck == PhysAck::Nack);
    REQUIRE(RouterParameterCodec::decodeConfig(withPhysAck(IACK_NORMAL), side));
    CHECK(side.physAck == PhysAck::Normal);
}

TEST_CASE("Router parameter codec: each field of PID 54/55", "[sbfwd][routerParameters]")
{
    CouplerNetworkLayer::SideParameters side;
    // bits 0-1 GROUP_6FFF
    REQUIRE(RouterParameterCodec::decodeGroupConfig(withGroupLow(UNLOCK), side));
    CHECK(side.groupLow == GroupRouting::Route);
    REQUIRE(RouterParameterCodec::decodeGroupConfig(withGroupLow(LOCK), side));
    CHECK(side.groupLow == GroupRouting::Block);
    CHECK(side.groupHigh == GroupRouting::Route);
    REQUIRE(RouterParameterCodec::decodeGroupConfig(withGroupLow(ROUT), side));
    CHECK(side.groupLow == GroupRouting::FilterTable);
    // bits 2-3 GROUP_7000
    REQUIRE(RouterParameterCodec::decodeGroupConfig(withGroupHigh(LOCK), side));
    CHECK(side.groupHigh == GroupRouting::Block);
    CHECK(side.groupLow == GroupRouting::FilterTable);
    REQUIRE(RouterParameterCodec::decodeGroupConfig(withGroupHigh(ROUT), side));
    CHECK(side.groupHigh == GroupRouting::FilterTable);
    REQUIRE(RouterParameterCodec::decodeGroupConfig(withGroupHigh(UNLOCK), side));
    CHECK(side.groupHigh == GroupRouting::Route);
    // bit 4 GROUP_REPEAT: 0 no repetition
    REQUIRE(RouterParameterCodec::decodeGroupConfig(GROUP_CONFIG_DEFAULT & ~GROUP_REPEAT_Msk, side));
    CHECK_FALSE(side.groupRepeat);
}

TEST_CASE("Router parameter codec: every used octet is taken and read back unchanged", "[sbfwd][routerParameters]")
{
    for (uint32_t value = 0; value < OCTET_VALUES; ++value)
    {
        const auto octet = static_cast<uint8_t>(value);
        INFO("octet " << value);
        CouplerNetworkLayer::SideParameters side;
        const bool configUsed = (field(octet, PHYS_FRAME_Msk, PHYS_FRAME_Pos) != NOT_USED) &&
                                (field(octet, PHYS_IACK_Msk, PHYS_IACK_Pos) != NOT_USED);
        CHECK(RouterParameterCodec::decodeConfig(octet, side) == configUsed);
        if (configUsed)
        {
            CHECK(RouterParameterCodec::encodeConfig(side) == octet);
        }
        const bool groupUsed = (field(octet, GROUP_6FFF_Msk, GROUP_6FFF_Pos) != NOT_USED) &&
                               (field(octet, GROUP_7000_Msk, GROUP_7000_Pos) != NOT_USED);
        CHECK(RouterParameterCodec::decodeGroupConfig(octet, side) == groupUsed);
        // bits 5-7 are not evaluated and read back as 0 ("Shall be 0", p. 94)
        if (groupUsed)
        {
            CHECK(RouterParameterCodec::encodeGroupConfig(side) == (octet & GROUP_USED_Msk));
        }
    }
}

TEST_CASE("Router parameter codec: a value 0 (not used) is refused and the parameters stay",
          "[sbfwd][routerParameters]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 and 4.5.6 (p. 92-94): 0 = not used in PHYS_FRAME, PHYS_IACK, GROUP_6FFF and
    // GROUP_7000; the write is refused, the value stays (KNX 03_03_07 v02.01.01 3.4.4.2)
    const CouplerNetworkLayer::SideParameters before = changedSide();
    CouplerNetworkLayer::SideParameters side = before;
    CHECK_FALSE(RouterParameterCodec::decodeConfig(withPhysFrame(NOT_USED), side));
    CHECK_FALSE(RouterParameterCodec::decodeConfig(withPhysAck(NOT_USED), side));
    CHECK_FALSE(RouterParameterCodec::decodeGroupConfig(withGroupLow(NOT_USED), side));
    CHECK_FALSE(RouterParameterCodec::decodeGroupConfig(withGroupHigh(NOT_USED), side));
    CHECK(sameSide(side, before));
    // the bits 5-7 of PID 54/55 don't make an octet refused
    CHECK(RouterParameterCodec::decodeGroupConfig(GROUP_CONFIG_DEFAULT | GROUP_RESERVED_Msk, side));
}
