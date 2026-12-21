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

#include <catch.hpp> // If possible, include catch.hpp as last header

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

// bit 7 of the type octet: the property can be written
#define WRITE_ENABLE (0x80)
// access byte: read level in the high nibble, write level in the low nibble. All properties have the read level 3.
// Read only "3/x" and "(3/x)" have the write level 0 here, "3/3", "(3/3)" and "3/(3)" of a writable property the
// write level 3 (Vol 6 Profiles v02.01.01 A.1.2.1 Table 3, p. 134).
#define ACCESS_RO (0x30)
#define ACCESS_RW (0x33)
// PID_RUN_STATE_CONTROL of the application program 1 is "(3/3)" in column 07B0h (A.2.6, p. 146): optional, and if
// implemented, it must be writable, recommended write level 3 (Table 3 does not allow "read only" for "(m/n)").
// Its type is PDT_CONTROL, PDT_UNSIGNED_CHAR is for the masks 0020h and 0701h only (KNX 03_05_01 4.24.2.1 note 94).

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

// the last two parameters of the _ELEMS variants are max_nr_of_elem (upper 4 bit, lower octet), the other properties
// have 1 element
#define TEL_DESC_BY_ID_ELEMS(seq, obj, pid, type, access, elemsHigh, elems) \
    TEL_DESC_READ(seq, obj, pid), \
    {TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, TPCI_DATA(seq), 0xD9, obj, pid, 0x00, type, \
                              elemsHigh, elems, access}}, \
    TEL_ACK_RX(seq)
#define TEL_DESC_BY_ID(seq, obj, pid, type, access) TEL_DESC_BY_ID_ELEMS(seq, obj, pid, type, access, 0x00, 0x01)
// selected by the index, the property id is sent by the device (property id 0 in the request)
#define TEL_DESC_BY_INDEX_ELEMS(seq, obj, pid, index, type, access, elemsHigh, elems) \
    {TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD8, obj, 0x00, index}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, TPCI_DATA(seq), 0xD9, obj, pid, index, type, \
                              elemsHigh, elems, access}}, \
    TEL_ACK_RX(seq)
#define TEL_DESC_BY_INDEX(seq, obj, pid, index, type, access) \
    TEL_DESC_BY_INDEX_ELEMS(seq, obj, pid, index, type, access, 0x00, 0x01)

