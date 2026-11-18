/*
 * Protocol tests of PID_MCB_TABLE (27) of the interface objects 1 to 5 of SYSTEM B (mask version 07B0h) with standard
 * frames: the elements of KNX 03_05_01 4.2.27 Table 12 (8 octets each), 1 element for the objects 1, 2, 3 and 5 and 3
 * for the application program 1 (object 4). A write takes effect in the load state Loading only (4.2.27) and carries
 * exactly count elements (03_03_07 3.4.4.2). Accesses with count > 1 need long APDUs, see test_prot_memory_lf.cpp.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

#define PID_MCB (0x1B)
#define LOAD_STATE_LOADED (0x01)
#define LOAD_STATE_ERROR (0x03)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

#define TEL_MCB_WRITE_REJECTED(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7) \
    TEL_MCB_WRITE(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7), TEL_VALUE_RESPONSE_NEG(seq, obj, PID_MCB, start)
// element 0 holds the current number of elements (03_03_07 3.4.4.1)
#define TEL_MCB_ELEMENTS(seq, obj, count) \
    TEL_VALUE_READ_AT(seq, obj, PID_MCB, 1, 0x00), \
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(seq), 0xD6, obj, PID_MCB, 0x10, 0x00, \
                              0x00, count}}, \
    TEL_ACK_RX(seq)

// The application program 1 in Loading: every element is written and read alone. The element 1 keeps the size of
// the segment (0x20), the elements 2 and 3 are stored with all their octets. Element 0 holds 3, element 4 does not
// exist, and the three elements together (24 octets) do not fit into a standard frame (03_03_07 3.4.4.1).
static Telegram singleElementTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_MCB_WRITE_ECHO(2, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    TEL_MCB_WRITE_ECHO(3, 4, 0x02, 0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22),
    TEL_MCB_WRITE_ECHO(4, 4, 0x03, 0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44),
    TEL_MCB_READ(5, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    TEL_MCB_READ(6, 4, 0x02, 0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22),
    TEL_MCB_READ(7, 4, 0x03, 0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44),
    TEL_MCB_ELEMENTS(8, 4, 0x03),
    TEL_VALUE_READ_AT(9, 4, PID_MCB, 1, 0x04), TEL_VALUE_RESPONSE_NEG(9, 4, PID_MCB, 0x04),
    TEL_MCB_WRITE_REJECTED(10, 4, 0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
#if SBLIB_MAX_APDU_LENGTH == 15
    TEL_VALUE_READ_AT(11, 4, PID_MCB, 3, 0x01), TEL_VALUE_RESPONSE_NEG(11, 4, PID_MCB, 0x01),
#else
    // with long APDUs the 24 octets fit (test_prot_memory_lf.cpp), 4 elements from element 1 do not exist
    TEL_VALUE_READ_AT(11, 4, PID_MCB, 4, 0x01), TEL_VALUE_RESPONSE_NEG(11, 4, PID_MCB, 0x01),
#endif
    // the size of the segment is unchanged, the next table is allocated behind it
    TEL_TABLE_REFERENCE(12, 4, 0x37, 0x00),
    TEL_MCB_READ(13, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x32, 0x00, 0x00),
    TEL_START_LOADING(14, 3), TEL_ALLOC(15, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(16, 3, 0x37, 0x20),
    {END, 0, 0, 0, nullptr, {0}}
};

// The objects 1, 2, 3 and 5 have one element: element 1 is written in Loading, element 0 holds 1 and element 2 does
// not exist
#define TEL_ONE_ELEMENT(seq, obj) \
    TEL_START_LOADING(seq, obj), TEL_ALLOC((seq) + 1, obj, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_MCB_WRITE_ECHO((seq) + 2, obj, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x30 + (obj), 0x00, 0x00), \
    TEL_MCB_READ((seq) + 3, obj, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x30 + (obj), 0x00, 0x00), \
    TEL_MCB_ELEMENTS((seq) + 4, obj, 0x01), \
    TEL_MCB_WRITE_REJECTED((seq) + 5, obj, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08), \
    TEL_VALUE_READ_AT((seq) + 6, obj, PID_MCB, 1, 0x02), TEL_VALUE_RESPONSE_NEG((seq) + 6, obj, PID_MCB, 0x02)

static Telegram oneElementTelegrams[] =
{
    TEL_CONNECT,
    TEL_ONE_ELEMENT(0, 1),
    TEL_ONE_ELEMENT(7, 2),
    TEL_ONE_ELEMENT(14, 3),
    TEL_ONE_ELEMENT(21, 5),
    {END, 0, 0, 0, nullptr, {0}}
};

// Writing outside of Loading has no effect (KNX 03_05_01 4.2.27): rejected in Unloaded, Loaded and Error, the
// stored element is unchanged. The element 2 of the object 4 is not touched by the load events and keeps its value.
static Telegram outsideLoadingTelegrams[] =
{
    TEL_CONNECT,
    // Unloaded
    TEL_MCB_WRITE_REJECTED(0, 4, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    TEL_MCB_READ(1, 4, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    // Loading
    TEL_START_LOADING(2, 4), TEL_ALLOC(3, 4, 0x00, 0x08, 0x00, 0x00, 0x02),
    TEL_MCB_WRITE_ECHO(4, 4, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x33, 0x00, 0x00),
    // Loaded: the CRC of each element is calculated, the subsegment of the element 2 lies behind the segment of 8
    // octets and gets the CRC 0, the other octets stay as written
    TEL_LOAD_EVENT(5, 4, 0x02, LOAD_STATE_LOADED),
    TEL_MCB_WRITE_REJECTED(6, 4, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    TEL_MCB_READ(7, 4, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x33, 0x00, 0x00),
    // Error: Additional Load Controls in Loaded (Table 94)
    TEL_LOAD_ADDITIONAL(8, 4, LOAD_STATE_ERROR),
    TEL_MCB_WRITE_REJECTED(9, 4, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    TEL_MCB_READ(10, 4, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x33, 0x00, 0x00),
    // the other objects in Unloaded
    TEL_MCB_WRITE_REJECTED(11, 1, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    TEL_MCB_WRITE_REJECTED(12, 5, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    {END, 0, 0, 0, nullptr, {0}}
};

// The data of a write are exactly count elements of 8 octets (03_03_07 3.4.4.2): 7, 9 and 10 octets with count 1
// are rejected in Loading, the element is unchanged. Count 0 and start index 0 are rejected, too.
#define TEL_MCB_WRITE_N(seq, obj, start, n, ...) \
    {TEL_RX, 12 + (n), 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, PID_MCB, 0x10, \
                                    start, __VA_ARGS__}}, \
    TEL_ACK_TX(seq), TEL_VALUE_RESPONSE_NEG(seq, obj, PID_MCB, start)

static Telegram lengthTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_MCB_WRITE_N(2, 4, 0x02, 7, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07),
    TEL_MCB_WRITE_N(3, 4, 0x02, 9, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09),
    TEL_MCB_WRITE_N(4, 4, 0x01, 10, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00, 0x00, 0x00),
    {TEL_RX, 20, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(5), 0xD7, 0x04, PID_MCB, 0x00, 0x02,
                              0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}},
    TEL_ACK_TX(5), TEL_VALUE_RESPONSE_NEG(5, 4, PID_MCB, 0x02),
    TEL_MCB_WRITE_REJECTED(6, 4, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    TEL_MCB_READ(7, 4, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00),
    TEL_MCB_READ(8, 4, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_MCB_ELEMENTS(9, 4, 0x03),
    {END, 0, 0, 0, nullptr, {0}}
};

// Reading element 0 with count 3 is answered with count 1 and the number of elements (03_03_07 3.4.4.1)
static Telegram elementCountTelegrams[] =
{
    TEL_CONNECT,
    TEL_VALUE_READ_AT(0, 4, PID_MCB, 3, 0x00),
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(0), 0xD6, 0x04, PID_MCB, 0x10, 0x00,
                              0x00, 0x03}},
    TEL_ACK_RX(0),
    {END, 0, 0, 0, nullptr, {0}}
};

// A write of the element 1 in Loading with the size of a subsegment (0x0A of the segment 0x20) does not change the
// size of the allocated segment: the next table is allocated behind the application program 1 at 0x3720
static Telegram subsegmentSizeTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(2, 4, 0x37, 0x00),
    TEL_MCB_WRITE_ECHO(3, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00),
    TEL_START_LOADING(4, 3), TEL_ALLOC(5, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(6, 3, 0x37, 0x20),
    {END, 0, 0, 0, nullptr, {0}}
};

// The Unload clears all elements of the MCB, also the elements 2 and 3 that the ETS wrote in Loading, so that their
// sizes do not count for the subsegments of the next download
static Telegram unloadTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_MCB_WRITE_ECHO(2, 4, 0x02, 0x00, 0x00, 0x00, 0x10, 0x01, 0x32, 0x11, 0x22),
    TEL_MCB_WRITE_ECHO(3, 4, 0x03, 0x00, 0x00, 0x00, 0x08, 0x01, 0x32, 0x33, 0x44),
    TEL_LOAD_EVENT(4, 4, 0x02, LOAD_STATE_LOADED),
    TEL_LOAD_EVENT(5, 4, 0x04, 0x00),
    TEL_MCB_READ(6, 4, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_MCB_READ(7, 4, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_MCB_READ(8, 4, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

#define MCB_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, NULL, tc_setup, NULL, NULL, NULL, TELEGRAMS}
MCB_TEST_CASE(testCaseSingleElement, "SYSTEM B PID_MCB_TABLE single elements of the application program 1",
              singleElementTelegrams);
MCB_TEST_CASE(testCaseOneElement, "SYSTEM B PID_MCB_TABLE objects with one element", oneElementTelegrams);
MCB_TEST_CASE(testCaseOutsideLoading, "SYSTEM B PID_MCB_TABLE write outside of Loading", outsideLoadingTelegrams);
MCB_TEST_CASE(testCaseLength, "SYSTEM B PID_MCB_TABLE write with a wrong length", lengthTelegrams);
MCB_TEST_CASE(testCaseElementCount, "SYSTEM B PID_MCB_TABLE number of elements", elementCountTelegrams);
MCB_TEST_CASE(testCaseSubsegmentSize, "SYSTEM B PID_MCB_TABLE element 1 with a subsegment size",
              subsegmentSizeTelegrams);
MCB_TEST_CASE(testCaseUnload, "SYSTEM B PID_MCB_TABLE Unload clears all elements", unloadTelegrams);

TEST_CASE("SYSTEM B PID_MCB_TABLE", "[protocol][mcb-table]")
{
    executeTest(BCU_07B0, &testCaseSingleElement);
    executeTest(BCU_07B0, &testCaseOneElement);
    executeTest(BCU_07B0, &testCaseOutsideLoading);
    executeTest(BCU_07B0, &testCaseLength);
    executeTest(BCU_07B0, &testCaseElementCount);
    executeTest(BCU_07B0, &testCaseSubsegmentSize);
    executeTest(BCU_07B0, &testCaseUnload);
}
