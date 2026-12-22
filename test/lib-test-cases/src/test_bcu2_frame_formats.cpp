/**
 * Unit tests of the application layer services of BCU2 with requests in standard and L_Data_Extended frames on the
 * emulated line: A_PropertyValue_Read and A_PropertyValue_Write as T_Data_Individual. A response that fits into a
 * standard frame is a standard frame, a longer one an L_Data_Extended frame if the telegram buffers hold it. Only the
 * public interface of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <sblib/eib/bcu2.h>
#include <sblib/eib/property_types.h>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    // T_Data_Individual, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;

    // A_PropertyValue_Read and A_PropertyValue_Response: object index, property ID, number of elements in bits 4..7
    // and start index in bits 0..11 of the next two octets, then the data
    // (KNX 03_03_07 v02.01.01 3.4.4.1, Figure 46, p. 63)
    constexpr uint8_t PROPERTY_APCI_HIGH = 0x03;
    constexpr uint8_t PROPERTY_VALUE_READ = 0xD5;
    constexpr uint8_t PROPERTY_VALUE_RESPONSE = 0xD6;
    constexpr uint8_t PROPERTY_VALUE_WRITE = 0xD7; // A_PropertyValue_Write (3.4.4.2, Figure 48, p. 66)
    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t ONE_ELEMENT_HIGH = 0x10;
    constexpr uint8_t TWO_ELEMENTS_HIGH = 0x20;
    constexpr uint8_t NO_ELEMENT_HIGH = 0x00;
    constexpr uint8_t START_INDEX_1 = 0x01;

    // Octets of the response after the TPCI octet before the value: APCI, object index, property ID, number of
    // elements and start index
    constexpr uint8_t PROPERTY_VALUE_HEADER_OCTETS = 5;

    // PID_ORDER_INFO of the device object: PDT_GENERIC_10, one element of 10 octets
    constexpr uint8_t ORDER_INFO_SIZE = 10;

    /**
     * @return The longest APDU the telegram buffers hold: 15 for standard frames only, above for extended frames
     *         (KNX 03_02_02 v01.03.03 2.2.5.1, p. 29)
     */
    constexpr uint16_t bufferMaxApduLength()
    {
        if (extendedFrameFits(LPDU_STANDARD_MAX_APDU_LENGTH + 1))
        {
            return TelegramBufferSize - LPDU_EXTENDED_HEADER_LENGTH - LPDU_CHECKSUM_LENGTH;
        }
        return LPDU_STANDARD_MAX_APDU_LENGTH;
    }

    /** @return The response of the BCU, an L_Data_Extended frame if the APDU does not fit into a standard frame */
    Frame responseFrame(const Frame& tpdu)
    {
        const bool extended = tpdu.size() - 1 > LPDU_STANDARD_MAX_APDU_LENGTH;
        return frame(extended, true, OWN_ADDRESS, REMOTE_ADDRESS, false, tpdu);
    }

    /** @return The A_PropertyValue_Read of the device object */
    Frame readDeviceProperty(const bool extended, const uint8_t propertyId, const uint8_t elementsHigh)
    {
        return request(extended, true,
                       {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_VALUE_READ, DEVICE_OBJECT, propertyId,
                        elementsHigh, START_INDEX_1});
    }

    /** @return The A_PropertyValue_Response of the device object with the value */
    Frame deviceResponse(const uint8_t propertyId, const uint8_t elementsHigh, const Frame& value)
    {
        Frame tpdu = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH,
                      PROPERTY_VALUE_RESPONSE,
                      DEVICE_OBJECT,
                      propertyId,
                      elementsHigh,
                      START_INDEX_1};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return responseFrame(tpdu);
    }

    /** @return The octets of the order info of the BCU from the first one on, a test pattern */
    Frame orderInfoPattern(BcuOnLine<BCU2>& t, const uint8_t length)
    {
        uint8_t* orderInfo = t.device.userEeprom->orderInfo();
        for (uint8_t i = 0; i < length; ++i)
        {
            orderInfo[i] = static_cast<uint8_t>(0xA0 + i);
        }
        return Frame(orderInfo, orderInfo + length);
    }
} // namespace

TEST_CASE("BCU2: A_PropertyValue_Read in a standard and an extended frame", "[SBLIB][KNX][BCU2]")
{
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU2> t;
    // PID_MANUFACTURER_ID of the device object, 2 octets: the manufacturer given to begin()
    const Frame read = request(extended, true,
                               {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_VALUE_READ, DEVICE_OBJECT,
                                PID_MANUFACTURER_ID, ONE_ELEMENT_HIGH, START_INDEX_1});
    REQUIRE(t.receive(read));
    REQUIRE(t.sentFrame() == response(true, {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_VALUE_RESPONSE,
                                             DEVICE_OBJECT, PID_MANUFACTURER_ID, ONE_ELEMENT_HIGH, START_INDEX_1,
                                             HIGH_BYTE(MANUFACTURER), lowByte(MANUFACTURER)}));
}

