/*
 * Protocol tests of PID_TABLE (23) of the association table object (index 2) of SYSTEM B (mask version 07B0h) with
 * standard frames. PID_TABLE is read only (3/(3), Vol 6 Profiles A.2.5) in format 1 (KNX 03_05_01 4.17.5.2.5,
 * Table 82): element 0 is the number of associations, the element n holds the n-th association with TSAP and ASAP of
 * 2 octets each. The content is valid in the load state Loaded only and is read from the allocated segment only. The
 * maximum number of elements is fixed. More than 2 elements in one response need long APDUs, see
 * test_prot_memory_lf.cpp.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"
#include <sblib/eib/userEepromSYSTEMB.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

constexpr uint8_t PID_TABLE_TEST = 0x17;
// property_index of PID_TABLE: its position in the properties of the object (ASSOC_TAB_PROPS in
// sblib/eib/systemb/properties.h), the description response holds it (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56)
constexpr int PID_TABLE_INDEX = 3;
// max_nr_of_elem of PID_TABLE: the associations of 4 octets behind the length field of 2 octets in the whole allocation
// range (UserEepromSYSTEMB::ALLOCATION_START up to ALLOCATION_END)
constexpr int ALLOCATION_RANGE = UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START;
constexpr int LENGTH_FIELD_SIZE = 2;
constexpr int ASSOCIATION_SIZE = 4;
constexpr int OCTET_VALUES = 256;
constexpr int ASSOC_MAX_ELEMENTS = (ALLOCATION_RANGE - LENGTH_FIELD_SIZE) / ASSOCIATION_SIZE;
constexpr uint8_t ASSOC_MAX_HIGH = ASSOC_MAX_ELEMENTS / OCTET_VALUES;
constexpr uint8_t ASSOC_MAX_LOW = ASSOC_MAX_ELEMENTS % OCTET_VALUES;

// the ETS writes the table with the verify mode, a write is answered with the written data
// element 0: the current number of associations (2 octets)
static Telegrams telAssocCount(const int seq, const int n)
{
    return telegrams(
        telValueReadAt(seq, 2, PID_TABLE_TEST, 1, 0x00),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6, 0x02, PID_TABLE_TEST,
            0x10,
        0x00, 0x00, n}),
        telAckRx(seq));
}
// one association with the start index start
static Telegrams telAssocRead(const int seq, const int start, const int t0, const int t1, const int a0, const int a1)
{
    return telegrams(
        telValueReadAt(seq, 2, PID_TABLE_TEST, 1, start),
        tel(TEL_TX, 16, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x69, tpciData(seq), 0xD6, 0x02, PID_TABLE_TEST,
            0x10,
        start, t0, t1, a0, a1}),
        telAckRx(seq));
}
static Telegrams telAssocReadRejected(const int seq, const int count, const int start)
{
    return telegrams(
        telValueReadAt(seq, 2, PID_TABLE_TEST, count, start), telValueResponseNeg(seq, 2, PID_TABLE_TEST, start));
}
// the property description of PID_TABLE with the fixed maximum number of elements
static Telegrams telAssocDesc(const int seq)
{
    return telegrams(
        telDescRead(seq, 2, PID_TABLE_TEST),
        tel(TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(seq), 0xD9, 0x02, PID_TABLE_TEST,
            PID_TABLE_INDEX,
        PDT_GENERIC_04, ASSOC_MAX_HIGH, ASSOC_MAX_LOW, ACCESS_RO}),
        telAckRx(seq));
}

// The table of 3 associations (TSAP 1/ASAP 1, TSAP 2/ASAP 3, TSAP 1/ASAP 2) in a segment of 16 octets at 0x3700,
// written with A_Memory_Write in Loading: the segment holds (16 - 2) / 4 = 3 elements
static Telegrams telLoadAssocTable(const int s)
{
    return telegrams(
        telStartLoading((s) + 0, 2), telAlloc((s) + 1, 2, 0x00, 0x10, 0x00, 0x00, 0x02),
        telTableReference((s) + 2, 2, 0x37, 0x00),
        telMemoryWrite8((s) + 3, 0x05, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02),
        telMemoryWrite8((s) + 4, 0x05, 0x08, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00));
}

// Without a table PID_TABLE has no elements: element 0 is 0, element 1 does not exist. In Loading the content is not
// valid yet, in Loaded the elements are read from the table. After the Unload the table has no elements any more. The
// maximum number of elements does not change.
static Telegrams associationTableTelegrams = telegrams(
    telConnect(),
    telAssocCount(0, 0x00),
    telAssocReadRejected(1, 1, 0x01),
    telAssocDesc(2),
    telLoadAssocTable(3),
    telAssocCount(8, 0x00),
    telAssocReadRejected(9, 1, 0x01),
    telAssocDesc(10),
    telLoadEvent(11, 2, 0x02, 0x01),
    telAssocCount(12, 0x03),
    telAssocRead(13, 0x01, 0x00, 0x01, 0x00, 0x01),
    telAssocRead(14, 0x02, 0x00, 0x02, 0x00, 0x03),
    telAssocRead(15, 0x03, 0x00, 0x01, 0x00, 0x02),
    telAssocReadRejected(16, 1, 0x04),
    // 2 elements (8 octets) fit into a standard frame
    telValueReadAt(17, 2, PID_TABLE_TEST, 2, 0x02),
    tel(TEL_TX, 20, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, tpciData(17), 0xD6, 0x02, PID_TABLE_TEST, 0x20, 0x02,
      0x00, 0x02, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02}),
    telAckRx(17),
    telAssocReadRejected(18, 2, 0x03),
#if SBLIB_MAX_APDU_LENGTH == 15
    telAssocReadRejected(19, 3, 0x01), // 12 octets do not fit
#else
    telAssocReadRejected(19, 4, 0x01), // with long APDUs (test_prot_memory_lf.cpp) there are only 3 elements
#endif
    // element 0 with count 3 is answered with count 1 (KNX 03_03_07 3.4.4.1)
    telValueReadAt(20, 2, PID_TABLE_TEST, 3, 0x00),
    tel(TEL_TX, 14, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(20), 0xD6, 0x02, PID_TABLE_TEST, 0x10, 0x00,
      0x00, 0x03}),
    telAckRx(20),
    // read only: a write is rejected, the table is unchanged
    tel(TEL_RX, 16, 0, 0, nullptr,
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(21), 0xD7, 0x02, PID_TABLE_TEST, 0x10, 0x01,
      0x00, 0x05, 0x00, 0x05}),
    telAckTx(21), telValueResponseNeg(21, 2, PID_TABLE_TEST, 0x01),
    telAssocRead(22, 0x01, 0x00, 0x01, 0x00, 0x01),
    telLoadEvent(23, 2, 0x04, 0x00),
    telAssocCount(24, 0x00),
    telAssocReadRejected(25, 1, 0x01),
    telAssocDesc(26),
    tel(END, 0, 0, 0, nullptr, {0}));

// A table head with 5 associations in a segment of 16 octets (at most 3): the number is limited to the segment, the
// elements behind the segment are not read
static Telegrams inconsistentHeadTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 2), telAlloc(1, 2, 0x00, 0x10, 0x00, 0x00, 0x02),
    telMemoryWrite8(2, 0x05, 0x00, 0x00, 0x05, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02),
    telMemoryWrite8(3, 0x05, 0x08, 0x00, 0x03, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00),
    telLoadEvent(4, 2, 0x02, 0x01),
    telAssocCount(5, 0x03),
    telAssocRead(6, 0x03, 0x00, 0x01, 0x00, 0x02),
    telAssocReadRejected(7, 1, 0x04),
    telAssocReadRejected(8, 1, 0x05),
    tel(END, 0, 0, 0, nullptr, {0}));

// An empty device without an allocated segment, read in the order of the ETS before a download: the description has
// the fixed maximum (not 0, KNX 03_03_07 3.4.3.1), element 0 is 0 and the elements from 1 on do not exist
static Telegrams emptyDeviceTelegrams = telegrams(
    telConnect(),
    telAssocDesc(0),
    telAssocCount(1, 0x00),
    telAssocReadRejected(2, 1, 0x01),
    telAssocReadRejected(3, 2, 0x01),
    telAssocReadRejected(4, 1, 0x02),
    telAssocReadRejected(5, 1, 0xFF),
    tel(END, 0, 0, 0, nullptr, {0}));

// The application program objects have no PID_TABLE (Vol 6 Profiles A.2.6 and A.2.7, column 07B0h). The address
// table object and the group object table object: test_prot_addr_table_systemb.cpp and
// test_prot_group_object_table_systemb.cpp.
static Telegrams otherObjectsTelegrams = telegrams(
    telConnect(),
    telValueReadAt(0, 4, PID_TABLE_TEST, 1, 0x00), telValueResponseNeg(0, 4, PID_TABLE_TEST, 0x00),
    telValueReadAt(1, 5, PID_TABLE_TEST, 1, 0x00), telValueResponseNeg(1, 5, PID_TABLE_TEST, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseAssociationTable =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the association table object",
                        associationTableTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseOtherObjects =
    makeSystemBTestCase("SYSTEM B PID_TABLE of the other objects",
                        otherObjectsTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseInconsistentHead =
    makeSystemBTestCase("SYSTEM B PID_TABLE with an inconsistent table head",
                        inconsistentHeadTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseEmptyDevice =
    makeSystemBTestCase("SYSTEM B PID_TABLE of an empty device",
                        emptyDeviceTelegrams.data(), systemBSetupVerifyMode, nullptr);

TEST_CASE("SYSTEM B PID_TABLE", "[systemb][protocol][assoc-table]")
{
    executeTest(BCU_07B0, &testCaseAssociationTable);
    executeTest(BCU_07B0, &testCaseOtherObjects);
    executeTest(BCU_07B0, &testCaseInconsistentHead);
}

TEST_CASE("SYSTEM B PID_TABLE of an empty device", "[systemb][protocol][assoc-table][assoc-table-empty]")
{
    executeTest(BCU_07B0, &testCaseEmptyDevice);
}
