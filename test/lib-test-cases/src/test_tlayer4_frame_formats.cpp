/**
 * Unit tests of the transport layer (TLayer4) with standard and L_Data_Extended frames on the emulated line:
 * a connection-oriented request (T_Connect, T_Data_Connected, T_Ack), an extended frame longer than the telegram
 * buffer and a frame whose length field exceeds the received octets. The responses are standard frames. Only the
 * public interface of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <sblib/eib/bcu1.h>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    // TPCI (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6): T_Connect, T_Ack with the sequence number in bits 2..5,
    // T_Data_Individual, T_Data_Connected (01b in bits 6/7) with the sequence number
    constexpr uint8_t T_CONNECT = 0x80;
    constexpr uint8_t T_ACK = 0xC2;
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;
    constexpr uint8_t T_DATA_CONNECTED = 0x40;
    constexpr uint8_t SEQUENCE_NUMBER_Pos = 2;

    // A_DeviceDescriptor_Read with descriptor type 0 and its response with mask version 0012h of a BCU1
    // (KNX 03_03_07 v02.01.01 3.4.2.1, Figure 36, p. 48): APCI bits 9/8 in bits 1/0 of the TPCI octet
    constexpr uint8_t DEVICE_DESCRIPTOR_APCI_HIGH = 0x03;
    constexpr uint8_t DEVICE_DESCRIPTOR_READ = 0x00;
    constexpr uint8_t DEVICE_DESCRIPTOR_RESPONSE = 0x40;
    constexpr uint16_t MASK_VERSION_BCU_1 = 0x0012;

    /** @return The TPCI octet with the sequence number and the APCI bits 9/8 */
    constexpr uint8_t tpci(const uint8_t transport, const uint8_t sequenceNumber, const uint8_t apciHigh)
    {
        return static_cast<uint8_t>(transport | (sequenceNumber << SEQUENCE_NUMBER_Pos) | apciHigh);
    }

    Frame tAckFromBcu(const uint8_t sequenceNumber)
    {
        return response(false, {tpci(T_ACK, sequenceNumber, 0)});
    }

    Frame deviceDescriptorResponse(const uint8_t transport, const uint8_t sequenceNumber)
    {
        return response(true, {tpci(transport, sequenceNumber, DEVICE_DESCRIPTOR_APCI_HIGH), DEVICE_DESCRIPTOR_RESPONSE,
                               HIGH_BYTE(MASK_VERSION_BCU_1), lowByte(MASK_VERSION_BCU_1)});
    }

    /**
     * Connect, read the device descriptor twice and acknowledge each response. The second response is sent only
     * after the T_Ack of the first one has been handled (KNX 03_03_04 v01.02.03 5.3, actions A7 and A8, p. 20).
     */
    void connectAndReadDeviceDescriptor(BcuOnLine<BCU1>& t, const bool extended)
    {
        REQUIRE(t.receive(request(extended, false, {T_CONNECT})));
        REQUIRE(t.sentFrame().empty()); // T_Connect has no response

        for (uint8_t sequenceNumber = 0; sequenceNumber < 2; ++sequenceNumber)
        {
            INFO("sequence number " << static_cast<int>(sequenceNumber));
            const Frame read = request(
                    extended, true,
                    {tpci(T_DATA_CONNECTED, sequenceNumber, DEVICE_DESCRIPTOR_APCI_HIGH), DEVICE_DESCRIPTOR_READ});
            REQUIRE(t.receive(read));
            REQUIRE(t.sentFrame() == tAckFromBcu(sequenceNumber));
            REQUIRE(t.sentFrame() == deviceDescriptorResponse(T_DATA_CONNECTED, sequenceNumber));
            REQUIRE(t.receive(request(extended, false, {tpci(T_ACK, sequenceNumber, 0)})));
        }
        REQUIRE(t.sentFrame().empty());
    }
} // namespace

TEST_CASE("TLayer4: connection-oriented request in standard frames", "[SBLIB][KNX][TLayer4]")
{
    BcuOnLine<BCU1> t;
    connectAndReadDeviceDescriptor(t, false);
}

TEST_CASE("TLayer4: connection-oriented request in extended frames, standard frame responses", "[SBLIB][KNX][TLayer4]")
{
    BcuOnLine<BCU1> t;
    connectAndReadDeviceDescriptor(t, true);
}

TEST_CASE("TLayer4: an extended frame of 18 APDU octets is processed only if it fits the telegram buffer",
          "[SBLIB][KNX][TLayer4]")
{
    // A_Memory_Write of 15 octets to user RAM 0010h on a connection: APDU of 18 octets, an extended frame
    // (KNX 03_03_07 v02.01.01 3.5.4, Figure 76, p. 111). It exceeds the reception capabilities of the default
    // telegram buffer (KNX 03_02_02 v01.03.03 2.4.2, p. 39).
    constexpr uint16_t ADDRESS = 0x0010;
    constexpr uint8_t COUNT = 15;
    constexpr uint8_t MEMORY_WRITE_APCI_HIGH = 0x02;
    constexpr uint8_t MEMORY_WRITE = 0x80;
    constexpr uint8_t FIRST_VALUE = 0xA0;

    BcuOnLine<BCU1> t;
    REQUIRE(t.receive(request(true, false, {T_CONNECT})));

    Frame tpdu = {tpci(T_DATA_CONNECTED, 0, MEMORY_WRITE_APCI_HIGH), MEMORY_WRITE | COUNT, HIGH_BYTE(ADDRESS),
                  lowByte(ADDRESS)};
    for (uint8_t i = 0; i < COUNT; ++i)
    {
        tpdu.push_back(static_cast<uint8_t>(FIRST_VALUE + i));
    }
    const uint8_t* ram = t.device.userMemoryPtr(ADDRESS);

    if (extendedFrameFits(static_cast<uint16_t>(tpdu.size() - 1)))
    {
        REQUIRE(t.receive(request(true, true, tpdu)));
        REQUIRE(t.sentFrame() == tAckFromBcu(0));
        for (uint8_t i = 0; i < COUNT; ++i)
        {
            INFO("octet " << static_cast<int>(i));
            REQUIRE(ram[i] == FIRST_VALUE + i);
        }
    }
    else
    {
        REQUIRE_FALSE(t.receive(request(true, true, tpdu)));
        REQUIRE(t.sentFrame().empty());
        REQUIRE(*ram != FIRST_VALUE); // the first octet is not written
    }
}

TEST_CASE("TLayer4: a frame whose length field exceeds the received octets is discarded", "[SBLIB][KNX][TLayer4]")
{
    // A_DeviceDescriptor_Read as T_Data_Individual. The data link layer acknowledges a frame without checking the
    // length field (KNX 03_02_02 v01.03.03 2.4.2, Example 1, p. 38), the transport layer discards it.
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU1> t;
    Frame read =
            request(extended, true, {tpci(T_DATA_INDIVIDUAL, 0, DEVICE_DESCRIPTOR_APCI_HIGH), DEVICE_DESCRIPTOR_READ});
    const size_t lengthField = tpciIndex(read.data()) - 1u; // octet 5 or 6, length in bits 0..3 or 0..7

    SECTION("the length field matches the received octets, the request is answered")
    {
        REQUIRE(t.receive(read));
        REQUIRE(t.sentFrame() == deviceDescriptorResponse(T_DATA_INDIVIDUAL, 0));
    }

    SECTION("the length field is one more than the received octets, the request is discarded")
    {
        read[lengthField]++;
        REQUIRE(t.receive(read));
        REQUIRE(t.sentFrame().empty());
    }
}