// Object 1, address table (Vol 6 Profiles A.2.4, column 07B0h): by property id, then by property index
static Telegram descriptionObject1Telegrams[] =
{
    TEL_CONNECT,
    TEL_DESC_BY_ID(0, 1, 0x01, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_ID(1, 1, 0x05, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_ID(2, 1, 0x07, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_ID(3, 1, 0x1B, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_ID(4, 1, 0x1C, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    TEL_DESC_BY_INDEX(5, 1, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_INDEX(6, 1, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_INDEX(7, 1, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_INDEX(8, 1, 0x1B, 3, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_INDEX(9, 1, 0x1C, 4, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    {END, 0, 0, 0, nullptr, {0}}
};

// Object 2, association table (Vol 6 Profiles A.2.5, column 07B0h): by property id, then by property index.
// PID_TABLE is read only (format 1, PDT_GENERIC_04), its maximum number of elements is fixed and does not
// depend on an allocated segment: (0x3F00 - 0x3700 - 2) / 4 = 511.
static Telegram descriptionObject2Telegrams[] =
{
    TEL_CONNECT,
    TEL_DESC_BY_ID(0, 2, 0x01, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_ID(1, 2, 0x05, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_ID(2, 2, 0x07, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_ID_ELEMS(3, 2, 0x17, PDT_GENERIC_04, ACCESS_RO, 0x01, 0xFF), // PID_TABLE, 511 elements
    TEL_DESC_BY_ID(4, 2, 0x1B, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_ID(5, 2, 0x1C, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    TEL_DESC_BY_INDEX(6, 2, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_INDEX(7, 2, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_INDEX(8, 2, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_INDEX_ELEMS(9, 2, 0x17, 3, PDT_GENERIC_04, ACCESS_RO, 0x01, 0xFF), // PID_TABLE, 511 elements
    TEL_DESC_BY_INDEX(10, 2, 0x1B, 4, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_INDEX(11, 2, 0x1C, 5, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    {END, 0, 0, 0, nullptr, {0}}
};

// Object 3, group object table (Vol 6 Profiles A.2.8, column 07B0h): by property id, then by property index
static Telegram descriptionObject3Telegrams[] =
{
    TEL_CONNECT,
    TEL_DESC_BY_ID(0, 3, 0x01, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_ID(1, 3, 0x05, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_ID(2, 3, 0x07, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_ID(3, 3, 0x1B, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_ID(4, 3, 0x1C, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    TEL_DESC_BY_INDEX(5, 3, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_INDEX(6, 3, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_INDEX(7, 3, 0x07, 2, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_INDEX(8, 3, 0x1B, 3, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_INDEX(9, 3, 0x1C, 4, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    {END, 0, 0, 0, nullptr, {0}}
};

// Object 4, application program 1 (Vol 6 Profiles A.2.6, column 07B0h): by property id, then by property index
static Telegram descriptionObject4Telegrams[] =
{
    TEL_CONNECT,
    TEL_DESC_BY_ID(0, 4, 0x01, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_ID(1, 4, 0x05, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_ID(2, 4, 0x06, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_RUN_STATE_CONTROL
    TEL_DESC_BY_ID(3, 4, 0x07, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_ID(4, 4, 0x0D, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    TEL_DESC_BY_ID(5, 4, 0x10, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    TEL_DESC_BY_ID_ELEMS(6, 4, 0x1B, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW, 0x00, 3), // PID_MCB_TABLE, 3 elements
    TEL_DESC_BY_ID(7, 4, 0x1C, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    TEL_DESC_BY_INDEX(8, 4, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_INDEX(9, 4, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_INDEX(10, 4, 0x06, 2, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_RUN_STATE_CONTROL
    TEL_DESC_BY_INDEX(11, 4, 0x07, 3, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_INDEX(12, 4, 0x0D, 4, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    TEL_DESC_BY_INDEX(13, 4, 0x10, 5, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    TEL_DESC_BY_INDEX_ELEMS(14, 4, 0x1B, 6, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW, 0x00, 3), // PID_MCB_TABLE, 3
    TEL_DESC_BY_INDEX(15, 4, 0x1C, 7, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    {END, 0, 0, 0, nullptr, {0}}
};

// Object 5, application program 2 (Vol 6 Profiles A.2.6 and A.2.7, column 07B0h): by property id, then by property
// index. PID_RUN_STATE_CONTROL is "3/(3)" in A.2.7 and read only here, the minimum implementation of KNX 03_05_01
// 4.24.2.1.
static Telegram descriptionObject5Telegrams[] =
{
    TEL_CONNECT,
    TEL_DESC_BY_ID(0, 5, 0x01, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_ID(1, 5, 0x05, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_ID(2, 5, 0x06, PDT_CONTROL, ACCESS_RO), // PID_RUN_STATE_CONTROL
    TEL_DESC_BY_ID(3, 5, 0x07, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_ID(4, 5, 0x0D, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    TEL_DESC_BY_ID(5, 5, 0x10, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    TEL_DESC_BY_ID(6, 5, 0x1B, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_ID(7, 5, 0x1C, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    TEL_DESC_BY_INDEX(8, 5, 0x01, 0, PDT_UNSIGNED_INT, ACCESS_RO), // PID_OBJECT_TYPE
    TEL_DESC_BY_INDEX(9, 5, 0x05, 1, PDT_CONTROL | WRITE_ENABLE, ACCESS_RW), // PID_LOAD_STATE_CONTROL
    TEL_DESC_BY_INDEX(10, 5, 0x06, 2, PDT_CONTROL, ACCESS_RO), // PID_RUN_STATE_CONTROL
    TEL_DESC_BY_INDEX(11, 5, 0x07, 3, PDT_UNSIGNED_LONG, ACCESS_RO), // PID_TABLE_REFERENCE
    TEL_DESC_BY_INDEX(12, 5, 0x0D, 4, PDT_GENERIC_05 | WRITE_ENABLE, ACCESS_RW), // PID_PROGRAM_VERSION
    TEL_DESC_BY_INDEX(13, 5, 0x10, 5, PDT_UNSIGNED_CHAR | WRITE_ENABLE, ACCESS_RW), // PID_PEI_TYPE
    TEL_DESC_BY_INDEX(14, 5, 0x1B, 6, PDT_GENERIC_08 | WRITE_ENABLE, ACCESS_RW), // PID_MCB_TABLE
    TEL_DESC_BY_INDEX(15, 5, 0x1C, 7, PDT_ENUM8, ACCESS_RO), // PID_ERROR_CODE
    {END, 0, 0, 0, nullptr, {0}}
};

#define DESCRIPTION_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
DESCRIPTION_TEST_CASE(testCaseObject1, "SYSTEM B description of the address table object", descriptionObject1Telegrams);
DESCRIPTION_TEST_CASE(testCaseObject2, "SYSTEM B description of the association table object",
                      descriptionObject2Telegrams);
DESCRIPTION_TEST_CASE(testCaseObject3, "SYSTEM B description of the group object table object",
                      descriptionObject3Telegrams);
DESCRIPTION_TEST_CASE(testCaseObject4, "SYSTEM B description of the application program 1 object",
                      descriptionObject4Telegrams);
DESCRIPTION_TEST_CASE(testCaseObject5, "SYSTEM B description of the application program 2 object",
                      descriptionObject5Telegrams);

TEST_CASE("SYSTEM B property description of the interface objects 1 to 5", "[protocol][property-description][systemB]")
{
    executeTest(BCU_07B0, &testCaseObject1);
    executeTest(BCU_07B0, &testCaseObject2);
    executeTest(BCU_07B0, &testCaseObject3);
    executeTest(BCU_07B0, &testCaseObject4);
    executeTest(BCU_07B0, &testCaseObject5);
}
