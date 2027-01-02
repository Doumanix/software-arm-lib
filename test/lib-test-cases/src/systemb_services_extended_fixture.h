/*
 * Fixture of the tests of the extended property services of the System B core (CMake option
 * SBLIB_SYSTEMB_EXTENDED_SERVICES): the interface objects 0 to 5 of the core followed by interface objects of the test
 * (the user interface object of the type 50001 of the TSSJ, KNX 08_TSSJ v1.11 4), in a list with the services.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_EXTENDED_FIXTURE_H_
#define TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_EXTENDED_FIXTURE_H_

#include "systemb_services_fixture.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace systemBServicesExtendedFixture
{
    using namespace systemBServicesFixture;

    // the user interface object of the TSSJ (4.1.7: "User Interface Object (Type 50001)")
    constexpr uint16_t USER_OBJECT_TYPE = 50001;
    constexpr uint16_t NO_HANDLER_OBJECT_TYPE = 50002; //!< a type of an object of the test without a handler
    constexpr uint8_t FIRST_USER_OBJECT = SystemBProperties::OBJECT_COUNT;
    constexpr uint8_t SECOND_USER_OBJECT = FIRST_USER_OBJECT + 1;
    constexpr uint8_t MODE_OBJECT = SECOND_USER_OBJECT + 2;
    constexpr uint8_t OBJECT_COUNT = SystemBProperties::OBJECT_COUNT + 4;

    // properties of the user objects: PID_TABLE (KNX 03_07_03 v01.04.01 4.3) and an object specific one that
    // accepts the values 1 to 254 but not 128 (TSSJ 4.2.12: PID 201)
    constexpr uint8_t PID_RANGE = 201;
    constexpr uint8_t RANGE_MIN = 1;
    constexpr uint8_t RANGE_MAX = 254;
    constexpr uint8_t RANGE_VOID = 128;
    constexpr uint16_t TABLE_ELEMENTS = 255;       //!< the 8 bit nr_of_elem reaches 255 elements
    constexpr uint16_t LONG_TABLE_ELEMENTS = 300;  //!< 012Ch: more than start index low and nr_of_elem reach
    constexpr uint16_t FUNCTION_MAX_ELEMENTS = 5;  //!< max_nr_of_elem that the handler reports for a function property
    constexpr uint8_t TABLE_PATTERN = 0x10;        //!< element n of PID_TABLE holds the octet n + TABLE_PATTERN
    constexpr uint8_t SECOND_TABLE_PATTERN = 0x80; //!< the pattern of the second user object

    // Octets of an extended property request behind the TPCI octet (KNX 03_03_07 v02.01.01 3.4.5.1 Figure 49)
    // data octet 16 is the first one behind the 9 octets that follow the TPCI octet
    constexpr uint8_t EXT_HEADER_LENGTH = 9;
    constexpr uint8_t EXT_VALUE_CAPACITY = SBLIB_MAX_APDU_LENGTH - EXT_HEADER_LENGTH;

    // the function property of the user object (TSSJ 4.6.1: "PID_PDT_FUNCTION_TEST in User Interface Object (Type
    // 50001)", PropId 0036h): the handler answers the input data as output data
    constexpr uint8_t PID_FUNCTION_TEST = 0x36;
    constexpr uint8_t PID_READ_ONLY_CONTROL = 0x37; //!< a PDT_CONTROL property that is not write enabled
    constexpr uint8_t PID_LONG_TABLE = 0x38;        //!< a writable table of LONG_TABLE_ELEMENTS octets
    constexpr uint8_t PID_VARIABLE = 0x39;          //!< a writable PDT_VARIABLE_LENGTH property: no size to check

    constexpr PropertyEntry USER_PROPERTIES[] = {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, ACCESS_RO, 0, 0},
        {PID_TABLE, PDT_UNSIGNED_CHAR, ACCESS_RO, 0, 0},
        {static_cast<PropertyID>(PID_RANGE), PDT_UNSIGNED_CHAR, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
        {static_cast<PropertyID>(PID_FUNCTION_TEST), PDT_FUNCTION, ACCESS_RW, 0, 0},
        {static_cast<PropertyID>(PID_READ_ONLY_CONTROL), PDT_CONTROL, ACCESS_RW, 0, 0},
        {static_cast<PropertyID>(PID_LONG_TABLE), PDT_UNSIGNED_CHAR, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
        {static_cast<PropertyID>(PID_VARIABLE), PDT_VARIABLE_LENGTH, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
    };
    constexpr uint8_t USER_PROPERTY_COUNT = 7;

    // the mode object of the TSSJ (3.8.8: PropId 0033h of the object type 17), with the
    // function property that answers as in 3.8.8.1 and 3.8.8.2
    constexpr uint16_t MODE_OBJECT_TYPE = 17;
    constexpr uint8_t PID_MODE_FUNCTION = 0x33;
    constexpr uint8_t MODE_SERVICE_ID = 0x00;       //!< the first octet of the input data and of the output data
    constexpr uint8_t MODE_READ_SERVICE_ID = 0x00;  //!< the second octet of a state read: the mode is read
    constexpr uint8_t MODE_COMMAND_SIZE = 3; //!< service id, 00h and the mode (TSSJ 3.8.8.1 (1): 00 00 01)
    constexpr uint8_t MODE_INDEX = 2;   //!< the mode is the last octet of the command
    constexpr uint8_t MODE_READ_SIZE = 2;    //!< 00h and the read service id (3.8.8.1 (3): 00 00)
    constexpr uint8_t MODE_OFF = 0x00;
    constexpr uint8_t MODE_ON = 0x01;

    constexpr PropertyEntry MODE_PROPERTIES[] = {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, ACCESS_RO, 0, 0},
        {static_cast<PropertyID>(PID_MODE_FUNCTION), PDT_FUNCTION, ACCESS_RW, 0, 0},
    };
    constexpr uint8_t MODE_PROPERTY_COUNT = 2;

    /**
     * Handler of the mode object: PID_MODE_FUNCTION answers like the TSSJ 3.8.8: a command with the mode on or
     * off (octet 3 of the input data) is E_SUCCESS with one octet of output data, another mode E_DATA_VOID (F8h)
     * with that octet too; a state read of the mode (second octet 00h) answers E_SUCCESS with the service id and
     * the mode, another service id E_COMMAND_INVALID (F2h) with the service id of the request as data
     */
    class ModeHandler final : public PropertyHandler
    {
    public:
        bool read([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                  [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                  [[maybe_unused]] PropertyResponse& response) override
        {
            reads++;
            return false;
        }

        bool write([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                   [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                   [[maybe_unused]] const uint8_t* data, [[maybe_unused]] const int dataLength,
                   [[maybe_unused]] PropertyResponse& response) override
        {
            writes++;
            return false;
        }

        SystemBReturnCode functionProperty([[maybe_unused]] const uint8_t objectIdx,
                                           [[maybe_unused]] const PropertyEntry& property,
                                           const SystemBFunctionAccess access, const uint8_t* data,
                                           const int dataLength, PropertyResponse& response) override
        {
            calls++;
            if (access == SystemBFunctionAccess::Command)
            {
                response.data[0] = MODE_SERVICE_ID;
                response.length = 1;
                if ((dataLength != MODE_COMMAND_SIZE) || ((data[MODE_INDEX] != MODE_OFF) &&
                                                              (data[MODE_INDEX] != MODE_ON)))
                {
                    return SystemBReturnCode::DataVoid;
                }
                mode = data[MODE_INDEX];
                return SystemBReturnCode::Success;
            }

            if (dataLength != MODE_READ_SIZE)
            {
                return SystemBReturnCode::DataVoid;
            }
            if (data[1] != MODE_READ_SERVICE_ID)
            {
                response.data[0] = data[1];
                response.length = 1;
                return SystemBReturnCode::CommandInvalid;
            }
            response.data[0] = MODE_SERVICE_ID;
            response.data[1] = mode;
            response.length = MODE_READ_SIZE;
            return SystemBReturnCode::Success;
        }

        uint8_t mode = MODE_OFF;
        int calls = 0;
        int reads = 0;
        int writes = 0;
    };

    /** Handler of a user object: a table of 255 octets and one octet with a range of values */
    class UserHandler final : public PropertyHandler
    {
    public:
        explicit UserHandler(const uint8_t pattern) :
            pattern(pattern)
        {}

        uint16_t maxElements([[maybe_unused]] const uint8_t objectIdx, const PropertyEntry& property) override
        {
            if (property.id == PID_TABLE)
            {
                return TABLE_ELEMENTS;
            }
            if (property.id == PID_LONG_TABLE)
            {
                return LONG_TABLE_ELEMENTS;
            }
            if ((property.id == PID_FUNCTION_TEST) || (property.id == PID_READ_ONLY_CONTROL))
            {
                return FUNCTION_MAX_ELEMENTS; // the description answers 1 nevertheless (3.4.8.3)
            }
            return 1;
        }

        bool read([[maybe_unused]] const uint8_t objectIdx, const PropertyEntry& property, const uint8_t count,
                  const uint16_t start, PropertyResponse& response) override
        {
            reads++;
            lastStart = start;
            if ((property.id != PID_TABLE) && (property.id != PID_LONG_TABLE))
            {
                response.data[0] = range;
                response.length = 1;
                return true;
            }

            for (uint8_t idx = 0; idx < count; idx++)
            {
                response.data[idx] = static_cast<uint8_t>(pattern + start + idx);
            }
            response.length = count;
            return true;
        }

        bool write(const uint8_t objectIdx, const PropertyEntry& property, const uint8_t count, const uint16_t start,
                   const uint8_t* data, const int dataLength, PropertyResponse& response) override
        {
            writes++;
            lastStart = start;
            lastDataLength = dataLength;
            if (acceptElementZero && (start == 0))
            {
                return true; // the number of elements is written, nr_of_elem 1 answers it
            }
            if ((count != 1) || (dataLength != 1) ||
                (writeFailure(objectIdx, property, count, start, data, dataLength) != SystemBReturnCode::Success))
            {
                return false;
            }
            range = data[0];
            response.data[0] = range;
            response.length = 1;
            return true;
        }

        SystemBReturnCode writeFailure([[maybe_unused]] const uint8_t objectIdx,
                                       [[maybe_unused]] const PropertyEntry& property,
                                       [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                                       const uint8_t* data, [[maybe_unused]] const int dataLength) override
        {
            if (data[0] < RANGE_MIN)
            {
                return SystemBReturnCode::DataMin;
            }
            if (data[0] > RANGE_MAX)
            {
                return SystemBReturnCode::DataMax;
            }
            if (data[0] == RANGE_VOID)
            {
                return SystemBReturnCode::DataVoid;
            }
            return SystemBReturnCode::Success;
        }

        /// The function answers the input data as output data: it copies what fits and reports the length of its
        /// input, so that an input that does not fit is a length above the room, which the caller has to catch
        SystemBReturnCode functionProperty([[maybe_unused]] const uint8_t objectIdx,
                                           [[maybe_unused]] const PropertyEntry& property,
                                           const SystemBFunctionAccess access, const uint8_t* data,
                                           const int dataLength, PropertyResponse& response) override
        {
            functionCalls++;
            lastAccess = access;
            std::copy_n(data, std::min<int>(dataLength, response.capacity), response.data);
            response.length = static_cast<uint8_t>(dataLength);
            return SystemBReturnCode::Success;
        }

        uint8_t range = RANGE_MIN;
        uint16_t lastStart = 0; //!< the start index of the last read or write that reached the handler
        int lastDataLength = 0; //!< the data length of the last write that reached the handler
        bool acceptElementZero = false; //!< a write of the element 0 succeeds instead of the range check
        int reads = 0;
        int writes = 0;
        int functionCalls = 0;
        SystemBFunctionAccess lastAccess = SystemBFunctionAccess::Command;

    private:
        const uint8_t pattern;
    };

    /** A handler that has not the function property of PropertyHandler: it keeps the default that refuses */
    class FunctionlessHandler final : public PropertyHandler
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

    /** The mode object of the test with a handler that has no function, in a list of its own with the services */
    struct FunctionlessFixture : CoreFixture
    {
        FunctionlessHandler handler;
        PropertyObject objects[1] = {{static_cast<InterfaceObjectType>(MODE_OBJECT_TYPE), MODE_PROPERTIES,
                                      MODE_PROPERTY_COUNT, &handler}};
        PropertyObjectList extendedList{objects, 1};
        SystemBServices services{store, extendedList, host, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;
    };

    /** The core with the user objects in one list, the services and a response buffer */
    struct ExtendedFixture : CoreFixture
    {
        ExtendedFixture()
        {
            std::copy_n(properties.objects(), SystemBProperties::OBJECT_COUNT, objects);
        }

        UserHandler firstHandler{TABLE_PATTERN};
        UserHandler secondHandler{SECOND_TABLE_PATTERN};
        ModeHandler modeHandler;
        PropertyObject objects[OBJECT_COUNT] = {
            {},
            {},
            {},
            {},
            {},
            {},
            {static_cast<InterfaceObjectType>(USER_OBJECT_TYPE), USER_PROPERTIES, USER_PROPERTY_COUNT, &firstHandler},
            {static_cast<InterfaceObjectType>(USER_OBJECT_TYPE), USER_PROPERTIES, USER_PROPERTY_COUNT, &secondHandler},
            {static_cast<InterfaceObjectType>(NO_HANDLER_OBJECT_TYPE), USER_PROPERTIES, USER_PROPERTY_COUNT, nullptr},
            {static_cast<InterfaceObjectType>(MODE_OBJECT_TYPE), MODE_PROPERTIES, MODE_PROPERTY_COUNT,
             &modeHandler},
        };
        PropertyObjectList extendedList{objects, OBJECT_COUNT};
        SystemBServices services{store, extendedList, host, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// A request of @p apduLength octets behind the TPCI octet
        SystemBServiceResult request(const ApciCommand apciCmd, const uint8_t* apdu, const uint8_t apduLength)
        {
            return services.processApci(apciCmd, apdu, apduLength, response, responseLength);
        }

        /// Sends @p request and checks that the response is @p expected
        template <size_t RequestSize, size_t ExpectedSize>
        void exchange(const ApciCommand apciCmd, const uint8_t (&apdu)[RequestSize],
                      const uint8_t (&expected)[ExpectedSize])
        {
            REQUIRE(request(apciCmd, apdu, lengthOf(RequestSize)) == SystemBServiceResult::Response);
            REQUIRE(responseLength == lengthOf(ExpectedSize));
            CHECK(memcmp(response, expected, ExpectedSize) == 0);
        }
    };
} // namespace systemBServicesExtendedFixture

#endif /* TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_EXTENDED_FIXTURE_H_ */
