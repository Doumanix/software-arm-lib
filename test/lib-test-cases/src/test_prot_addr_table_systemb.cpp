/*
 * Protocol tests of PID_TABLE (23) of the address table object (index 1) of SYSTEM B (mask version 07B0h) with
 * standard frames. PID_TABLE is mandatory and read only here (3/(3), Vol 6 Profiles v02.01.01 A.2.4, p. 143, column
 * 07B0h). It holds the Group Address Table - Realisation Type 7 (KNX 03_05_01 4.16.8.2.4, Table 77 and Table 78):
 * element 0 is the current length, the element n the n-th group address of 2 octets. The content is valid in the load
 * state Loaded only and is read from the allocated segment only. The maximum number of elements is fixed.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/property_types.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

// the address table object has the fixed index 1 (KNX 03_05_03 3.9.3.3)
constexpr int ADDRESS_TABLE_OBJECT = 1;
constexpr int PID_TABLE_ID = 23;
// property_index of PID_TABLE: its position in the properties of the object (ADDR_TAB_PROPS in
// sblib/eib/systemb/properties.h), the description response holds it (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56)
constexpr int PID_TABLE_INDEX = 3;
// access byte: read level 3, no write level (3/(3) in A.2.4, the write is not implemented)
constexpr int ACCESS_READ_ONLY = 0x30;
// max_nr_of_elem: the group addresses of 2 octets behind the length field of 2 octets (Table 78) in the whole range of
// the data relative allocation 0x3700 to 0x3EFF (UserEepromSYSTEMB::ALLOCATION_START, ALLOCATION_END):
// (2048 - 2) / 2 = 1023, sent as upper 4 bit and lower octet (KNX 03_05_01 4.16.8.2.4, fixed in the device)
constexpr int ALLOCATION_RANGE = 0x3F00 - 0x3700;
constexpr int LENGTH_FIELD_SIZE = 2;
constexpr int GROUP_ADDRESS_SIZE = 2;
constexpr int OCTET_VALUES = 256;
constexpr int ADDRESS_MAX_ELEMENTS = (ALLOCATION_RANGE - LENGTH_FIELD_SIZE) / GROUP_ADDRESS_SIZE;
constexpr int ADDRESS_MAX_HIGH = ADDRESS_MAX_ELEMENTS / OCTET_VALUES;
constexpr int ADDRESS_MAX_LOW = ADDRESS_MAX_ELEMENTS % OCTET_VALUES;

// element 0: the current length (2 octets)
static Telegrams telAddressCount(const int seq, const int count)
{
    return telegrams(
        telValueReadAt(seq, ADDRESS_TABLE_OBJECT, PID_TABLE_ID, 1, 0x00),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6, ADDRESS_TABLE_OBJECT,
            PID_TABLE_ID, 0x10, 0x00, 0x00, count}),
        telAckRx(seq));
}
// one group address with the start index start
static Telegrams telAddressRead(const int seq, const int start, const int addrHigh, const int addrLow)
{
    return telegrams(
        telValueReadAt(seq, ADDRESS_TABLE_OBJECT, PID_TABLE_ID, 1, start),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6, ADDRESS_TABLE_OBJECT,
            PID_TABLE_ID, 0x10, start, addrHigh, addrLow}),
        telAckRx(seq));
}
static Telegrams telAddressReadRejected(const int seq, const int start)
{
    return telegrams(
        telValueReadAt(seq, ADDRESS_TABLE_OBJECT, PID_TABLE_ID, 1, start),
        telValueResponseNeg(seq, ADDRESS_TABLE_OBJECT, PID_TABLE_ID, start));
}
// the property description: PDT_UNSIGNED_INT (Table 77), the fixed maximum number of elements, read only
static Telegrams telAddressDesc(const int seq)
{
    return telegrams(
        telDescRead(seq, ADDRESS_TABLE_OBJECT, PID_TABLE_ID),
        tel(TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(seq), 0xD9, ADDRESS_TABLE_OBJECT,
            PID_TABLE_ID, PID_TABLE_INDEX, PDT_UNSIGNED_INT, ADDRESS_MAX_HIGH, ADDRESS_MAX_LOW, ACCESS_READ_ONLY}),
        telAckRx(seq));
}
// a write of the group address 1 is rejected (negative response, KNX 03_03_07 3.4.4.2)
static Telegrams telAddressWriteRejected(const int seq)
{
    return telegrams(
        tel(TEL_RX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7, ADDRESS_TABLE_OBJECT,
            PID_TABLE_ID, 0x10, 0x01, 0x11, 0x05}),
        telAckTx(seq),
        telValueResponseNeg(seq, ADDRESS_TABLE_OBJECT, PID_TABLE_ID, 0x01));
}

// A segment of 8 octets at 0x3700 holds (8 - 2) / 2 = 3 group addresses. The table head with the length lenLow is
// written with A_Memory_Write in Loading (the memory address 0x0500 is 0x3700), followed by the group addresses
// 0801h, 0802h and 0803h.
static Telegrams telLoadAddressTable(const int s, const int lenLow)
{
    return telegrams(
        telStartLoading(s, ADDRESS_TABLE_OBJECT),
        telAlloc(s + 1, ADDRESS_TABLE_OBJECT, 0x00, 0x08, 0x00, 0x00, 0x02),
        telTableReference(s + 2, ADDRESS_TABLE_OBJECT, 0x37, 0x00),
        telMemoryWrite8(s + 3, 0x05, 0x00, 0x00, lenLow, 0x08, 0x01, 0x08, 0x02, 0x08, 0x03));
}

// Without a table PID_TABLE has no elements. In Loading the content is not valid yet, in Loaded the elements are read
// from the table up to the last one. A write is rejected. After the Unload the table has no elements any more. The
// maximum number of elements does not change.
static Telegrams addressTableTelegrams = telegrams(
    telConnect(),
    telAddressCount(0, 0x00),
    telAddressReadRejected(1, 0x01),
    telAddressDesc(2),
    telLoadAddressTable(3, 0x03),
    telAddressCount(7, 0x00),
    telAddressReadRejected(8, 0x01),
    telLoadEvent(9, ADDRESS_TABLE_OBJECT, 0x02, 0x01),
    telAddressCount(10, 0x03),
    telAddressRead(11, 0x01, 0x08, 0x01),
    telAddressRead(12, 0x03, 0x08, 0x03), // the last element of the segment
    telAddressReadRejected(13, 0x04),
    telAddressWriteRejected(14),
    telAddressRead(15, 0x01, 0x08, 0x01),
    telAddressDesc(16),
    telLoadEvent(17, ADDRESS_TABLE_OBJECT, 0x04, 0x00),
    telAddressCount(18, 0x00),
    telAddressReadRejected(19, 0x01),
    tel(END, 0, 0, 0, nullptr, {0}));

// A table head with 5 group addresses in a segment of 8 octets (at most 3): the length is limited to the segment, the
// elements behind the segment are not read
static Telegrams inconsistentHeadTelegrams = telegrams(
    telConnect(),
    telLoadAddressTable(0, 0x05),
    telLoadEvent(4, ADDRESS_TABLE_OBJECT, 0x02, 0x01),
    telAddressCount(5, 0x03),
    telAddressRead(6, 0x03, 0x08, 0x03),
    telAddressReadRejected(7, 0x04),
    telAddressReadRejected(8, 0x05),
    tel(END, 0, 0, 0, nullptr, {0}));

// An empty device without an allocated segment: the description has the fixed maximum (not 0, KNX 03_03_07 3.4.3.1),
// element 0 is 0 and the elements from 1 on do not exist
static Telegrams emptyDeviceTelegrams = telegrams(
    telConnect(),
    telAddressDesc(0),
    telAddressCount(1, 0x00),
    telAddressReadRejected(2, 0x01),
    telAddressReadRejected(3, 0xFF),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseAddressTable =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the address table object",
                        addressTableTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseInconsistentHead =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the address table with an inconsistent table head",
                        inconsistentHeadTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseEmptyDevice =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the address table of an empty device",
                        emptyDeviceTelegrams.data(), systemBSetupVerifyMode, nullptr);

TEST_CASE("SYSTEM B PID_TABLE of the address table object", "[protocol][addr-table]")
{
    executeTest(BCU_07B0, &testCaseAddressTable);
    executeTest(BCU_07B0, &testCaseInconsistentHead);
    executeTest(BCU_07B0, &testCaseEmptyDevice);
}
