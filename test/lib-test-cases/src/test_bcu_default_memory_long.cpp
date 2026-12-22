/**
 * Unit tests of A_Memory_Read and A_Memory_Write with more than 12 octets of data on the emulated line, for BCU 1,
 * BCU 2, the masks 0701 and 0705 and SYSTEM B: the limit of the number from the 6 bit field and the telegram buffers,
 * long responses in L_Data_Extended frames and the Verify Mode. Only the public interface of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include "sblib/bits.h"
#include "sblib/eib/bcu1.h"
#include "sblib/eib/bcu2.h"
#include "sblib/eib/mask0701.h"
#include "sblib/eib/mask0705.h"
#include "sblib/eib/systemb.h"
#include "sblib/eib/userRam.h"
#include <algorithm>
#include <type_traits>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    // T_Data_Individual, T_Data_Connected with sequence number 0, T_Connect and T_Ack with sequence number 0
    // (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;
    constexpr uint8_t T_DATA_CONNECTED = 0x40;
    constexpr uint8_t T_CONNECT = 0x80;
    constexpr uint8_t T_ACK = 0xC2;

    // A_Memory_Read, A_Memory_Response and A_Memory_Write: APCI bits 9/8 in the TPCI octet, bits 7/6 and the 6 bit
    // number in the next octet, then the address high and low octet and the data
    // (KNX 03_03_07 v02.01.01 3.5.3, Figures 74 and 75, p. 109, and 3.5.4, Figure 76, p. 111)
    constexpr uint8_t MEMORY_APCI_HIGH = 0x02;
    constexpr uint8_t MEMORY_READ = 0x00;
    constexpr uint8_t MEMORY_RESPONSE = 0x40;
    constexpr uint8_t MEMORY_WRITE = 0x80;
    constexpr uint8_t MEMORY_NUMBER_Msk = 0x3F;

    // number is 1 to 63 and at most the maximum APDU length - 3: the octet with the number and the two address
    // octets (KNX 03_03_07 v02.01.01 3.5.3, p. 109 and p. 111, and 3.5.4, p. 111 and p. 113)
    constexpr uint8_t MAX_FIELD_NUMBER = 63;
    constexpr uint8_t MEMORY_HEADER_OCTETS = 3;

    // The numbers of the tests: the longest standard frame, the shortest extended frame, the largest number of the
    // field and the first one behind it
    constexpr uint8_t STANDARD_FRAME_NUMBER = 12;
    constexpr uint8_t EXTENDED_FRAME_NUMBER = 13;
    constexpr uint8_t BEHIND_FIELD_NUMBER = MAX_FIELD_NUMBER + 1;

    // Application data of the user RAM below the system RAM at offset 0060h (UserRamBCU1, same layout for the other
    // masks from their user RAM start on); the tests use 64 octets from offset 0010h
    constexpr uint16_t RAM_OFFSET = 0x0010;
    constexpr uint8_t RAM_PATTERN_FIRST = 0xC0;
    constexpr uint8_t DATA_PATTERN_FIRST = 0x40;

    /** @return The largest number the BCU answers: limited by the field and by the telegram buffers */
    constexpr uint8_t maxNumber()
    {
        if (bufferMaxApduLength() - MEMORY_HEADER_OCTETS > MAX_FIELD_NUMBER)
        {
            return MAX_FIELD_NUMBER;
        }
        return static_cast<uint8_t>(bufferMaxApduLength() - MEMORY_HEADER_OCTETS);
    }

    /** @return True if the telegram buffers hold a frame with this APDU length, standard or extended */
    constexpr bool frameFits(const uint16_t apduLength)
    {
        return (apduLength <= LPDU_STANDARD_MAX_APDU_LENGTH) || extendedFrameFits(apduLength);
    }

    /** @return The TPDU of an A_Memory service, only the lower 6 bits of the number fit into the field */
    Frame memoryTpdu(const uint8_t tpci, const uint8_t apci, const uint8_t number, const uint16_t address,
                     const Frame& data = {})
    {
        Frame tpdu = {static_cast<uint8_t>(tpci | MEMORY_APCI_HIGH),
                      static_cast<uint8_t>(apci | (number & MEMORY_NUMBER_Msk)),
                      static_cast<uint8_t>(highByte(address)), static_cast<uint8_t>(lowByte(address))};
        tpdu.insert(tpdu.end(), data.begin(), data.end());
        return tpdu;
    }

    /** @return A request, an L_Data_Extended frame if the APDU does not fit into a standard frame */
    Frame requestFrame(const Frame& tpdu)
    {
        const bool extended = tpdu.size() - 1 > LPDU_STANDARD_MAX_APDU_LENGTH;
        return request(extended, true, tpdu);
    }

    /** @return Octets of a test pattern */
    Frame pattern(const uint8_t first, const uint8_t length)
    {
        Frame octets;
        for (uint8_t i = 0; i < length; ++i)
        {
            octets.push_back(static_cast<uint8_t>(first + i));
        }
        return octets;
    }

    /** @return The address of the test octets in the user RAM of the BCU */
    template<class Device>
    uint16_t ramAddress(BcuOnLine<Device>& t)
    {
        return static_cast<uint16_t>(t.device.userRam->startAddr() + RAM_OFFSET);
    }

    /** @return The test octets of the user RAM of the BCU */
    template<class Device>
    Frame ramOctets(BcuOnLine<Device>& t)
    {
        const uint8_t* ram = t.device.userMemoryPtr(ramAddress(t));
        return Frame(ram, ram + BEHIND_FIELD_NUMBER);
    }

    /** Fill the test octets of the user RAM of the BCU with a test pattern */
    template<class Device>
    void fillRam(BcuOnLine<Device>& t)
    {
        const Frame octets = pattern(RAM_PATTERN_FIRST, BEHIND_FIELD_NUMBER);
        std::copy(octets.begin(), octets.end(), t.device.userMemoryPtr(ramAddress(t)));
    }

    /** Switch the Verify Mode on (Device Control, KNX 03_05_01 v01.10.01 4.2.14.7.2), BCU 1 has none */
    template<class Device>
    void setVerifyMode(BcuOnLine<Device>& t)
    {
        t.device.userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
    }

    /** @return True if the BCU has the Verify Mode: all masks of these tests except BCU 1 */
    template<class Device>
    constexpr bool hasVerifyMode()
    {
        return !std::is_same<Device, BCU1>::value;
    }
} // namespace

