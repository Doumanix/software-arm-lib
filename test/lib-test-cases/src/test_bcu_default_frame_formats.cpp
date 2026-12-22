/**
 * Unit tests of the application layer services of BcuDefault with requests in standard and L_Data_Extended frames on
 * the emulated line: A_Memory_Read and A_Memory_Write as T_Data_Individual. The responses are standard
 * frames. Only the public interface of the BCU is used.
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

    // T_Data_Individual, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6). The APCI bits 9/8 are in bits 1/0 of
    // the TPCI octet, bits 7/6 in the next octet (KNX 03_03_07 v02.01.01 2, p. 10).
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;

    // A_Memory_Read and A_Memory_Response with the number of octets in bits 0..3
    // (KNX 03_03_07 v02.01.01 3.5.3, Figures 74 and 75, p. 109)
    constexpr uint8_t MEMORY_APCI_HIGH = 0x02;
    constexpr uint8_t MEMORY_READ = 0x00;
    constexpr uint8_t MEMORY_RESPONSE = 0x40;
    constexpr uint8_t MEMORY_WRITE = 0x80; // A_Memory_Write (KNX 03_03_07 v02.01.01 3.5.4, Figure 76, p. 111)

    // The own individual address in the BCU1 EEPROM, octets 0117h/0118h (UserEepromBCU1::addrTab())
    constexpr uint16_t OWN_ADDRESS_IN_EEPROM = 0x0117;
    constexpr uint8_t OWN_ADDRESS_LENGTH = 2;

    // User RAM of a BCU1 below the system RAM from 0060h on (UserRamBCU1)
    constexpr uint16_t RAM_ADDRESS = 0x0010;
} // namespace

TEST_CASE("BcuDefault: A_Memory_Read in a standard and an extended frame", "[SBLIB][KNX][BcuDefault]")
{
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU1> t;
    const Frame read = request(extended, true,
                               {T_DATA_INDIVIDUAL | MEMORY_APCI_HIGH, MEMORY_READ | OWN_ADDRESS_LENGTH,
                                HIGH_BYTE(OWN_ADDRESS_IN_EEPROM), lowByte(OWN_ADDRESS_IN_EEPROM)});
    REQUIRE(t.receive(read));
    REQUIRE(t.sentFrame() == response(true, {T_DATA_INDIVIDUAL | MEMORY_APCI_HIGH, MEMORY_RESPONSE | OWN_ADDRESS_LENGTH,
                                             HIGH_BYTE(OWN_ADDRESS_IN_EEPROM), lowByte(OWN_ADDRESS_IN_EEPROM),
                                             HIGH_BYTE(OWN_ADDRESS), lowByte(OWN_ADDRESS)}));
}

TEST_CASE("BcuDefault: A_Memory_Write in a standard and an extended frame", "[SBLIB][KNX][BcuDefault]")
{
    // Two data octets: an APDU of 5 octets, as extended frame 14 octets, it fits every telegram buffer
    constexpr uint8_t COUNT = 2;
    constexpr uint8_t DATA_0 = 0xA5;
    constexpr uint8_t DATA_1 = 0x5A;

    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU1> t;
    const uint8_t* ram = t.device.userMemoryPtr(RAM_ADDRESS);
    const uint8_t data[] = {DATA_0, DATA_1};
    for (uint8_t i = 0; i < COUNT; ++i)
    {
        REQUIRE(ram[i] != data[i]);
    }

    const Frame write = request(extended, true,
                                {T_DATA_INDIVIDUAL | MEMORY_APCI_HIGH, MEMORY_WRITE | COUNT, HIGH_BYTE(RAM_ADDRESS),
                                 lowByte(RAM_ADDRESS), DATA_0, DATA_1});
    REQUIRE(t.receive(write));
    for (uint8_t i = 0; i < COUNT; ++i)
    {
        REQUIRE(ram[i] == data[i]);
    }
    REQUIRE(t.sentFrame().empty()); // a BCU1 sends no response to A_Memory_Write
}
