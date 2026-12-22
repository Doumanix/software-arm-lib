/*
 *  test_user_ram.cpp - Range of the user RAM and its system status at the absolute address 0060h
 *                      (KNX 3/5/1 4.26.3.2, 9/4/1 3.1.10.2.1.2 and 5.1.2.12.3) for BCU 1, BCU 2 and mask 0701h;
 *                      for mask 0705h and System B 0060h is our choice.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <sblib/eib/userRamBCU1.h>
#include <sblib/eib/userRamBCU2.h>
#include <sblib/eib/userRamMASK0701.h>
#include <sblib/eib/userRamMASK0705.h>
#include <sblib/eib/userRamSYSTEMB.h>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using Bytes = std::vector<uint8_t>;

    constexpr uint32_t MovedStart = 0x03FC;    //!< Start of the user RAM of an application that moves it
    constexpr uint32_t StatusAddress = 0x0060; //!< Absolute address of the system status (userRamBCU1.h:38)
}

TEST_CASE("User RAM moved to a new start keeps its size", "[user_ram][no_eeprom_pointer]")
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

TEMPLATE_TEST_CASE("User RAM read, write and fill over its limits change nothing", "[user_ram][no_eeprom_pointer]",
                   UserRamBCU1, UserRamBCU2, UserRamMASK0701, UserRamMASK0705, UserRamSYSTEMB)
{
    constexpr uint8_t Untouched = 0xEE;
    constexpr uint8_t LastByte = 0x5A;
    TestType ram;
    const uint32_t first = ram.startAddr();
    const uint32_t last = ram.endAddr();
    REQUIRE(ram.setUInt8(last, LastByte));
    const Bytes source(4, 0x11);
    Bytes buffer(4, Untouched);

    CHECK_FALSE(ram.read(last - 1, buffer.data(), 4));
    CHECK_FALSE(ram.write(last - 1, source.data(), 4));
    CHECK_FALSE(ram.fill(last, 2, 0x11));
    CHECK_FALSE(ram.read(first - 1, buffer.data(), 2));
    CHECK_FALSE(ram.write(first - 1, source.data(), 2));
    CHECK_FALSE(ram.read(UINT32_MAX, buffer.data(), 2));
    CHECK_FALSE(ram.write(UINT32_MAX, source.data(), 2));
    CHECK(ram.read(last + 1, buffer.data(), 0));

    CHECK(buffer == Bytes(4, Untouched));
    CHECK(ram.getUInt8(last) == LastByte);
    CHECK(ram.getUInt8(last - 1) == 0);
}

TEMPLATE_TEST_CASE("User RAM status at 0060h as a single byte", "[user_ram][no_eeprom_pointer]",
                   UserRamBCU1, UserRamBCU2, UserRamMASK0701, UserRamMASK0705, UserRamSYSTEMB)
{
    TestType ram;
    ram.status() = 0x5A;
    CHECK(ram.template read<uint8_t>(StatusAddress, ByteOrder::LittleEndian) == 0x5A);
    CHECK(ram.getUInt8(StatusAddress) == 0x5A);

    CHECK(ram.template write<uint8_t>(StatusAddress, 0xA5, ByteOrder::LittleEndian));
    CHECK(ram.status() == 0xA5);
    const uint8_t value = 0x3C;
    CHECK(ram.write(StatusAddress, &value, 1));
    CHECK(ram.status() == 0x3C);
    CHECK(ram.fill(StatusAddress, 1, 0xC3));
    CHECK(ram.status() == 0xC3);
}

TEMPLATE_TEST_CASE("User RAM status inside of a block of the user RAM", "[user_ram][no_eeprom_pointer]",
                   UserRamBCU1, UserRamBCU2)
{
    // BCU 1 and BCU 2 (KNX 9/4/1 3.1.10.2.1.2, 5.1.2.12.3): the user RAM starts at 0, the status lies inside of it
    constexpr uint32_t BlockStart = StatusAddress - 2;
    TestType ram;
    const Bytes ramBytes = {0xA1, 0xA2, 0xA3, 0xA8, 0xB0};
    for (uint32_t i = 0; i < ramBytes.size(); i++)
    {
        ram[BlockStart + i] = ramBytes[i];
    }
    ram.status() = 0x5A;
    Bytes buffer(ramBytes.size());

    SECTION("read")
    {
        CHECK(ram.read(BlockStart, buffer.data(), 5));
        CHECK(buffer == Bytes {0xA1, 0xA2, 0x5A, 0xA8, 0xB0});
        buffer.resize(2);
        CHECK(ram.read(BlockStart, buffer.data(), 2));
        CHECK(buffer == Bytes {0xA1, 0xA2});
    }
    SECTION("write")
    {
        const Bytes written = {0x11, 0x12, 0x13, 0x18, 0x20};
        CHECK(ram.write(BlockStart, written.data(), 5));
        CHECK(ram.status() == 0x13);
        CHECK(ram[StatusAddress - 1] == 0x12);
        CHECK(ram[StatusAddress + 1] == 0x18);
    }
    SECTION("fill")
    {
        CHECK(ram.fill(StatusAddress - 1, 3, 0x40));
        CHECK(ram.status() == 0x40);
        CHECK(ram[StatusAddress - 1] == 0x40);
        CHECK(ram[StatusAddress + 1] == 0x40);
    }
}

TEMPLATE_TEST_CASE("User RAM status in front of the user RAM", "[user_ram][no_eeprom_pointer]",
                   UserRamMASK0701, UserRamMASK0705, UserRamSYSTEMB)
{
    // MASK07xx and System B: the user RAM starts behind 0060h, only a single byte reaches the status
    TestType ram;
    ram.status() = 0x5A;
    Bytes buffer(2);
    CHECK_FALSE(ram.read(StatusAddress, buffer.data(), 2));
    CHECK(ram.template read<uint16_t>(StatusAddress, ByteOrder::LittleEndian) == 0);
    CHECK_FALSE(ram.write(StatusAddress, buffer.data(), 2));
    CHECK_FALSE(ram.fill(StatusAddress, 2, 0));
    CHECK(ram.status() == 0x5A);
}

TEMPLATE_TEST_CASE("User RAM byte at offset 60h is not the status", "[user_ram][no_eeprom_pointer]",
                   UserRamMASK0701, UserRamMASK0705, UserRamSYSTEMB)
{
    TestType ram;
    const uint32_t hiddenAddress = ram.startAddr() + StatusAddress; // RAM byte at the offset of the status
    ram[hiddenAddress] = 0x11;
    ram.status() = 0x5A;

    SECTION("a single byte")
    {
        CHECK(ram.template read<uint8_t>(hiddenAddress, ByteOrder::LittleEndian) == 0x11);
        CHECK(ram.template write<uint8_t>(hiddenAddress, 0x22, ByteOrder::LittleEndian));
        CHECK(ram[hiddenAddress] == 0x22);
        CHECK(ram.fill(hiddenAddress, 1, 0x66));
        CHECK(ram[hiddenAddress] == 0x66);
        CHECK(ram.status() == 0x5A);
    }
    SECTION("a block over the byte")
    {
        const Bytes written = {0x31, 0x32, 0x33, 0x34, 0x35};
        CHECK(ram.write(hiddenAddress - 2, written.data(), 5));
        CHECK(ram[hiddenAddress] == 0x33);
        Bytes buffer(5);
        CHECK(ram.read(hiddenAddress - 2, buffer.data(), 5));
        CHECK(buffer == written);
        CHECK(ram.status() == 0x5A);
    }
    SECTION("the status written over 0060h")
    {
        CHECK(ram.template write<uint8_t>(StatusAddress, 0x77, ByteOrder::LittleEndian));
        CHECK(ram.status() == 0x77);
        CHECK(ram[hiddenAddress] == 0x11);
    }
}

TEMPLATE_TEST_CASE("User RAM run state, device control and PEI type are three bytes of their own",
                   "[user_ram][no_eeprom_pointer]",
                   UserRamBCU1, UserRamBCU2, UserRamMASK0701, UserRamMASK0705, UserRamSYSTEMB)
{
    // the three shadow bytes behind the user RAM (userRam.h:56-58)
    constexpr uint8_t RunState = 0x21;
    constexpr uint8_t DeviceControl = 0x42;
    constexpr uint8_t PeiType = 0x63;
    TestType ram;
    ram.runState() = RunState;
    ram.deviceControl() = DeviceControl;
    ram.peiType() = PeiType;

    CHECK(ram.runState() == RunState);
    CHECK(ram.deviceControl() == DeviceControl);
    CHECK(ram.peiType() == PeiType);
}