TEMPLATE_TEST_CASE("A_Memory_Read: number up to the limit of the field and the buffers", "[SBLIB][KNX][BcuDefault]",
                   BCU1, BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // The response carries the octets read, an extended frame from 13 octets on. Above the limit the response
    // carries number 0 and no data (KNX 03_03_07 v02.01.01 3.5.3, p. 111). 64 does not fit into the field, the
    // request carries number 0, an illegal number.
    const uint8_t number =
            GENERATE(STANDARD_FRAME_NUMBER, EXTENDED_FRAME_NUMBER, MAX_FIELD_NUMBER, BEHIND_FIELD_NUMBER);
    const bool extended = GENERATE(false, true);
    INFO("number " << static_cast<int>(number) << ", extended request " << extended);

    BcuOnLine<TestType> t;
    fillRam(t);
    const uint16_t address = ramAddress(t);
    const uint8_t fieldNumber = number & MEMORY_NUMBER_Msk;

    REQUIRE(t.receive(request(extended, true, memoryTpdu(T_DATA_INDIVIDUAL, MEMORY_READ, number, address))));
    Frame expected = responseFrame(memoryTpdu(T_DATA_INDIVIDUAL, MEMORY_RESPONSE, 0, address));
    if ((fieldNumber != 0) && (fieldNumber <= maxNumber()))
    {
        expected = responseFrame(memoryTpdu(T_DATA_INDIVIDUAL, MEMORY_RESPONSE, fieldNumber, address,
                                            pattern(RAM_PATTERN_FIRST, fieldNumber)));
    }
    REQUIRE(t.sentFrame() == expected);
}

