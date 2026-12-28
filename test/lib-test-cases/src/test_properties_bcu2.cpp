/*
 * Tests for PropertiesBCU2: A_PropertyDescription_Read of a property or interface object that does not exist, for
 * BCU 2 and the masks 0701h and 0705h derived from it. Only the public interface of the classes is used.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/eib/apci.h>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/bcu_const.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/mask0705.h>
#include <sblib/eib/property_types.h>
#include <sblib/eib/propertiesBCU2.h>
#include <array>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // Frame formats of the response: L_Data_Extended frames only with SBLIB_MAX_APDU_LENGTH above the standard frame
    // (preset x64_lf254)
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    constexpr std::array<KNXFrameType, 2> FRAME_TYPES = {FRAME_STANDARD, FRAME_EXTENDED};
#else
    constexpr std::array<KNXFrameType, 1> FRAME_TYPES = {FRAME_STANDARD};
#endif

    // Send buffer of an L_Data_Extended frame with the 8 octets of A_PropertyDescription_Response behind the TPCI
    // (KNX 03_03_07 v02.01.01 3.4.3.1, Figure 43, p. 56)
    constexpr uint32_t SEND_BUFFER_SIZE = 32;
    constexpr uint8_t STALE_OCTET = 0xA5; //!< left over from an earlier telegram, never a valid description

    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t BY_PROPERTY_INDEX = 0; // property ID 0: the property index addresses the property (p. 55)

    // Property indices of the device object table of PropertiesBCU2: PID_MAX_APDULENGTH is the last property, the
    // end of the table behind it, the first index behind the end and the largest value of the 8-bit field
    constexpr uint8_t LAST_PROPERTY_INDEX = 11;
    constexpr uint8_t TABLE_END_INDEX = 12;
    constexpr uint8_t BEHIND_TABLE_END_INDEX = TABLE_END_INDEX + 1;
    constexpr uint8_t LARGEST_PROPERTY_INDEX = 0xFF;

    // Object indices without an interface object: PropertiesBCU2 has the interface objects 0 to 5, the largest value
    // of the 8-bit field
    constexpr uint8_t FIRST_MISSING_OBJECT = NUM_PROP_OBJECTS;
    constexpr uint8_t LARGEST_OBJECT_INDEX = 0xFF;

    // max_nr_of_elem 1: bits 11..8 in the first octet, bits 7..0 in the second one (Figure 43)
    constexpr uint8_t ONE_ELEMENT_HIGH = 0x00;
    constexpr uint8_t ONE_ELEMENT_LOW = 0x01;

    // write_enable, type, max_nr_of_elem and access are 0 if the property does not exist (p. 56)
    constexpr uint8_t NO_PROPERTY = 0;

    /** Description fields of an A_PropertyDescription_Response */
    struct Description
    {
        bool found;            //!< return value of propertyDescReadTelegram()
        uint8_t propertyId;    //!< property_id
        uint8_t propertyIndex; //!< property_index
        uint8_t type;          //!< write_enable and type
        uint8_t maxElemHigh;   //!< max_nr_of_elem, bits 11..8
        uint8_t maxElemLow;    //!< max_nr_of_elem, bits 7..0
        uint8_t access;        //!< read_level and write_level
    };

    /** @return The description the properties of the bcu put into a send buffer of the frame type */
    Description describe(PropertiesBCU2& properties, const KNXFrameType frameType, const uint8_t objectIndex,
                         const uint8_t propertyId, const uint8_t propertyIndex)
    {
        std::array<uint8_t, SEND_BUFFER_SIZE> sendBuffer;
        sendBuffer.fill(STALE_OCTET);
        initLpdu(sendBuffer.data(), PRIORITY_LOW, false, frameType);
        const bool found = properties.propertyDescReadTelegram(objectIndex, static_cast<PropertyID>(propertyId),
                                                               propertyIndex, sendBuffer.data());
        const uint8_t tpci = telegramTpciIndex(sendBuffer.data());
        return {found,
                sendBuffer[tpci + PROPERTY_ID_OFFSET],
                sendBuffer[tpci + PROPERTY_INDEX_OFFSET],
                sendBuffer[tpci + PROPERTY_TYPE_OFFSET],
                sendBuffer[tpci + PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET],
                sendBuffer[tpci + PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET],
                sendBuffer[tpci + PROPERTY_ACCESS_OFFSET]};
    }

    /** Checks a description of a property that does not exist: the IDs of the request, all other fields 0 */
    void requireMissing(const Description& description, const uint8_t propertyId, const uint8_t propertyIndex)
    {
        REQUIRE_FALSE(description.found);
        REQUIRE(description.propertyId == propertyId);
        REQUIRE(description.propertyIndex == propertyIndex);
        REQUIRE(description.type == NO_PROPERTY);
        REQUIRE(description.maxElemHigh == NO_PROPERTY);
        REQUIRE(description.maxElemLow == NO_PROPERTY);
        REQUIRE(description.access == NO_PROPERTY);
    }
} // namespace

