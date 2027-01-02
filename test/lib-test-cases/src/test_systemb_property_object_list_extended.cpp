/*
 * Tests for the part of PropertyObjectList that the extended property services need (KNX 03_03_07 v02.01.01
 * 3.4.5), with a handler of the test: the Return Code of a request (3.4.5.5, Figure 55). Built with the CMake option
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
    constexpr uint8_t VALUE_CAPACITY = 4;      //!< value octets of the response of the test
    constexpr uint16_t CURRENT_ELEMENTS = 3;   //!< current number of elements the handler of the test reports
    constexpr uint16_t MAX_ELEMENTS = 5;       //!< max_nr_of_elem the handler of the test reports
    constexpr uint8_t READ_OCTET = 0xA5;       //!< value octet the handler of the test reads
    constexpr uint8_t WRITE_OCTET = 0x5A;      //!< value octet the handler of the test writes
    constexpr uint8_t REFUSED_OCTET = 0x00;    //!< value octet the handler of the test refuses
    constexpr uint8_t COUNT_LENGTH = 2;        //!< the element 0 is the number of elements, 2 octets
    constexpr uint8_t PID_READ_FAILS = 0x41;   //!< a property whose read fails in the handler of the test
    constexpr uint8_t PID_OF_THE_TEST = 0x40;  //!< an object specific property identifier (KNX 03_07_03 4.3)
    constexpr uint16_t FIRST_INSTANCE = 1;
    constexpr uint16_t BY_INDEX = static_cast<uint16_t>(PropertyObjectList::SELECT_BY_INDEX); //!< property id 0
    constexpr uint16_t NO_INSTANCE = 0;        //!< the instance 0 does not exist (TSSJ 4.1.3)
    constexpr uint16_t INDEX_256 = 0x100;      //!< the index 00h of the 12 bit field, 256 more than the 8 bit reach
    constexpr uint16_t NO_PROPERTY_INDEX = 7;  //!< an index behind the last property of the test object
    constexpr uint16_t PID_256 = 0x100;        //!< the id 00h of the 12 bit field, 256 more than 8 bit reach
    constexpr uint16_t PID_OF_THE_TEST_256 = PID_256 + PID_OF_THE_TEST; //!< PID 140h must not be taken for 40h
    constexpr uint8_t NO_INDEX = 0xEE;         //!< marks an index that is not set

    constexpr PropertyEntry TEST_PROPERTIES[] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, ACCESS_RO, 0, 0},
        {static_cast<PropertyID>(PID_OF_THE_TEST), PDT_UNSIGNED_CHAR, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
        {static_cast<PropertyID>(PID_READ_FAILS), PDT_GENERIC_01, ACCESS_RO, 0, 0},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
    };

    /** Handler of the test: reads one octet per element, the read of PID_READ_FAILS fails */
    class TestHandler final : public PropertyHandler
    {
    public:
        uint16_t maxElements([[maybe_unused]] const uint8_t objectIdx,
                             [[maybe_unused]] const PropertyEntry& property) override
        {
            return MAX_ELEMENTS;
        }

        uint16_t currentElements([[maybe_unused]] const uint8_t objectIdx,
                                 [[maybe_unused]] const PropertyEntry& property) override
        {
            return CURRENT_ELEMENTS;
        }

        bool read([[maybe_unused]] const uint8_t objectIdx, const PropertyEntry& property, const uint8_t count,
                  [[maybe_unused]] const uint16_t start, PropertyResponse& response) override
        {
            reads++;
            if (property.id == static_cast<PropertyID>(PID_READ_FAILS))
            {
                return false;
            }

            for (uint8_t idx = 0; idx < count; idx++)
            {
                response.data[idx] = READ_OCTET;
            }
            response.length = count;
            return true;
        }

        /// Writes one octet, a 0 is refused
        bool write([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                   [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start, const uint8_t* data,
                   [[maybe_unused]] const int dataLength, PropertyResponse& response) override
        {
            writes++;
            if (data[0] == REFUSED_OCTET)
            {
                return false;
            }
            response.data[0] = data[0];
            response.length = 1;
            return true;
        }

        SystemBReturnCode writeFailure([[maybe_unused]] const uint8_t objectIdx,
                                       [[maybe_unused]] const PropertyEntry& property,
                                       [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                                       [[maybe_unused]] const uint8_t* data,
                                       [[maybe_unused]] const int dataLength) override
        {
            return SystemBReturnCode::DataMin;
        }

        int reads = 0;
        int writes = 0;
    };

    /** A handler that refuses every write and leaves the Return Code to the default */
    class RefusingHandler final : public PropertyHandler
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

    /** A KNXnet/IP parameter object with the properties of the test */
    struct ExtendedListFixture
    {
        TestHandler handler;
        const PropertyObject objects[1] = {
            {InterfaceObjectType::KnxnetIpParameter, TEST_PROPERTIES, 4, &handler},
        };
        PropertyObjectList list{objects, 1};
        uint8_t value[VALUE_CAPACITY] = {};
        PropertyResponse response{value, VALUE_CAPACITY, 0, 0};
        uint8_t objectIdx = NO_INDEX;
        PropertyID id = PropertyObjectList::SELECT_BY_INDEX;
    };
} // namespace

// KNX 03_03_07 v02.01.01 3.4.5.5 Figure 55: a property that is there is found by its object type, instance and id
TEST_CASE("PropertyObjectList locates a property for the extended services", "[systemb][properties][ext]")
{
    ExtendedListFixture f;

    CHECK(f.list.extLocate(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, PID_OF_THE_TEST,
                           SystemBPropertyAccess::Read, f.objectIdx, f.id) == SystemBReturnCode::Success);
    CHECK(f.objectIdx == 0);
    CHECK(f.id == static_cast<PropertyID>(PID_OF_THE_TEST));
}

// Figure 55: an object or a property that is not there is E_ADDRESS_VOID. The property id of a request has 12 bit:
// 140h must not be taken for the property 40h
TEST_CASE("PropertyObjectList does not locate a property that is not there", "[systemb][properties][ext]")
{
    ExtendedListFixture f;

    CHECK(f.list.extLocate(InterfaceObjectType::Device, FIRST_INSTANCE, PID_OF_THE_TEST, SystemBPropertyAccess::Read,
                           f.objectIdx, f.id) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extLocate(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, BY_INDEX,
                           SystemBPropertyAccess::Read, f.objectIdx, f.id) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extLocate(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, PID_OF_THE_TEST_256,
                           SystemBPropertyAccess::Read, f.objectIdx, f.id) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extLocate(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, PID_OF_THE_TEST_256,
                           SystemBPropertyAccess::Write, f.objectIdx, f.id) == SystemBReturnCode::AddressVoid);
    CHECK(f.objectIdx == NO_INDEX);
}

// Figure 55: a write to a property that is not write enabled is E_ACCESS_READ_ONLY
TEST_CASE("PropertyObjectList refuses what a property does not allow", "[systemb][properties][ext]")
{
    ExtendedListFixture f;

    CHECK(f.list.extLocate(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE,
                           static_cast<uint16_t>(PID_OBJECT_TYPE), SystemBPropertyAccess::Write, f.objectIdx,
                           f.id) == SystemBReturnCode::AccessReadOnly);
    CHECK(f.objectIdx == NO_INDEX);
}

// a PDT_CONTROL property is found for the read (TSSJ 3.8.7.1, 3.8.7.4 and 3.8.13.2 read its state), deviating from
// Figure 55; its state is the element 1 with nr_of_elem 1, any other read is E_DATA_TYPE_CONFLICT as in Figure 55
TEST_CASE("PropertyObjectList reads the state of a PDT_CONTROL property", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const PropertyID control = PID_LOAD_STATE_CONTROL;

    CHECK(f.list.extLocate(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE,
                           static_cast<uint16_t>(PID_LOAD_STATE_CONTROL), SystemBPropertyAccess::Read, f.objectIdx,
                           f.id) == SystemBReturnCode::Success);

    CHECK(f.list.extValueRead(0, control, 1, 1, f.response) == SystemBReturnCode::Success);
    CHECK(f.response.length == 1);
    CHECK(f.value[0] == READ_OCTET);

    CHECK(f.list.extValueRead(0, control, 1, 0, f.response) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueRead(0, control, 1, 2, f.response) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueRead(0, control, 2, 1, f.response) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueRead(0, control, 0, 1, f.response) == SystemBReturnCode::DataTypeConflict);
}

// Figure 55: the elements are read when there is at least one and they are all there (the elements are numbered from
// 1: the last element is read by start index 3 and nr_of_elem 1 with 3 elements)
TEST_CASE("PropertyObjectList reads the elements of a property for the extended services", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const PropertyID id = static_cast<PropertyID>(PID_OF_THE_TEST);

    CHECK(f.list.extValueRead(0, id, 1, CURRENT_ELEMENTS, f.response) == SystemBReturnCode::Success);
    CHECK(f.response.length == 1);
    CHECK(f.value[0] == READ_OCTET);

    CHECK(f.list.extValueRead(0, id, CURRENT_ELEMENTS, 1, f.response) == SystemBReturnCode::Success);
    CHECK(f.response.length == CURRENT_ELEMENTS);
}

TEST_CASE("PropertyObjectList rejects elements that are not there", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const PropertyID id = static_cast<PropertyID>(PID_OF_THE_TEST);

    CHECK(f.list.extValueRead(0, id, 0, 1, f.response) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extValueRead(0, id, 1, CURRENT_ELEMENTS + 1, f.response) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extValueRead(0, id, CURRENT_ELEMENTS, 2, f.response) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extValueRead(0, PID_OBJECT_TYPE, 1, 2, f.response) == SystemBReturnCode::AddressVoid);
    CHECK(f.handler.reads == 0);
}

// 3.4.5.1: the start index 0 reads the current number of elements, one element of 2 octets, also for nr_of_elem 2
TEST_CASE("PropertyObjectList reads the number of elements for the extended services", "[systemb][properties][ext]")
{
    ExtendedListFixture f;

    CHECK(f.list.extValueRead(0, static_cast<PropertyID>(PID_OF_THE_TEST), 2, 0, f.response) ==
          SystemBReturnCode::Success);
    CHECK(f.response.count == 1);
    CHECK(f.response.length == 2);
    CHECK(f.value[1] == CURRENT_ELEMENTS);
}

// Figure 55: elements that do not fit into the response are E_LENGTH_EXCEEDS_MAX_APDU_LENGTH, before the handler is
// asked; the handler that can't read them is E_ERROR
TEST_CASE("PropertyObjectList checks the length of a read for the extended services", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    f.response.capacity = CURRENT_ELEMENTS - 1;

    CHECK(f.list.extValueRead(0, static_cast<PropertyID>(PID_OF_THE_TEST), CURRENT_ELEMENTS, 1, f.response) ==
          SystemBReturnCode::LengthExceedsMaxApduLength);
    CHECK(f.handler.reads == 0);

    f.response.capacity = VALUE_CAPACITY;
    CHECK(f.list.extValueRead(0, static_cast<PropertyID>(PID_READ_FAILS), 1, 1, f.response) ==
          SystemBReturnCode::Error);
    CHECK(f.handler.reads == 1);
}

namespace
{
    /** A KNXnet/IP parameter object whose handler refuses every write */
    struct RefusingListFixture
    {
        RefusingHandler handler;
        const PropertyObject objects[1] = {
            {InterfaceObjectType::KnxnetIpParameter, TEST_PROPERTIES, 4, &handler},
        };
        PropertyObjectList list{objects, 1};
        uint8_t value[VALUE_CAPACITY] = {};
        PropertyResponse response{value, VALUE_CAPACITY, 0, 0};
    };
} // namespace

// Figure 55: the elements are written to a write enabled property, the response holds the value read back
TEST_CASE("PropertyObjectList writes the elements of a property for the extended services",
          "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const uint8_t data[] = {WRITE_OCTET};

    CHECK(f.list.extValueWrite(0, static_cast<PropertyID>(PID_OF_THE_TEST), 1, 1, data, sizeof(data), f.response) ==
          SystemBReturnCode::Success);
    CHECK(f.handler.writes == 1);
    CHECK(f.response.count == 1);
    CHECK(f.value[0] == WRITE_OCTET);
}

// Figure 55: no element, or elements that are not there (max_nr_of_elem), are E_ADDRESS_VOID, before the handler is
// asked
TEST_CASE("PropertyObjectList rejects a write of elements that are not there", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const PropertyID id = static_cast<PropertyID>(PID_OF_THE_TEST);
    const uint8_t data[MAX_ELEMENTS + 1] = {WRITE_OCTET, WRITE_OCTET, WRITE_OCTET, WRITE_OCTET, WRITE_OCTET,
                                            WRITE_OCTET};

    CHECK(f.list.extValueWrite(0, id, 0, 1, data, 0, f.response) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extValueWrite(0, id, 1, MAX_ELEMENTS + 1, data, 1, f.response) == SystemBReturnCode::AddressVoid);
    CHECK(f.list.extValueWrite(0, id, MAX_ELEMENTS + 1, 1, data, MAX_ELEMENTS + 1, f.response) ==
          SystemBReturnCode::AddressVoid);
    CHECK(f.handler.writes == 0);
}

// Figure 55: data of another length than nr_of_elem * the size of the element is E_DATA_TYPE_CONFLICT; the element 0
// is one element of 2 octets, a PDT_CONTROL property takes the 10 octets of a load event
TEST_CASE("PropertyObjectList checks the length of the data of a write", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const PropertyID id = static_cast<PropertyID>(PID_OF_THE_TEST);
    const uint8_t data[CONTROL_EVENT_SIZE + 1] = {WRITE_OCTET, WRITE_OCTET, WRITE_OCTET, WRITE_OCTET, WRITE_OCTET,
                                                    WRITE_OCTET, WRITE_OCTET, WRITE_OCTET, WRITE_OCTET, WRITE_OCTET,
                                                    WRITE_OCTET};

    CHECK(f.list.extValueWrite(0, id, 1, 1, data, 0, f.response) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueWrite(0, id, 1, 1, data, 2, f.response) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueWrite(0, id, 2, 1, data, 1, f.response) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueWrite(0, id, 1, 0, data, COUNT_LENGTH + 1, f.response) == SystemBReturnCode::DataTypeConflict);

    const PropertyID control = PID_LOAD_STATE_CONTROL;
    CHECK(f.list.extValueWrite(0, control, 1, 1, data, CONTROL_EVENT_SIZE - 1, f.response) ==
          SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueWrite(0, control, 1, 1, data, CONTROL_EVENT_SIZE + 1, f.response) ==
          SystemBReturnCode::DataTypeConflict);
    CHECK(f.list.extValueWrite(0, control, 1, 1, data, CONTROL_EVENT_SIZE, f.response) == SystemBReturnCode::Success);
    CHECK(f.handler.writes == 1);
}

// 3.4.5.5: the handler that refuses a write names the Return Code with writeFailure(); without an override it is
// E_DATA_VOID
TEST_CASE("PropertyObjectList asks the handler for the Return Code of a refused write", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    const uint8_t refused[] = {REFUSED_OCTET};

    CHECK(f.list.extValueWrite(0, static_cast<PropertyID>(PID_OF_THE_TEST), 1, 1, refused, sizeof(refused),
                               f.response) == SystemBReturnCode::DataMin);
    CHECK(f.handler.writes == 1);

    RefusingListFixture other;
    CHECK(other.list.extValueWrite(0, static_cast<PropertyID>(PID_OF_THE_TEST), 1, 1, refused, sizeof(refused),
                                   other.response) == SystemBReturnCode::DataVoid);
}

// KNX 03_03_07 v02.01.01 3.4.3.2: the description of a property by its id, or by its index if the id is 0; the object
// is addressed by type and instance
TEST_CASE("PropertyObjectList describes a property for the extended services", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    PropertyDescription description{};
    constexpr uint8_t TEST_PROPERTY_INDEX = 1;

    REQUIRE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, PID_OF_THE_TEST, 0,
                                      description));
    CHECK(description.id == static_cast<PropertyID>(PID_OF_THE_TEST));
    CHECK(description.index == TEST_PROPERTY_INDEX);
    CHECK(description.type == (WRITE_ENABLE | static_cast<uint8_t>(PDT_UNSIGNED_CHAR)));
    CHECK(description.maxElements == MAX_ELEMENTS);
    CHECK(description.access == ACCESS_RW);

    REQUIRE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE,
                                      BY_INDEX, TEST_PROPERTY_INDEX, description));
    CHECK(description.id == static_cast<PropertyID>(PID_OF_THE_TEST));
}

