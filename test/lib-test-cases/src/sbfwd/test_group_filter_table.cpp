/*
 * The filter table of a coupler, GroupFilterTable (sbfwd): one bit for each of the 65536 standard group addresses
 *
 * The table holds every group address on its own: KNX 09_03 v01.03.04 4.1 (p. 47) asks for the main groups 0 to 13
 * one by one and for 14 and above one by one or together.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sbfwd/group_filter_table.h"

#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint16_t FIRST_GROUP = 0x0000;
    constexpr uint16_t LAST_GROUP = 0xFFFF;           //!< 31/7/255
    constexpr uint16_t GROUP = 0x0A01;                //!< 1/2/1
    constexpr uint16_t NEXT_GROUP = 0x0A02;           //!< 1/2/2, in the same octet of an 8 bit table
    constexpr uint16_t SAME_BIT_OTHER_OCTET = 0x0A09; //!< 1/2/9, 8 addresses further
} // namespace

TEST_CASE("Group filter table: each group address on its own", "[sbfwd][filterTable]")
{
    GroupFilterTable table;
    CHECK_FALSE(table.positive(GROUP)); // a new table is cleared

    table.set(GROUP, true);
    CHECK(table.positive(GROUP));
    CHECK_FALSE(table.positive(NEXT_GROUP));
    CHECK_FALSE(table.positive(SAME_BIT_OTHER_OCTET));

    table.set(NEXT_GROUP, true);
    table.set(GROUP, false);
    CHECK_FALSE(table.positive(GROUP));
    CHECK(table.positive(NEXT_GROUP));

    // both ends of the 16 bit range
    table.set(FIRST_GROUP, true);
    table.set(LAST_GROUP, true);
    CHECK(table.positive(FIRST_GROUP));
    CHECK(table.positive(LAST_GROUP));

    table.clear();
    CHECK_FALSE(table.positive(NEXT_GROUP));
    CHECK_FALSE(table.positive(FIRST_GROUP));
    CHECK_FALSE(table.positive(LAST_GROUP));
}
