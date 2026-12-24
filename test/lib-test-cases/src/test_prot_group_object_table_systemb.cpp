/*
 * Protocol tests of PID_TABLE (23) of the group object table object (index 3) of SYSTEM B (mask version 07B0h) with
 * standard frames. PID_TABLE is mandatory and read only here (3/(3), Vol 6 Profiles v02.01.01 A.2.8, p. 149, column
 * 07B0h). It holds the Group Object Table - Realisation Type 7 in format 1 (KNX 03_05_01 4.18.6.2.4, Table 85 and
 * Table 86): element 0 is the current length, the element n the descriptor of the n-th group object of 2 octets
 * (Table 87). The content is valid in the load state Loaded only and is read from the allocated segment only. The
 * maximum number of elements is fixed.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/property_types.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

// the group object table object has the fixed index 3 (KNX 03_05_03 3.9.3.3)
constexpr int GROUP_OBJECT_TABLE_OBJECT = 3;
constexpr int PID_TABLE_ID = 23;
// property_index of PID_TABLE: its position in the properties of the object (GROUP_OBJECT_TAB_PROPS in
// sblib/eib/systemb/properties.h), the description response holds it (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56)
constexpr int PID_TABLE_INDEX = 3;
// access byte: read level 3, no write level (3/(3) in A.2.8, the write is not implemented)
constexpr int ACCESS_READ_ONLY = 0x30;
// max_nr_of_elem: the descriptors of 2 octets behind the length field of 2 octets (Table 86) in the whole range of the
// data relative allocation 0x3700 to 0x3EFF (UserEepromSYSTEMB::ALLOCATION_START, ALLOCATION_END):
// (2048 - 2) / 2 = 1023, sent as upper 4 bit and lower octet (KNX 03_05_01 4.18.6.2.4.1.1, fixed in the device)
constexpr int ALLOCATION_RANGE = 0x3F00 - 0x3700;
constexpr int LENGTH_FIELD_SIZE = 2;
constexpr int DESCRIPTOR_SIZE = 2;
constexpr int OCTET_VALUES = 256;
constexpr int GROUP_OBJECT_MAX_ELEMENTS = (ALLOCATION_RANGE - LENGTH_FIELD_SIZE) / DESCRIPTOR_SIZE;
constexpr int GROUP_OBJECT_MAX_HIGH = GROUP_OBJECT_MAX_ELEMENTS / OCTET_VALUES;
constexpr int GROUP_OBJECT_MAX_LOW = GROUP_OBJECT_MAX_ELEMENTS % OCTET_VALUES;

// element 0: the current length (2 octets)
static Telegrams telGroupObjectCount(const int seq, const int count)
{
    return telegrams(
        telValueReadAt(seq, GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 1, 0x00),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6,
            GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 0x10, 0x00, 0x00, count}),
        telAckRx(seq));
}
// one descriptor with the start index start
static Telegrams telGroupObjectRead(const int seq, const int start, const int flags, const int type)
{
    return telegrams(
        telValueReadAt(seq, GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 1, start),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6,
            GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 0x10, start, flags, type}),
        telAckRx(seq));
}
static Telegrams telGroupObjectReadRejected(const int seq, const int start)
{
    return telegrams(
        telValueReadAt(seq, GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 1, start),
        telValueResponseNeg(seq, GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, start));
}
// the property description: PDT_GENERIC_02 (Table 85), the fixed maximum number of elements, read only
static Telegrams telGroupObjectDesc(const int seq)
{
    return telegrams(
        telDescRead(seq, GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID),
        tel(TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(seq), 0xD9,
            GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, PID_TABLE_INDEX, PDT_GENERIC_02, GROUP_OBJECT_MAX_HIGH,
            GROUP_OBJECT_MAX_LOW, ACCESS_READ_ONLY}),
        telAckRx(seq));
}
// a write of the descriptor 1 is rejected (negative response, KNX 03_03_07 3.4.4.2)
static Telegrams telGroupObjectWriteRejected(const int seq)
{
    return telegrams(
        tel(TEL_RX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7,
            GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 0x10, 0x01, 0x5C, 0x07}),
        telAckTx(seq),
        telValueResponseNeg(seq, GROUP_OBJECT_TABLE_OBJECT, PID_TABLE_ID, 0x01));
}

// A segment of 8 octets at 0x3700 holds (8 - 2) / 2 = 3 descriptors. The table head with the length lenLow is written
// with A_Memory_Write in Loading (the memory address 0x0500 is 0x3700), followed by the descriptors 1C00h, 1C07h and
// 1D0Fh: communication, read and write enable, no transmit enable and no "Value Read on initialisation" (Table 87),
// the priorities system, system and normal, the types 1 bit, 1 octet and 5 octets (Table 88).
static Telegrams telLoadGroupObjectTable(const int s, const int lenLow)
{
    return telegrams(
        telStartLoading(s, GROUP_OBJECT_TABLE_OBJECT),
        telAlloc(s + 1, GROUP_OBJECT_TABLE_OBJECT, 0x00, 0x08, 0x00, 0x00, 0x02),
        telTableReference(s + 2, GROUP_OBJECT_TABLE_OBJECT, 0x37, 0x00),
        telMemoryWrite8(s + 3, 0x05, 0x00, 0x00, lenLow, 0x1C, 0x00, 0x1C, 0x07, 0x1D, 0x0F));
}

// Without a table PID_TABLE has no elements. In Loading the content is not valid yet, in Loaded the elements are read
// from the table up to the last one. A write is rejected. After the Unload the table has no elements any more. The
// maximum number of elements does not change.
static Telegrams groupObjectTableTelegrams = telegrams(
    telConnect(),
    telGroupObjectCount(0, 0x00),
    telGroupObjectReadRejected(1, 0x01),
    telGroupObjectDesc(2),
    telLoadGroupObjectTable(3, 0x03),
    telGroupObjectCount(7, 0x00),
    telGroupObjectReadRejected(8, 0x01),
    telLoadEvent(9, GROUP_OBJECT_TABLE_OBJECT, 0x02, 0x01),
    telGroupObjectCount(10, 0x03),
    telGroupObjectRead(11, 0x01, 0x1C, 0x00),
    telGroupObjectRead(12, 0x03, 0x1D, 0x0F), // the last element of the segment
    telGroupObjectReadRejected(13, 0x04),
    telGroupObjectWriteRejected(14),
    telGroupObjectRead(15, 0x01, 0x1C, 0x00),
    telGroupObjectDesc(16),
    telLoadEvent(17, GROUP_OBJECT_TABLE_OBJECT, 0x04, 0x00),
    telGroupObjectCount(18, 0x00),
    telGroupObjectReadRejected(19, 0x01),
    tel(END, 0, 0, 0, nullptr, {0}));

// A table head with 5 descriptors in a segment of 8 octets (at most 3): the length is limited to the segment, the
// elements behind the segment are not read
static Telegrams inconsistentHeadTelegrams = telegrams(
    telConnect(),
    telLoadGroupObjectTable(0, 0x05),
    telLoadEvent(4, GROUP_OBJECT_TABLE_OBJECT, 0x02, 0x01),
    telGroupObjectCount(5, 0x03),
    telGroupObjectRead(6, 0x03, 0x1D, 0x0F),
    telGroupObjectReadRejected(7, 0x04),
    telGroupObjectReadRejected(8, 0x05),
    tel(END, 0, 0, 0, nullptr, {0}));

// An empty device without an allocated segment: the description has the fixed maximum (not 0, KNX 03_03_07 3.4.3.1),
// element 0 is 0 and the elements from 1 on do not exist
static Telegrams emptyDeviceTelegrams = telegrams(
    telConnect(),
    telGroupObjectDesc(0),
    telGroupObjectCount(1, 0x00),
    telGroupObjectReadRejected(2, 0x01),
    telGroupObjectReadRejected(3, 0xFF),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseGroupObjectTable =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the group object table object",
                        groupObjectTableTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseInconsistentHead =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the group object table with an inconsistent table head",
                        inconsistentHeadTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseEmptyDevice =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the group object table of an empty device",
                        emptyDeviceTelegrams.data(), systemBSetupVerifyMode, nullptr);

TEST_CASE("SYSTEM B PID_TABLE of the group object table object", "[protocol][group-object-table]")
{
    executeTest(BCU_07B0, &testCaseGroupObjectTable);
    executeTest(BCU_07B0, &testCaseInconsistentHead);
    executeTest(BCU_07B0, &testCaseEmptyDevice);
}