// 3.4.3.2: with a property id the property index of the request is ignored, also one beyond the 8 bit of the index of
// descriptionRead()
TEST_CASE("PropertyObjectList ignores the index of a description by the property id", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    PropertyDescription description{};

    REQUIRE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE, PID_OF_THE_TEST,
                                      INDEX_256, description));
    CHECK(description.id == static_cast<PropertyID>(PID_OF_THE_TEST));
}

// the property id and the property index have 12 bit: 140h is not 40h and the index 100h is not the index 0
TEST_CASE("PropertyObjectList does not describe a property that is not there", "[systemb][properties][ext]")
{
    ExtendedListFixture f;
    PropertyDescription description{};

    CHECK_FALSE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE,
                                          PID_OF_THE_TEST_256, 0, description));
    CHECK_FALSE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE,
                                          BY_INDEX, INDEX_256, description));
    CHECK_FALSE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, FIRST_INSTANCE,
                                          BY_INDEX, NO_PROPERTY_INDEX, description));
    CHECK_FALSE(f.list.extDescriptionRead(InterfaceObjectType::Device, FIRST_INSTANCE, PID_OF_THE_TEST, 0,
                                          description));
    CHECK_FALSE(f.list.extDescriptionRead(InterfaceObjectType::KnxnetIpParameter, NO_INSTANCE, PID_OF_THE_TEST, 0,
                                          description));
}
