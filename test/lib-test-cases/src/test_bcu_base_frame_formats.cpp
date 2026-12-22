/**
 * Unit tests of the broadcast services of BcuBase with requests in standard and L_Data_Extended frames on the
 * emulated line: A_IndividualAddress_Write in programming mode. Only the public interface of the BCU is used.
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

    constexpr uint16_t BROADCAST = 0x0000;   // destination of a broadcast, address type group
    constexpr uint16_t NEW_ADDRESS = 0x11D2; // 1.1.210

    // T_Data_Broadcast, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6); A_IndividualAddress_Write with the new
    // address in the two octets after the APCI (KNX 03_03_07 v02.01.01 3.2.2, Figure 9, p. 18)
    constexpr uint8_t T_DATA_BROADCAST = 0x00;
    constexpr uint8_t INDIVIDUAL_ADDRESS_WRITE = 0xC0;

    // Programming mode and the parity of the status (bcu_const.h), as a management client sets it with the button
    constexpr uint8_t PROGRAMMING_MODE = BCU_STATUS_PROGRAMMING_MODE | BCU_STATUS_PARITY;
} // namespace

TEST_CASE("BcuBase: A_IndividualAddress_Write in a standard and an extended frame", "[SBLIB][KNX][BcuBase]")
{
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU1> t;
    t.device.userRam->status() ^= PROGRAMMING_MODE;
    REQUIRE(t.device.programmingMode());
    REQUIRE(t.device.ownAddress() == OWN_ADDRESS);

    const Frame write =
            frame(extended, false, REMOTE_ADDRESS, BROADCAST, true,
                  {T_DATA_BROADCAST, INDIVIDUAL_ADDRESS_WRITE, HIGH_BYTE(NEW_ADDRESS), lowByte(NEW_ADDRESS)});
    REQUIRE(t.receive(write));
    REQUIRE(t.device.ownAddress() == NEW_ADDRESS);
    REQUIRE(t.sentFrame().empty());
}
