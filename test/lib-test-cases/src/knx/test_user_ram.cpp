/*
 *  test_user_ram.cpp - Range of the user RAM after moving its start
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <sblib/eib/userRamBCU1.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint32_t MovedStart = 0x03FC; //!< Start of the user RAM of an application that moves it
}

TEST_CASE("User RAM moved to a new start keeps its size", "[user_ram]")
{
    UserRamBCU1 ram;
    const uint32_t size = ram.size();
    ram.setUserRamStart(MovedStart);
    const uint32_t lastAddress = MovedStart + size - 1;
    uint8_t value = 0;

    CHECK(ram.startAddr() == MovedStart);
    CHECK(ram.endAddr() == lastAddress);
    CHECK(ram.read(MovedStart, &value, 1));
    CHECK(ram.read(lastAddress, &value, 1));
    CHECK_FALSE(ram.read(lastAddress + 1, &value, 1));
    CHECK_FALSE(ram.read(MovedStart - 1, &value, 1));
}