TEMPLATE_TEST_CASE("PropertiesBCU2: A_PropertyDescription_Read of a property or object that does not exist",
                   "[SBLIB][KNX][BCU2][properties]", BCU2, MASK0701, MASK0705)
{
    // A missing interface object or property: property_id and property_index of the request, write_enable, type,
    // max_nr_of_elem and access are 0 (KNX 03_03_07 v02.01.01 3.4.3.1, p. 56)
    const KNXFrameType frameType = GENERATE(from_range(FRAME_TYPES));
    INFO("extended frame " << (frameType == FRAME_EXTENDED));

    TestType bcu;
    PropertiesBCU2& properties = *bcu.properties;

    SECTION("the last property of the device object")
    {
        // PID_MAX_APDULENGTH, read only, PDT_UNSIGNED_INT, 1 element (KNX 03_05_01 v01.10.01 4.3.7)
        const Description last = describe(properties, frameType, DEVICE_OBJECT, BY_PROPERTY_INDEX, LAST_PROPERTY_INDEX);
        REQUIRE(last.found);
        REQUIRE(last.propertyId == PID_MAX_APDULENGTH);
        REQUIRE(last.propertyIndex == LAST_PROPERTY_INDEX);
        REQUIRE(last.type == PDT_UNSIGNED_INT);
        REQUIRE(last.maxElemHigh == ONE_ELEMENT_HIGH);
        REQUIRE(last.maxElemLow == ONE_ELEMENT_LOW);
    }

    SECTION("a property index at or behind the end of the table")
    {
        const uint8_t propertyIndex = GENERATE(TABLE_END_INDEX, BEHIND_TABLE_END_INDEX, LARGEST_PROPERTY_INDEX);
        INFO("property index " << static_cast<uint32_t>(propertyIndex));
        requireMissing(describe(properties, frameType, DEVICE_OBJECT, BY_PROPERTY_INDEX, propertyIndex),
                       BY_PROPERTY_INDEX, propertyIndex);

        // with a property ID the property index is not used (p. 55)
        const Description byId = describe(properties, frameType, DEVICE_OBJECT, PID_OBJECT_TYPE, propertyIndex);
        REQUIRE(byId.found);
        REQUIRE(byId.propertyId == PID_OBJECT_TYPE);
        REQUIRE(byId.type == PDT_UNSIGNED_INT); // KNX 03_07_03 v01.04.01 Table 3
    }

    SECTION("a property ID that the device object does not have")
    {
        requireMissing(describe(properties, frameType, DEVICE_OBJECT, PID_PROGRAM_VERSION, LAST_PROPERTY_INDEX),
                       PID_PROGRAM_VERSION, LAST_PROPERTY_INDEX);
    }

    SECTION("an object index without an interface object")
    {
        const uint8_t objectIndex = GENERATE(FIRST_MISSING_OBJECT, LARGEST_OBJECT_INDEX);
        INFO("object index " << static_cast<uint32_t>(objectIndex));
        requireMissing(describe(properties, frameType, objectIndex, BY_PROPERTY_INDEX, LAST_PROPERTY_INDEX),
                       BY_PROPERTY_INDEX, LAST_PROPERTY_INDEX);
        requireMissing(describe(properties, frameType, objectIndex, PID_OBJECT_TYPE, LAST_PROPERTY_INDEX),
                       PID_OBJECT_TYPE, LAST_PROPERTY_INDEX);
    }
}
