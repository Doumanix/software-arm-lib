/*
 * Protocol tests of the property description of the interface objects 1 to 5 of SYSTEM B (mask version 07B0h): the
 * access byte (KNX Spec 06 Profiles A.2.4 to A.2.8, column 07B0h, coding 03_04_01 4.3.2.2 and Table 1) and the type,
 * PID_ERROR_CODE is a PDT_ENUM8 (03_05_01 4.2.28). Every property of the five objects is read by its id and by its
 * index.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/property_types.h>
#include "prot_systemb_telegrams.h"
#include <sblib/eib/userEepromSYSTEMB.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

// access byte: read level in the high nibble, write level in the low nibble. All properties have the read level 3.
// Read only "3/x" and "(3/x)" have the write level 0 here, "3/3", "(3/3)" and "3/(3)" of a writable property the
// write level 3 (Vol 6 Profiles v02.01.01 A.1.2.1 Table 3, p. 134).
// PID_RUN_STATE_CONTROL of the application program 1 is "(3/3)" in column 07B0h (A.2.6, p. 146): optional, and if
// implemented, it must be writable, recommended write level 3 (Table 3 does not allow "read only" for "(m/n)").
// Its type is PDT_CONTROL, PDT_UNSIGNED_CHAR is for the masks 0020h and 0701h only (KNX 03_05_01 4.24.2.1 note 94).

// the last two parameters of the _ELEMS variants are max_nr_of_elem (upper 4 bit, lower octet), the other properties
// have 1 element
static Telegrams telDescByIdElems(const int seq, const int obj, const int pid, const int index, const int type,
                                  const int access, const int elemsHigh, const int elems)
{
    return telegrams(
        telDescRead(seq, obj, pid),
        tel(TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(seq), 0xD9, obj, pid, index, type,
        elemsHigh, elems, access}),
        telAckRx(seq));
}
static Telegrams telDescById(const int seq, const int obj, const int pid, const int index, const int type,
                             const int access)
{
    return telegrams(
        telDescByIdElems(seq, obj, pid, index, type, access, 0x00, 0x01));
}
// Selected by the id, the response holds the correct property_index (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56): the
// requests by id ask in the order of the properties of the object, so the index is the sequence number; the
// requests by index below confirm it.
// selected by the index, the property id is sent by the device (property id 0 in the request)
static Telegrams telDescByIndexElems(const int seq, const int obj, const int pid, const int index, const int type,
                                     const int access, const int elemsHigh, const int elems)
{
    return telegrams(
        tel(TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD8, obj, 0x00, index}),
        telAckTx(seq),
        tel(TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(seq), 0xD9, obj, pid, index, type,
        elemsHigh, elems, access}),
        telAckRx(seq));
}
static Telegrams telDescByIndex(const int seq, const int obj, const int pid, const int index, const int type,
                                const int access)
{
    return telegrams(
        telDescByIndexElems(seq, obj, pid, index, type, access, 0x00, 0x01));
}

// max_nr_of_elem of PID_TABLE of the tables 1 to 3: the entries behind the length field of 2 octets in the whole
// range of the data relative allocation (UserEepromSYSTEMB::ALLOCATION_START up to ALLOCATION_END), sent as upper 4
// bit and lower octet (KNX 03_03_07 v02.01.01 3.4.3.1)
constexpr int ALLOCATION_RANGE = UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START;
constexpr int LENGTH_FIELD_SIZE = 2;
constexpr int TWO_OCTET_ENTRY_SIZE = 2;
constexpr int FOUR_OCTET_ENTRY_SIZE = 4;
constexpr int OCTET_VALUES = 256;
constexpr int TWO_OCTET_ENTRIES = (ALLOCATION_RANGE - LENGTH_FIELD_SIZE) / TWO_OCTET_ENTRY_SIZE;
constexpr int FOUR_OCTET_ENTRIES = (ALLOCATION_RANGE - LENGTH_FIELD_SIZE) / FOUR_OCTET_ENTRY_SIZE;
constexpr int TWO_OCTET_MAX_HIGH = TWO_OCTET_ENTRIES / OCTET_VALUES;
constexpr int TWO_OCTET_MAX_LOW = TWO_OCTET_ENTRIES % OCTET_VALUES;
constexpr int FOUR_OCTET_MAX_HIGH = FOUR_OCTET_ENTRIES / OCTET_VALUES;
constexpr int FOUR_OCTET_MAX_LOW = FOUR_OCTET_ENTRIES % OCTET_VALUES;

// Object 1, address table (Vol 6 Profiles A.2.4, column 07B0h): by property id, then by property index.
// PID_TABLE is read only (PDT_UNSIGNED_INT, KNX 03_05_01 4.16.8.2.4 Table 77), its maximum number of elements is
// fixed and does not depend on an allocated segment: (range of the allocation - 2) / 2.
static Telegrams descriptionObject1Telegrams = telegrams(
    telConnect(),
    telDescById(0, 1, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescById(1, 1, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescById(2, 1, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIdElems(3, 1, 0x17, 3, PDT_UNSIGNED_INT, ACCESS_RO, TWO_OCTET_MAX_HIGH, TWO_OCTET_MAX_LOW), // PID_TABLE
    telDescById(4, 1, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescById(5, 1, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    telDescByIndex(6, 1, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescByIndex(7, 1, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescByIndex(8, 1, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIndexElems(9, 1, 0x17, 3, PDT_UNSIGNED_INT, ACCESS_RO, TWO_OCTET_MAX_HIGH, TWO_OCTET_MAX_LOW), // PID_TABLE
    telDescByIndex(10, 1, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescByIndex(11, 1, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    tel(END, 0, 0, 0, nullptr, {0}));

// Object 2, association table (Vol 6 Profiles A.2.5, column 07B0h): by property id, then by property index.
// PID_TABLE is read only (format 1, PDT_GENERIC_04), its maximum number of elements is fixed and does not
// depend on an allocated segment: (range of the allocation - 2) / 4.
static Telegrams descriptionObject2Telegrams = telegrams(
    telConnect(),
    telDescById(0, 2, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescById(1, 2, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescById(2, 2, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIdElems(3, 2, 0x17, 3, PDT_GENERIC_04, ACCESS_RO, FOUR_OCTET_MAX_HIGH, FOUR_OCTET_MAX_LOW), // PID_TABLE
    telDescById(4, 2, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescById(5, 2, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    telDescByIndex(6, 2, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescByIndex(7, 2, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescByIndex(8, 2, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIndexElems(9, 2, 0x17, 3, PDT_GENERIC_04, ACCESS_RO, FOUR_OCTET_MAX_HIGH, FOUR_OCTET_MAX_LOW), // PID_TABLE
    telDescByIndex(10, 2, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescByIndex(11, 2, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    tel(END, 0, 0, 0, nullptr, {0}));

// Object 3, group object table (Vol 6 Profiles A.2.8, column 07B0h): by property id, then by property index.
// PID_TABLE is read only (format 1, PDT_GENERIC_02, KNX 03_05_01 4.18.6.2.4 Table 85), its maximum number of
// elements is fixed and does not depend on an allocated segment: (range of the allocation - 2) / 2.
static Telegrams descriptionObject3Telegrams = telegrams(
    telConnect(),
    telDescById(0, 3, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescById(1, 3, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescById(2, 3, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIdElems(3, 3, 0x17, 3, PDT_GENERIC_02, ACCESS_RO, TWO_OCTET_MAX_HIGH, TWO_OCTET_MAX_LOW), // PID_TABLE
    telDescById(4, 3, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescById(5, 3, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    telDescByIndex(6, 3, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescByIndex(7, 3, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescByIndex(8, 3, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIndexElems(9, 3, 0x17, 3, PDT_GENERIC_02, ACCESS_RO, TWO_OCTET_MAX_HIGH, TWO_OCTET_MAX_LOW), // PID_TABLE
    telDescByIndex(10, 3, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescByIndex(11, 3, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    tel(END, 0, 0, 0, nullptr, {0}));

// Object 4, application program 1 (Vol 6 Profiles A.2.6, column 07B0h): by property id, then by property index
static Telegrams descriptionObject4Telegrams = telegrams(
    telConnect(),
    telDescById(0, 4, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescById(1, 4, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescById(2, 4, 0x06, 2, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_RUN_STATE_CONTROL
    telDescById(3, 4, 0x07, 3, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescById(4, 4, 0x0D, 4, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    telDescById(5, 4, 0x10, 5, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    telDescByIdElems(6, 4, 0x1B, 6, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW, 0x00, 3), // PID_MCB_TABLE, 3 elements
    telDescById(7, 4, 0x1C, 7, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    telDescByIndex(8, 4, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescByIndex(9, 4, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescByIndex(10, 4, 0x06, 2, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_RUN_STATE_CONTROL
    telDescByIndex(11, 4, 0x07, 3, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIndex(12, 4, 0x0D, 4, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    telDescByIndex(13, 4, 0x10, 5, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    telDescByIndexElems(14, 4, 0x1B, 6, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW, 0x00, 3), // PID_MCB_TABLE, 3
    telDescByIndex(15, 4, 0x1C, 7, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    tel(END, 0, 0, 0, nullptr, {0}));

// Object 5, application program 2 (Vol 6 Profiles A.2.6 and A.2.7, column 07B0h): by property id, then by property
// index. PID_RUN_STATE_CONTROL is "3/(3)" in A.2.7 and read only here, the minimum implementation of KNX 03_05_01
// 4.24.2.1.
static Telegrams descriptionObject5Telegrams = telegrams(
    telConnect(),
    telDescById(0, 5, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescById(1, 5, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescById(2, 5, 0x06, 2, PDT_CONTROL, ACCESS_RO), // PID_RUN_STATE_CONTROL
    telDescById(3, 5, 0x07, 3, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescById(4, 5, 0x0D, 4, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    telDescById(5, 5, 0x10, 5, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    telDescById(6, 5, 0x1B, 6, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescById(7, 5, 0x1C, 7, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    telDescByIndex(8, 5, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    telDescByIndex(9, 5, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    telDescByIndex(10, 5, 0x06, 2, PDT_CONTROL, ACCESS_RO), // PID_RUN_STATE_CONTROL
    telDescByIndex(11, 5, 0x07, 3, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    telDescByIndex(12, 5, 0x0D, 4, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    telDescByIndex(13, 5, 0x10, 5, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    telDescByIndex(14, 5, 0x1B, 6, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    telDescByIndex(15, 5, 0x1C, 7, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseObject1 = makeSystemBTestCase("SYSTEM B description of the address table object",
                                                       descriptionObject1Telegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseObject2 = makeSystemBTestCase("SYSTEM B description of the association table object",
                                                       descriptionObject2Telegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseObject3 = makeSystemBTestCase("SYSTEM B description of the group object table object",
                                                       descriptionObject3Telegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseObject4 = makeSystemBTestCase("SYSTEM B description of the application program 1 object",
                                                       descriptionObject4Telegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseObject5 = makeSystemBTestCase("SYSTEM B description of the application program 2 object",
                                                       descriptionObject5Telegrams.data(), systemBSetup, nullptr);

TEST_CASE("SYSTEM B property description of the interface objects 1 to 5", "[protocol][property-description][systemb]")
{
    executeTest(BCU_07B0, &testCaseObject1);
    executeTest(BCU_07B0, &testCaseObject2);
    executeTest(BCU_07B0, &testCaseObject3);
    executeTest(BCU_07B0, &testCaseObject4);
    executeTest(BCU_07B0, &testCaseObject5);
}
