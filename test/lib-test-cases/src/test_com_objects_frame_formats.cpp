/**
 * Unit tests of ComObjects with group telegrams in standard and L_Data_Extended frames on the emulated line: an
 * A_GroupValue_Write with a value of 2 octets reaches the group object of a BCU1. Only the public interface of the
 * BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <sblib/eib/bcu1.h>
#include <sblib/eib/types.h>
#include <cstring>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    constexpr uint16_t GROUP = 0x0064; // group address 0/0/100
    constexpr int OBJECT_NUMBER = 0;

    // BCU1 tables in the EEPROM, realisation type 1 (KNX 03_05_01 v01.10.01 4.16.3, p. 223; 4.17.3, p. 245;
    // 4.18.3, p. 261): the number of group addresses at 0116h, the own address at 0117h and the group addresses
    // from 0119h on (AddrTablesBCU1::indexOfAddr()); the association table at 0100h + assocTabPtr: number of
    // entries, then pairs of group address index (1..) and object number; the object table at 0100h + commsTabPtr:
    // number of objects, RAM flags table pointer, then data pointer, config and type of each object
    // (ComObjectsBCU1::objectConfigBCU1())
    constexpr uint8_t ASSOC_TAB_PTR = 0x30;
    constexpr uint8_t COMMS_TAB_PTR = 0x40;
    constexpr uint16_t EEPROM_START = 0x0100;
    constexpr uint8_t RAM_FLAGS = 0x50; // user RAM, below the system RAM from 0060h on (UserRamBCU1)
    constexpr uint8_t RAM_VALUE = 0x52;
    constexpr uint8_t CONFIG = COMCONF_COMM | COMCONF_WRITE | COMCONF_PRIO_LOW; // value in RAM

    // T_Data_Group, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6); A_GroupValue_Write with the value in the
    // octets after the APCI (KNX 03_03_07 v02.01.01 3.1.3, Figure 7, p. 16)
    constexpr uint8_t T_DATA_GROUP = 0x00;
    constexpr uint8_t GROUP_VALUE_WRITE = 0x80;
    constexpr uint16_t VALUE = 0x1234;

    void configureGroupObject(BCU1& bcu)
    {
        bcu.userEeprom->addrTabSize() = 1;
        const uint8_t groupAddresses[] = {HIGH_BYTE(GROUP), lowByte(GROUP)};
        memcpy(bcu.userEeprom->addrTab() + BCU1_GROUP_ADDRESSES_OFFSET, groupAddresses, sizeof(groupAddresses));

        bcu.userEeprom->assocTabPtr() = ASSOC_TAB_PTR;
        // one association: group address index 1, object
        const uint8_t assocTable[] = {1, 1, OBJECT_NUMBER};
        memcpy(bcu.userMemoryPtr(EEPROM_START + ASSOC_TAB_PTR), assocTable, sizeof(assocTable));

        bcu.userEeprom->commsTabPtr() = COMMS_TAB_PTR;
        // one object: RAM flags table pointer, then data pointer, config and type of the object
        const uint8_t commsTable[] = {1, RAM_FLAGS, RAM_VALUE, CONFIG, BYTE_2};
        memcpy(bcu.userMemoryPtr(EEPROM_START + COMMS_TAB_PTR), commsTable, sizeof(commsTable));
    }
} // namespace

TEST_CASE("ComObjects: A_GroupValue_Write in a standard and an extended frame reaches the object",
          "[SBLIB][KNX][ComObjects]")
{
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU1> t;
    configureGroupObject(t.device);
    REQUIRE(t.device.comObjects->objectRead(OBJECT_NUMBER) == 0);

    const Frame write = frame(extended, true, REMOTE_ADDRESS, GROUP, true,
                              {T_DATA_GROUP, GROUP_VALUE_WRITE, HIGH_BYTE(VALUE), lowByte(VALUE)});
    REQUIRE(t.receive(write));
    REQUIRE(t.device.comObjects->objectRead(OBJECT_NUMBER) == VALUE);
    REQUIRE(t.sentFrame().empty());
}
