/*
 * Protocol tests of PID_MCB_TABLE (27) of the interface objects 1 to 5 of SYSTEM B (mask version 07B0h) with standard
 * frames: the elements of KNX 03_05_01 4.2.27 Table 12 (8 octets each), 1 element for the objects 1, 2, 3 and 5 and 3
 * for the application program 1 (object 4). A write takes effect in the load state Loading only (4.2.27) and carries
 * exactly count elements (03_03_07 3.4.4.2). Accesses with count > 1 need long APDUs, see test_prot_memory_lf.cpp.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

constexpr uint8_t PID_MCB = 0x1B;

static Telegrams telMcbWriteRejected(const int seq, const int obj, const int start, const int d0, const int d1,
                                     const int d2, const int d3, const int d4, const int d5, const int d6, const int d7)
{
    return telegrams(
        telMcbWrite(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7), telValueResponseNeg(seq, obj, PID_MCB, start));
}
// element 0 holds the current number of elements (03_03_07 3.4.4.1)
static Telegrams telMcbElements(const int seq, const int obj, const int count)
{
    return telegrams(
        telValueReadAt(seq, obj, PID_MCB, 1, 0x00),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6, obj, PID_MCB, 0x10,
            0x00,
        0x00, count}),
        telAckRx(seq));
}

// The application program 1 in Loading: every element is written and read alone. The element 1 keeps the size of
// the segment (0x20), the elements 2 and 3 are stored with all their octets. Element 0 holds 3, element 4 does not
// exist. The three elements together (24 octets) do not fit into a frame with an APDU of 15 octets (03_03_07
// 3.4.4.1), with long APDUs they do (test_prot_memory_lf.cpp). Nothing here is an interpretation: in Loading no CRC
// is calculated, so the sizes of the elements 2 and 3 (larger than the segment) are only stored. Their effect on the
// CRC on Loaded is the interpretation in the test case "current behaviour: subsegments outside of the segment" below.
static Telegrams singleElementTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telMcbWriteEcho(2, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    telMcbWriteEcho(3, 4, 0x02, 0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22),
    telMcbWriteEcho(4, 4, 0x03, 0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44),
    telMcbRead(5, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    telMcbRead(6, 4, 0x02, 0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22),
    telMcbRead(7, 4, 0x03, 0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44),
    telMcbElements(8, 4, 0x03),
    telValueReadAt(9, 4, PID_MCB, 1, 0x04), telValueResponseNeg(9, 4, PID_MCB, 0x04),
    telMcbWriteRejected(10, 4, 0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
#if SBLIB_MAX_APDU_LENGTH == 15
    telValueReadAt(11, 4, PID_MCB, 3, 0x01), telValueResponseNeg(11, 4, PID_MCB, 0x01),
#else
    // with long APDUs the 24 octets fit (test_prot_memory_lf.cpp), 4 elements from element 1 do not exist
    telValueReadAt(11, 4, PID_MCB, 4, 0x01), telValueResponseNeg(11, 4, PID_MCB, 0x01),
#endif
    // the size of the segment is unchanged, the next table is allocated behind it
    telTableReference(12, 4, 0x37, 0x00),
    telMcbRead(13, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    telStartLoading(14, 3), telAlloc(15, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telTableReference(16, 3, 0x37, 0x20),
    tel(END, 0, 0, 0, nullptr, {0}));

// The objects 1, 2, 3 and 5 have one element: element 1 is written in Loading, element 0 holds 1 and element 2 does
// not exist
static Telegrams telOneElement(const int seq, const int obj)
{
    return telegrams(
        telStartLoading(seq, obj), telAlloc((seq) + 1, obj, 0x00, 0x08, 0x00, 0x00, 0x02),
        telMcbWriteEcho((seq) + 2, obj, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x30 + (obj), 0x00, 0x00),
        telMcbRead((seq) + 3, obj, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x30 + (obj), 0x00, 0x00),
        telMcbElements((seq) + 4, obj, 0x01),
        telMcbWriteRejected((seq) + 5, obj, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
        telValueReadAt((seq) + 6, obj, PID_MCB, 1, 0x02), telValueResponseNeg((seq) + 6, obj, PID_MCB, 0x02));
}

static Telegrams oneElementTelegrams = telegrams(
    telConnect(),
    telOneElement(0, 1),
    telOneElement(7, 2),
    telOneElement(14, 3),
    telOneElement(21, 5),
    tel(END, 0, 0, 0, nullptr, {0}));

// Writing outside of Loading has no effect (KNX 03_05_01 4.2.27): rejected in Unloaded, Loaded and Error, the
// stored element is unchanged. The element 2 of the object 4 is not touched by the load events and keeps its value.
static Telegrams outsideLoadingTelegrams = telegrams(
    telConnect(),
    // Unloaded
    telMcbWriteRejected(0, 4, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telMcbRead(1, 4, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    // Loading
    telStartLoading(2, 4), telAlloc(3, 4, 0x00, 0x08, 0x00, 0x00, 0x02),
    telMcbWriteEcho(4, 4, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x33, 0x00, 0x00),
    // Loaded: the CRC of each element is calculated, the subsegment of the element 2 lies behind the segment of 8
    // octets and gets the CRC 0 (current behaviour, see the test case "subsegments outside of the segment"), the
    // other octets stay as written
    telLoadEvent(5, 4, 0x02, LOAD_STATE_LOADED),
    telMcbWriteRejected(6, 4, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telMcbRead(7, 4, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x33, 0x00, 0x00),
    // Error: Additional Load Controls other than the data relative allocation in Loaded (Table 94), here an absolute
    // data segment (type 00h)
    telValueWrite10(8, 4, 0x05, 0x03, 0x00, 0x37, 0x00, 0x00, 0x08, 0x00, 0x03, 0x00, 0x00),
    telValueResponse1(8, 4, 0x05, LOAD_STATE_ERROR),
    telMcbWriteRejected(9, 4, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telMcbRead(10, 4, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x33, 0x00, 0x00),
    // the other objects in Unloaded
    telMcbWriteRejected(11, 1, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telMcbWriteRejected(12, 5, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    tel(END, 0, 0, 0, nullptr, {0}));

// The data of a write are exactly count elements of 8 octets (03_03_07 3.4.4.2): 7, 9 and 10 octets with count 1
// are rejected in Loading, the element is unchanged. Count 0 and start index 0 are rejected, too.
static Telegrams telMcbWriteN(const int seq, const int obj, const int start, const std::initializer_list<int> data)
{
    std::vector<int> octets = {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7, obj, PID_MCB, 0x10, start};
    octets.insert(octets.end(), data.begin(), data.end());
    Telegram request = tel(TEL_RX, 12 + static_cast<int>(data.size()), 0, 0, nullptr, {});
    std::copy(octets.begin(), octets.end(), request.bytes);
    return telegrams(request, telAckTx(seq), telValueResponseNeg(seq, obj, PID_MCB, start));
}

static Telegrams lengthTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telMcbWriteN(2, 4, 0x02, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07}),
    telMcbWriteN(3, 4, 0x02, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09}),
    telMcbWriteN(4, 4, 0x01, {0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00, 0x00, 0x00}),
    tel(TEL_RX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(5), 0xD7, 0x04, PID_MCB, 0x00, 0x02,
                              0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}),
    telAckTx(5), telValueResponseNeg(5, 4, PID_MCB, 0x02),
    telMcbWriteRejected(6, 4, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telMcbRead(7, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00),
    telMcbRead(8, 4, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    telMcbElements(9, 4, 0x03),
    tel(END, 0, 0, 0, nullptr, {0}));

// Reading element 0 with count 3 is answered with count 1 and the number of elements (03_03_07 3.4.4.1)
static Telegrams elementCountTelegrams = telegrams(
    telConnect(),
    telValueReadAt(0, 4, PID_MCB, 3, 0x00),
    tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(0), 0xD6, 0x04, PID_MCB, 0x10, 0x00,
                              0x00, 0x03}),
    telAckRx(0),
    tel(END, 0, 0, 0, nullptr, {0}));

// A write of the element 1 in Loading with the size of a subsegment (0x0A of the segment 0x20) does not change the
// size of the allocated segment: the next table is allocated behind the application program 1 at 0x3720
static Telegrams subsegmentSizeTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telTableReference(2, 4, 0x37, 0x00),
    telMcbWriteEcho(3, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00),
    telStartLoading(4, 3), telAlloc(5, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telTableReference(6, 3, 0x37, 0x20),
    tel(END, 0, 0, 0, nullptr, {0}));

// The Unload clears all elements of the MCB, also the elements 2 and 3 that the ETS wrote in Loading, so that their
// sizes do not count for the subsegments of the next download
static Telegrams unloadTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telMcbWriteEcho(2, 4, 0x02, 0x00, 0x00, 0x00, 0x10, 0x01, 0x32, 0x11, 0x22),
    telMcbWriteEcho(3, 4, 0x03, 0x00, 0x00, 0x00, 0x08, 0x01, 0x32, 0x33, 0x44),
    telLoadEvent(4, 4, 0x02, LOAD_STATE_LOADED),
    telLoadEvent(5, 4, 0x04, 0x00),
    telMcbRead(6, 4, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    telMcbRead(7, 4, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    telMcbRead(8, 4, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// The element 1 holds the size of a subsegment: the segment 0x20 of the application program 1 (filled with AAh) is
// divided into the subsegments 0x0A and 0x16, the element 3 is not used. On Loaded each element gets the CRC16 of
// its subsegment (0E76h over 10 x AAh, 28D1h over 22 x AAh), the unused element the CRC 0. The next table goes
// behind the segment, and after an Unload the application program 1 gets its old place 0x3700 again, below the next
// table.
static Telegrams subsegmentCrcTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x01, 0xAA, 0x02),
    telMcbWriteEcho(2, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00),
    telMcbWriteEcho(3, 4, 0x02, 0x00, 0x00, 0x00, 0x16, 0x01, 0x32, 0x00, 0x00),
    telMcbWriteEcho(4, 4, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34),
    telLoadEvent(5, 4, 0x02, LOAD_STATE_LOADED),
    telMcbRead(6, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x0E, 0x76),
    telMcbRead(7, 4, 0x02, 0x00, 0x00, 0x00, 0x16, 0x01, 0x32, 0x28, 0xD1),
    telMcbRead(8, 4, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    telStartLoading(9, 3), telAlloc(10, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telTableReference(11, 3, 0x37, 0x20),
    telLoadEvent(12, 4, 0x04, 0x00),
    telStartLoading(13, 4), telAlloc(14, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telTableReference(15, 4, 0x37, 0x00),
    telStartLoading(16, 5), telAlloc(17, 5, 0x00, 0x08, 0x00, 0x00, 0x02),
    telTableReference(18, 5, 0x37, 0x30),
    tel(END, 0, 0, 0, nullptr, {0}));

// A subsegment that does not end within the allocated segment gets the CRC 0 (current behaviour): the element 1
// covers 0x10 of the 0x20 octets (CRC16 45D5h over 16 x AAh), the element 2 with 0x20 octets would end at 0x3730
static Telegrams subsegmentBeyondTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x01, 0xAA, 0x02),
    telMcbWriteEcho(2, 4, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x32, 0x00, 0x00),
    telMcbWriteEcho(3, 4, 0x02, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x55, 0x66),
    telLoadEvent(4, 4, 0x02, LOAD_STATE_LOADED),
    telMcbRead(5, 4, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x32, 0x45, 0xD5),
    telMcbRead(6, 4, 0x02, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    telMcbRead(7, 4, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// The access byte of the objects 1 to 3 is the lowest access level 33h after the allocation, also a failed one, and
// after the Unload (KNX 03_05_01 4.16.8.2.6, 4.17.5.2.6, 4.18.6.2.5). An access written by the ETS in Loading stays.
// The application programs keep their access (0 here).
static Telegrams accessTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAlloc(1, 1, 0x00, 0x08, 0x00, 0x00, 0x02),
    telMcbRead(2, 1, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x33, 0x00, 0x00),
    telMcbWriteEcho(3, 1, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x32, 0x00, 0x00),
    telLoadEvent(4, 1, 0x04, 0x00),
    telMcbRead(5, 1, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x33, 0x00, 0x00),
    telStartLoading(6, 2),
    telAlloc(7, 2, ALLOCATION_TOO_LARGE_HIGH, ALLOCATION_TOO_LARGE_LOW, 0x00, 0x00, LOAD_STATE_ERROR),
    telMcbRead(8, 2, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x33, 0x00, 0x00),
    telStartLoading(9, 3), telAlloc(10, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telMcbRead(11, 3, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x33, 0x00, 0x00),
    telStartLoading(12, 4), telAlloc(13, 4, 0x00, 0x10, 0x00, 0x00, 0x02),
    telMcbRead(14, 4, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00),
    telStartLoading(15, 5), telAlloc(16, 5, 0x00, 0x10, 0x00, 0x00, 0x02),
    telMcbRead(17, 5, 0x01, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseSingleElement =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE single elements of the application program 1",
                        singleElementTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseOneElement =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE objects with one element",
                        oneElementTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseOutsideLoading =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE write outside of Loading",
                        outsideLoadingTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseLength =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE write with a wrong length",
                        lengthTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseElementCount =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE number of elements",
                        elementCountTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseSubsegmentSize =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE element 1 with a subsegment size",
                        subsegmentSizeTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseUnload =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE Unload clears all elements",
                        unloadTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseSubsegmentCrc =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE CRC of the subsegments",
                        subsegmentCrcTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseSubsegmentBeyond =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE subsegment beyond the segment",
                        subsegmentBeyondTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseAccess =
    makeSystemBTestCase("SYSTEM B PID_MCB_TABLE access of the tables", accessTelegrams.data(), systemBSetup, nullptr);

TEST_CASE("SYSTEM B PID_MCB_TABLE", "[systemb][protocol][mcb-table]")
{
    executeTest(BCU_07B0, &testCaseSingleElement);
    executeTest(BCU_07B0, &testCaseOneElement);
    executeTest(BCU_07B0, &testCaseLength);
    executeTest(BCU_07B0, &testCaseElementCount);
    executeTest(BCU_07B0, &testCaseSubsegmentSize);
    executeTest(BCU_07B0, &testCaseUnload);
    executeTest(BCU_07B0, &testCaseSubsegmentCrc);
    executeTest(BCU_07B0, &testCaseAccess);
}

// Current behaviour, the spec leaves it open: KNX 03_05_01 4.2.27.1.2 (p. 39) calculates the CRC over the memory
// content of the segment and says nothing about a subsegment that lies outside of it. The library gives such a
// subsegment the CRC 0. The case with the writes outside of Loading is here too, because it reads that CRC 0 back in
// Loaded.
TEST_CASE("SYSTEM B PID_MCB_TABLE current behaviour: subsegments outside of the segment",
          "[protocol][mcb-table][systemb][interpretation]")
{
    executeTest(BCU_07B0, &testCaseOutsideLoading);
    executeTest(BCU_07B0, &testCaseSubsegmentBeyond);
}
