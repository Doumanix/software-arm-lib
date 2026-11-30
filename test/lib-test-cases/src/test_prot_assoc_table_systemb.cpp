/*
 * Protocol tests of PID_TABLE (23) of the association table object (index 2) of SYSTEM B (mask version 07B0h) with
 * standard frames. PID_TABLE is read only (3/(3), Vol 6 Profiles A.2.5) in format 1 (KNX 03_05_01 4.17.5.2.5,
 * Table 82): element 0 is the number of associations, the element n holds the n-th association with TSAP and ASAP of
 * 2 octets each. The content is valid in the load state Loaded only and is read from the allocated segment only. The
 * maximum number of elements is fixed. More than 2 elements in one response need long APDUs, see
 * test_prot_memory_lf.cpp.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

#define PID_TABLE_TEST (0x17)
#define ACCESS_RO (0x30)
// max_nr_of_elem of PID_TABLE: the associations in the whole allocation range 0x3700-0x3EFF, (2048 - 2) / 4 = 511
#define ASSOC_MAX_HIGH (0x01)
#define ASSOC_MAX_LOW (0xFF)

// the ETS writes the table with the verify mode, a write is answered with the written data
static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
    bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
}

// element 0: the current number of associations (2 octets)
#define TEL_ASSOC_COUNT(seq, n) \
    TEL_VALUE_READ_AT(seq, 2, PID_TABLE_TEST, 1, 0x00), \
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(seq), 0xD6, 0x02, PID_TABLE_TEST, 0x10, \
                              0x00, 0x00, n}}, \
    TEL_ACK_RX(seq)
// one association with the start index start
#define TEL_ASSOC_READ(seq, start, t0, t1, a0, a1) \
    TEL_VALUE_READ_AT(seq, 2, PID_TABLE_TEST, 1, start), \
    {TEL_TX, 16, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x69, TPCI_DATA(seq), 0xD6, 0x02, PID_TABLE_TEST, 0x10, \
                              start, t0, t1, a0, a1}}, \
    TEL_ACK_RX(seq)
#define TEL_ASSOC_READ_REJECTED(seq, count, start) \
    TEL_VALUE_READ_AT(seq, 2, PID_TABLE_TEST, count, start), TEL_VALUE_RESPONSE_NEG(seq, 2, PID_TABLE_TEST, start)
// the property description of PID_TABLE with the fixed maximum number of elements
#define TEL_ASSOC_DESC(seq) \
    TEL_DESC_READ(seq, 2, PID_TABLE_TEST), \
    {TEL_TX, 15, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, TPCI_DATA(seq), 0xD9, 0x02, PID_TABLE_TEST, 0x00, \
                              PDT_GENERIC_04, ASSOC_MAX_HIGH, ASSOC_MAX_LOW, ACCESS_RO}}, \
    TEL_ACK_RX(seq)

// The table of 3 associations (TSAP 1/ASAP 1, TSAP 2/ASAP 3, TSAP 1/ASAP 2) in a segment of 16 octets at 0x3700,
// written with A_Memory_Write in Loading: the segment holds (16 - 2) / 4 = 3 elements
#define TEL_LOAD_ASSOC_TABLE(s) \
    TEL_START_LOADING((s) + 0, 2), TEL_ALLOC((s) + 1, 2, 0x00, 0x10, 0x00, 0x00, 0x02), \
    TEL_TABLE_REFERENCE((s) + 2, 2, 0x37, 0x00), \
    TEL_MEMORY_WRITE_8((s) + 3, 0x05, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02), \
    TEL_MEMORY_WRITE_8((s) + 4, 0x05, 0x08, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00)

// Without a table PID_TABLE has no elements: element 0 is 0, element 1 does not exist. In Loading the content is not
// valid yet, in Loaded the elements are read from the table. After the Unload the table has no elements any more. The
// maximum number of elements does not change.
static Telegram associationTableTelegrams[] =
{
    TEL_CONNECT,
    TEL_ASSOC_COUNT(0, 0x00),
    TEL_ASSOC_READ_REJECTED(1, 1, 0x01),
    TEL_ASSOC_DESC(2),
    TEL_LOAD_ASSOC_TABLE(3),
    TEL_ASSOC_COUNT(8, 0x00),
    TEL_ASSOC_READ_REJECTED(9, 1, 0x01),
    TEL_ASSOC_DESC(10),
    TEL_LOAD_EVENT(11, 2, 0x02, 0x01),
    TEL_ASSOC_COUNT(12, 0x03),
    TEL_ASSOC_READ(13, 0x01, 0x00, 0x01, 0x00, 0x01),
    TEL_ASSOC_READ(14, 0x02, 0x00, 0x02, 0x00, 0x03),
    TEL_ASSOC_READ(15, 0x03, 0x00, 0x01, 0x00, 0x02),
    TEL_ASSOC_READ_REJECTED(16, 1, 0x04),
    // 2 elements (8 octets) fit into a standard frame
    TEL_VALUE_READ_AT(17, 2, PID_TABLE_TEST, 2, 0x02),
    {TEL_TX, 20, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, TPCI_DATA(17), 0xD6, 0x02, PID_TABLE_TEST, 0x20, 0x02,
                              0x00, 0x02, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02}},
    TEL_ACK_RX(17),
    TEL_ASSOC_READ_REJECTED(18, 2, 0x03),
#if SBLIB_MAX_APDU_LENGTH == 15
    TEL_ASSOC_READ_REJECTED(19, 3, 0x01), // 12 octets do not fit
#else
    TEL_ASSOC_READ_REJECTED(19, 4, 0x01), // with long APDUs (test_prot_memory_lf.cpp) there are only 3 elements
#endif
    // element 0 with count 3 is answered with count 1 (KNX 03_03_07 3.4.4.1)
    TEL_VALUE_READ_AT(20, 2, PID_TABLE_TEST, 3, 0x00),
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(20), 0xD6, 0x02, PID_TABLE_TEST, 0x10, 0x00,
                              0x00, 0x03}},
    TEL_ACK_RX(20),
    // read only: a write is rejected, the table is unchanged
    {TEL_RX, 16, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(21), 0xD7, 0x02, PID_TABLE_TEST, 0x10, 0x01,
                              0x00, 0x05, 0x00, 0x05}},
    TEL_ACK_TX(21), TEL_VALUE_RESPONSE_NEG(21, 2, PID_TABLE_TEST, 0x01),
    TEL_ASSOC_READ(22, 0x01, 0x00, 0x01, 0x00, 0x01),
    TEL_LOAD_EVENT(23, 2, 0x04, 0x00),
    TEL_ASSOC_COUNT(24, 0x00),
    TEL_ASSOC_READ_REJECTED(25, 1, 0x01),
    TEL_ASSOC_DESC(26),
    {END, 0, 0, 0, nullptr, {0}}
};

// A table head with 5 associations in a segment of 16 octets (at most 3): the number is limited to the segment, the
// elements behind the segment are not read
static Telegram inconsistentHeadTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 2), TEL_ALLOC(1, 2, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_MEMORY_WRITE_8(2, 0x05, 0x00, 0x00, 0x05, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02),
    TEL_MEMORY_WRITE_8(3, 0x05, 0x08, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00),
    TEL_LOAD_EVENT(4, 2, 0x02, 0x01),
    TEL_ASSOC_COUNT(5, 0x03),
    TEL_ASSOC_READ(6, 0x03, 0x00, 0x01, 0x00, 0x02),
    TEL_ASSOC_READ_REJECTED(7, 1, 0x04),
    TEL_ASSOC_READ_REJECTED(8, 1, 0x05),
    {END, 0, 0, 0, nullptr, {0}}
};

// An empty device without an allocated segment, read in the order of the ETS before a download: the description has
// the fixed maximum (not 0, KNX 03_03_07 3.4.3.1), element 0 is 0 and the elements from 1 on do not exist
static Telegram emptyDeviceTelegrams[] =
{
    TEL_CONNECT,
    TEL_ASSOC_DESC(0),
    TEL_ASSOC_COUNT(1, 0x00),
    TEL_ASSOC_READ_REJECTED(2, 1, 0x01),
    TEL_ASSOC_READ_REJECTED(3, 2, 0x01),
    TEL_ASSOC_READ_REJECTED(4, 1, 0x02),
    TEL_ASSOC_READ_REJECTED(5, 1, 0xFF),
    {END, 0, 0, 0, nullptr, {0}}
};

// The other interface objects have no PID_TABLE
static Telegram otherObjectsTelegrams[] =
{
    TEL_CONNECT,
    TEL_VALUE_READ_AT(0, 1, PID_TABLE_TEST, 1, 0x00), TEL_VALUE_RESPONSE_NEG(0, 1, PID_TABLE_TEST, 0x00),
    TEL_VALUE_READ_AT(1, 3, PID_TABLE_TEST, 1, 0x00), TEL_VALUE_RESPONSE_NEG(1, 3, PID_TABLE_TEST, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

#define ASSOC_TABLE_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
ASSOC_TABLE_TEST_CASE(testCaseAssociationTable, "SYSTEM B PID_TABLE of the association table object",
                      associationTableTelegrams);
ASSOC_TABLE_TEST_CASE(testCaseOtherObjects, "SYSTEM B PID_TABLE of the other objects", otherObjectsTelegrams);
ASSOC_TABLE_TEST_CASE(testCaseInconsistentHead, "SYSTEM B PID_TABLE with an inconsistent table head",
                      inconsistentHeadTelegrams);
ASSOC_TABLE_TEST_CASE(testCaseEmptyDevice, "SYSTEM B PID_TABLE of an empty device", emptyDeviceTelegrams);

TEST_CASE("SYSTEM B PID_TABLE", "[protocol][assoc-table]")
{
    executeTest(BCU_07B0, &testCaseAssociationTable);
    executeTest(BCU_07B0, &testCaseOtherObjects);
    executeTest(BCU_07B0, &testCaseInconsistentHead);
}

TEST_CASE("SYSTEM B PID_TABLE of an empty device", "[protocol][assoc-table][assoc-table-empty]")
{
    executeTest(BCU_07B0, &testCaseEmptyDevice);
}
