/*
 * Tests for PropertyObjectList::objectIndex() (KNX 03_03_07 v02.01.01 3.4.5.1): the interface objects of the extended
 * property services are addressed by their type and instance. Built with the CMake option
 * SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_test_constants.h"
#include <sblib/eib/systemb/property_object_list.h>
#include <cstdint>
#include <catch.hpp>

namespace
{
    constexpr uint16_t NO_INSTANCE = 0;        //!< the instance 0 does not exist (TSSJ 4.1.3)
    constexpr uint16_t FIRST_INSTANCE = 1;
    constexpr uint16_t SECOND_INSTANCE = 2;
    constexpr uint16_t THIRD_INSTANCE = 3;
    constexpr uint16_t INSTANCE_0800 = 0x0800; //!< an instance of the 12 bit field that no list holds (TSSJ 4.1.3)
    constexpr uint16_t TYPE_000F = 0x000F;     //!< an object type that no list holds (TSSJ 4.1.2)
    constexpr uint16_t TYPE_8000 = 0x8000;     //!< the same with the high octet set (TSSJ 4.1.2)
    constexpr uint8_t NO_INDEX = 0xEE;         //!< marks an index that is not set
    constexpr uint8_t DEVICE_AT = 0;
    constexpr uint8_t FIRST_IP_AT = 1;
    constexpr uint8_t SECOND_IP_AT = 3;
    constexpr uint8_t CEMI_AT = 4;

    constexpr PropertyEntry TEST_PROPERTIES[] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, ACCESS_RO, 0, 0},
    };

    /** Handler of the test: the tests of the instance do not read or write */
    class TestHandler final : public PropertyHandler
    {
    public:
        bool read([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                  [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                  [[maybe_unused]] PropertyResponse& response) override
        {
            return false;
        }

        bool write([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                   [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                   [[maybe_unused]] const uint8_t* data, [[maybe_unused]] const int dataLength,
                   [[maybe_unused]] PropertyResponse& response) override
        {
            return false;
        }
    };

    /** A device object, two KNXnet/IP parameter objects and a cEMI server object, plus one without a handler */
    struct InstanceFixture
    {
        TestHandler handler;
        const PropertyObject objects[5] = {
            {InterfaceObjectType::Device, TEST_PROPERTIES, 1, &handler},
            {InterfaceObjectType::KnxnetIpParameter, TEST_PROPERTIES, 1, &handler},
            {InterfaceObjectType::CemiServer, TEST_PROPERTIES, 1, nullptr},
            {InterfaceObjectType::KnxnetIpParameter, TEST_PROPERTIES, 1, &handler},
            {InterfaceObjectType::CemiServer, TEST_PROPERTIES, 1, &handler},
        };
        PropertyObjectList list{objects, 5};
        uint8_t objectIdx = NO_INDEX;
    };
} // namespace

// KNX 03_03_07 v02.01.01 3.4.5.1: the object is addressed by its type and its instance
TEST_CASE("PropertyObjectList finds an object by its type and its instance", "[systemb][properties][ext]")
{
    InstanceFixture f;

    REQUIRE(f.list.objectIndex(InterfaceObjectType::Device, FIRST_INSTANCE, f.objectIdx));
    CHECK(f.objectIdx == DEVICE_AT);
    REQUIRE(f.list.objectIndex(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, f.objectIdx));
    CHECK(f.objectIdx == FIRST_IP_AT);
}

// the instance is the position among the objects of the type, in the order of the list
TEST_CASE("PropertyObjectList numbers the objects of a type in the order of the list", "[systemb][properties][ext]")
{
    InstanceFixture f;

    REQUIRE(f.list.objectIndex(InterfaceObjectType::KnxnetIpParameter, SECOND_INSTANCE, f.objectIdx));
    CHECK(f.objectIdx == SECOND_IP_AT);
    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::KnxnetIpParameter, THIRD_INSTANCE, f.objectIdx));
    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::Device, SECOND_INSTANCE, f.objectIdx));
}

// TSSJ 4.1.3: the instances 0000h, 0002h (the device object has one) and 0800h are answered with E_ADDRESS_VOID
TEST_CASE("PropertyObjectList does not find an instance that is not there", "[systemb][properties][ext]")
{
    InstanceFixture f;

    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::Device, NO_INSTANCE, f.objectIdx));
    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::KnxnetIpParameter, NO_INSTANCE, f.objectIdx));
    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::Device, INSTANCE_0800, f.objectIdx));
    CHECK(f.objectIdx == NO_INDEX);
}

// TSSJ 4.1.2: the types 000Fh and 8000h are not in the list
TEST_CASE("PropertyObjectList does not find a type that is not there", "[systemb][properties][ext]")
{
    InstanceFixture f;

    CHECK_FALSE(f.list.objectIndex(static_cast<InterfaceObjectType>(TYPE_000F), FIRST_INSTANCE, f.objectIdx));
    CHECK_FALSE(f.list.objectIndex(static_cast<InterfaceObjectType>(TYPE_8000), FIRST_INSTANCE, f.objectIdx));
    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::AddressTable, FIRST_INSTANCE, f.objectIdx));
    CHECK(f.objectIdx == NO_INDEX);
}

// KNX 03_03_07 v02.01.01 3.4.4.1: an object without a handler counts as not there, so it has no instance either
TEST_CASE("PropertyObjectList does not count an object without a handler as an instance",
          "[systemb][properties][ext]")
{
    InstanceFixture f;

    REQUIRE(f.list.objectIndex(InterfaceObjectType::CemiServer, FIRST_INSTANCE, f.objectIdx));
    CHECK(f.objectIdx == CEMI_AT); // the object at the index 2 has no handler
    CHECK_FALSE(f.list.objectIndex(InterfaceObjectType::CemiServer, SECOND_INSTANCE, f.objectIdx));
}