TEST_CASE("BCU2: A_PropertyValue_Write in a standard and an extended frame", "[SBLIB][KNX][BCU2]")
{
    // PID_HARDWARE_TYPE of the device object, writable, 6 octets: an APDU of 11 octets, as extended frame 20 octets,
    // it fits every telegram buffer. The response carries the written value (propertiesBCU2.cpp,
    // PropertiesBCU2::propertyValueWriteTelegram()).
    const Frame value = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB};

    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU2> t;
    Frame header = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH,
                    PROPERTY_VALUE_WRITE,
                    DEVICE_OBJECT,
                    PID_HARDWARE_TYPE,
                    ONE_ELEMENT_HIGH,
                    START_INDEX_1};
    Frame write = header;
    write.insert(write.end(), value.begin(), value.end());
    REQUIRE(t.receive(request(extended, true, write)));

    Frame answer = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH,
                    PROPERTY_VALUE_RESPONSE,
                    DEVICE_OBJECT,
                    PID_HARDWARE_TYPE,
                    ONE_ELEMENT_HIGH,
                    START_INDEX_1};
    answer.insert(answer.end(), value.begin(), value.end());
    REQUIRE(t.sentFrame() == response(true, answer));
}

TEST_CASE("BCU2: A_PropertyValue_Response of 15 octets in a standard frame", "[SBLIB][KNX][BCU2]")
{
    // PID_ORDER_INFO, one element of 10 octets: an APDU of 15 octets fits into a standard frame, also if the telegram
    // buffers hold extended frames
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<BCU2> t;
    const Frame value = orderInfoPattern(t, ORDER_INFO_SIZE);
    REQUIRE(t.receive(readDeviceProperty(extended, PID_ORDER_INFO, ONE_ELEMENT_HIGH)));
    const Frame sent = t.sentFrame();
    REQUIRE(sent == deviceResponse(PID_ORDER_INFO, ONE_ELEMENT_HIGH, value));
    CHECK(frameType(sent.data()) == FRAME_STANDARD);
    CHECK(apduLength(sent.data()) == LPDU_STANDARD_MAX_APDU_LENGTH);
}

TEST_CASE("BCU2: A_PropertyValue_Response longer than a standard frame", "[SBLIB][KNX][BCU2]")
{
    // PID_ORDER_INFO, two elements of 10 octets: an APDU of 25 octets. The base does not check the start index against
    // the number of elements, the second element are the 10 octets after the order info.
    // With extended frames in the buffers the response is an L_Data_Extended frame; without, the value does not fit
    // and the response carries no elements and no value (KNX 03_03_07 v02.01.01 3.4.4.1).
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<BCU2> t;
    const Frame value = orderInfoPattern(t, 2 * ORDER_INFO_SIZE);
    REQUIRE(t.receive(readDeviceProperty(extended, PID_ORDER_INFO, TWO_ELEMENTS_HIGH)));
    const Frame sent = t.sentFrame();
    if (PROPERTY_VALUE_HEADER_OCTETS + value.size() <= bufferMaxApduLength())
    {
        REQUIRE(sent == deviceResponse(PID_ORDER_INFO, TWO_ELEMENTS_HIGH, value));
        CHECK(frameType(sent.data()) == FRAME_EXTENDED);
        CHECK(apduLength(sent.data()) == PROPERTY_VALUE_HEADER_OCTETS + 2 * ORDER_INFO_SIZE);
    }
    else
    {
        REQUIRE(sent == deviceResponse(PID_ORDER_INFO, NO_ELEMENT_HIGH, {}));
        CHECK(frameType(sent.data()) == FRAME_STANDARD);
    }
}

TEST_CASE("BCU2: A_PropertyValue_Response longer than a standard frame, connection-oriented", "[SBLIB][KNX][BCU2]")
{
    // As above over a connection (T_Connect, T_Data_Connected, T_Ack): the BCU sets the destination and the sequence
    // number in the format of the response (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_CONNECT = 0x80;
    constexpr uint8_t T_DATA_CONNECTED = 0x40;
    constexpr uint8_t T_ACK = 0xC2;

    BcuOnLine<BCU2> t;
    const Frame value = orderInfoPattern(t, 2 * ORDER_INFO_SIZE);
    REQUIRE(t.receive(request(false, false, {T_CONNECT})));
    REQUIRE(t.receive(request(false, true,
                              {T_DATA_CONNECTED | PROPERTY_APCI_HIGH, PROPERTY_VALUE_READ, DEVICE_OBJECT,
                               PID_ORDER_INFO, TWO_ELEMENTS_HIGH, START_INDEX_1})));
    REQUIRE(t.sentFrame() == response(false, {T_ACK}));

    Frame tpdu = {T_DATA_CONNECTED | PROPERTY_APCI_HIGH, PROPERTY_VALUE_RESPONSE, DEVICE_OBJECT, PID_ORDER_INFO};
    if (PROPERTY_VALUE_HEADER_OCTETS + value.size() <= bufferMaxApduLength())
    {
        tpdu.insert(tpdu.end(), {TWO_ELEMENTS_HIGH, START_INDEX_1});
        tpdu.insert(tpdu.end(), value.begin(), value.end());
    }
    else
    {
        tpdu.insert(tpdu.end(), {NO_ELEMENT_HIGH, START_INDEX_1});
    }
    REQUIRE(t.sentFrame() == responseFrame(tpdu));
    REQUIRE(t.receive(request(false, false, {T_ACK})));
    REQUIRE(t.sentFrame().empty());
}