TEMPLATE_TEST_CASE("A_Memory_Write: number up to the limit of the field and the buffers, Verify Mode",
                   "[SBLIB][KNX][BcuDefault]", BCU1, BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // The data are written, with Verify Mode the response carries the octets read back (KNX 03_03_07 v02.01.01
    // 3.5.4, p. 112), an extended frame from 13 octets on. 64 data octets with number 0 in the field do not match
    // the number and are ignored (p. 113). A request the telegram buffers do not hold is not acknowledged (layer 2).
    const uint8_t number =
            GENERATE(STANDARD_FRAME_NUMBER, EXTENDED_FRAME_NUMBER, MAX_FIELD_NUMBER, BEHIND_FIELD_NUMBER);
    INFO("number " << static_cast<int>(number));

    BcuOnLine<TestType> t;
    fillRam(t);
    setVerifyMode(t);
    const uint16_t address = ramAddress(t);
    const Frame before = ramOctets(t);
    const Frame data = pattern(DATA_PATTERN_FIRST, number);
    const Frame write = requestFrame(memoryTpdu(T_DATA_INDIVIDUAL, MEMORY_WRITE, number, address, data));
    const bool fits = frameFits(static_cast<uint16_t>(MEMORY_HEADER_OCTETS + number));

    REQUIRE(t.receive(write) == fits);
    const Frame sent = t.sentFrame();
    Frame expectedRam = before;
    Frame expectedResponse;
    if (fits && (number <= MAX_FIELD_NUMBER))
    {
        std::copy(data.begin(), data.end(), expectedRam.begin());
        if (hasVerifyMode<TestType>())
        {
            expectedResponse = responseFrame(memoryTpdu(T_DATA_INDIVIDUAL, MEMORY_RESPONSE, number, address, data));
        }
    }
    REQUIRE(sent == expectedResponse);
    REQUIRE(ramOctets(t) == expectedRam);
}

TEMPLATE_TEST_CASE("A_Memory_Write: number above the received data octets in an extended frame",
                   "[SBLIB][KNX][BcuDefault]", BCU1, BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // number 63 with 62 data octets: ignored, nothing written and no response with Verify Mode
    // (KNX 03_03_07 v02.01.01 3.5.4, p. 113)
    BcuOnLine<TestType> t;
    fillRam(t);
    setVerifyMode(t);
    const uint16_t address = ramAddress(t);
    const Frame before = ramOctets(t);
    const Frame data = pattern(DATA_PATTERN_FIRST, MAX_FIELD_NUMBER - 1);
    Frame tpdu = memoryTpdu(T_DATA_INDIVIDUAL, MEMORY_WRITE, MAX_FIELD_NUMBER, address, data);
    const bool fits = extendedFrameFits(static_cast<uint16_t>(tpdu.size() - 1));

    REQUIRE(t.receive(request(true, true, tpdu)) == fits);
    REQUIRE(t.sentFrame().empty());
    REQUIRE(ramOctets(t) == before);
}

TEMPLATE_TEST_CASE("A_Memory_Read: long response over a connection", "[SBLIB][KNX][BcuDefault]", BCU1, BCU2, MASK0701,
                   MASK0705, SYSTEMB)
{
    // T_Connect, T_Data_Connected, T_Ack: the BCU sets the destination and the sequence number in the format of the
    // response (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6). 13 octets are an extended frame if the buffers hold it,
    // otherwise the response carries number 0.
    BcuOnLine<TestType> t;
    fillRam(t);
    const uint16_t address = ramAddress(t);

    REQUIRE(t.receive(request(false, false, {T_CONNECT})));
    REQUIRE(t.receive(requestFrame(memoryTpdu(T_DATA_CONNECTED, MEMORY_READ, EXTENDED_FRAME_NUMBER, address))));
    REQUIRE(t.sentFrame() == response(false, {T_ACK}));
    Frame expected = responseFrame(memoryTpdu(T_DATA_CONNECTED, MEMORY_RESPONSE, 0, address));
    if (EXTENDED_FRAME_NUMBER <= maxNumber())
    {
        expected = responseFrame(memoryTpdu(T_DATA_CONNECTED, MEMORY_RESPONSE, EXTENDED_FRAME_NUMBER, address,
                                            pattern(RAM_PATTERN_FIRST, EXTENDED_FRAME_NUMBER)));
    }
    REQUIRE(t.sentFrame() == expected);
    REQUIRE(t.receive(request(false, false, {T_ACK})));
    REQUIRE(t.sentFrame().empty());
}
