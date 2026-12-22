/**
 * Unit tests of management services of BCU2 and the masks derived from it on the emulated line:
 * A_IndividualAddressSerialNumber_Write as T_Data_Broadcast in standard and L_Data_Extended frames. Only the public
 * interface of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <algorithm>
#include <array>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/mask0705.h>
#include <sblib/eib/serial_number.h>
#include <sblib/eib/systemb.h>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    using SerialNumber = std::array<uint8_t, KNX_SERIAL_NUMBER_LENGTH>;

    constexpr uint16_t BROADCAST = 0x0000;   // destination of a broadcast, address type group
    constexpr uint16_t NEW_ADDRESS = 0x11D2; // 1.1.210

    // T_Data_Broadcast, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_BROADCAST = 0x00;

    // A_IndividualAddressSerialNumber_Write: APCI 1111011110b, the serial number in the 6 octets after the APCI, the
    // new address in the next 2 octets, then 4 reserved octets (KNX 03_03_07 v02.01.01 3.2.5, Figure 14, p. 23)
    constexpr uint8_t SERIAL_NUMBER_APCI_HIGH = 0x03;
    constexpr uint8_t SERIAL_NUMBER_WRITE = 0xDE;
    constexpr uint8_t SERIAL_NUMBER_WRITE_RESERVED_OCTETS = 4;

    // Serial number of the device under test and one that differs from it only in the last octet
    constexpr SerialNumber DEVICE_SERIAL_NUMBER = {0x00, 0x04, 0x12, 0x34, 0x56, 0x78};
    constexpr SerialNumber OTHER_SERIAL_NUMBER = {0x00, 0x04, 0x12, 0x34, 0x56, 0x79};

    /** @return The A_IndividualAddressSerialNumber_Write of the remote device with the serial number */
    Frame serialNumberWrite(const bool extended, const SerialNumber& serialNumber)
    {
        Frame tpdu = {T_DATA_BROADCAST | SERIAL_NUMBER_APCI_HIGH, SERIAL_NUMBER_WRITE};
        tpdu.insert(tpdu.end(), serialNumber.begin(), serialNumber.end());
        tpdu.push_back(HIGH_BYTE(NEW_ADDRESS));
        tpdu.push_back(lowByte(NEW_ADDRESS));
        tpdu.insert(tpdu.end(), SERIAL_NUMBER_WRITE_RESERVED_OCTETS, 0);
        return frame(extended, false, REMOTE_ADDRESS, BROADCAST, true, tpdu);
    }
} // namespace

TEMPLATE_TEST_CASE("BCU2: A_IndividualAddressSerialNumber_Write sets the address of the device with the serial number",
                   "[SBLIB][KNX][BCU2][SYSTEMB]", BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // The device identified by the serial number takes the new address (KNX 03_03_07 v02.01.01 3.2.5, p. 23 and 24)
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<TestType> t;
    std::copy(DEVICE_SERIAL_NUMBER.begin(), DEVICE_SERIAL_NUMBER.end(), t.device.userEeprom->serial());
    REQUIRE(t.device.ownAddress() == OWN_ADDRESS);

    // another serial number: the address stays
    REQUIRE(t.receive(serialNumberWrite(extended, OTHER_SERIAL_NUMBER)));
    CHECK(t.device.ownAddress() == OWN_ADDRESS);

    // the serial number of the device: it takes the new address
    REQUIRE(t.receive(serialNumberWrite(extended, DEVICE_SERIAL_NUMBER)));
    CHECK(t.device.ownAddress() == NEW_ADDRESS);
    REQUIRE(t.sentFrame().empty());
}
