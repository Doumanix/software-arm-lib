/*
 * Protocol tests of PID_ERROR_CODE (28) of the interface objects 1 to 5 of SYSTEM B (mask version 07B0h): the error
 * code 6 (insufficient non volatile memory, DPT_ErrorClass_System, KNX Spec 03_07_02 20.011) is set when the data
 * relative allocation does not fit (03_05_03 3.5.1.3) and reset to 0 when the object leaves the load state Error
 * (03_05_01 4.2.28).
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

#define PID_ERROR_CODE_TEST (0x1C)
#define LOAD_STATE_ERROR (0x03)
#define ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY (0x06)

// the property is read only (3/x in Vol 6 A.2.4 to A.2.8) and a PDT_UNSIGNED_CHAR (alt. of PDT_ENUM8, 03_05_01 4.2.28),
// the interface objects 1 to 5 keep the access byte of the base class (50h for a read only property)
#define PDT_UNSIGNED_CHAR_RO (0x02)
#define ACCESS_OTHER_RO (0x50)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

#define TEL_ERROR_CODE(seq, obj, code) TEL_VALUE_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_VALUE_RESPONSE_1(seq, obj, PID_ERROR_CODE_TEST, code)
#define TEL_ERROR_CODE_DESC(seq, obj) TEL_DESC_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_DESC_RESPONSE(seq, obj, PID_ERROR_CODE_TEST, PDT_UNSIGNED_CHAR_RO, 1, ACCESS_OTHER_RO)
// negative response of a property value service: no elements, start index 1
#define TEL_VALUE_NEGATIVE(seq, obj, pid) \
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, TPCI_DATA(seq), 0xD6, obj, pid, 0x00, 0x01}}, \
    TEL_ACK_RX(seq)

// description and the default after start: no error in all five objects
static Telegram descriptionTelegrams[] =
{
    TEL_CONNECT,
    TEL_ERROR_CODE_DESC(0, 1), TEL_ERROR_CODE_DESC(1, 2), TEL_ERROR_CODE_DESC(2, 3), TEL_ERROR_CODE_DESC(3, 4),
    TEL_ERROR_CODE_DESC(4, 5),
    TEL_ERROR_CODE(5, 1, 0x00), TEL_ERROR_CODE(6, 2, 0x00), TEL_ERROR_CODE(7, 3, 0x00), TEL_ERROR_CODE(8, 4, 0x00),
    TEL_ERROR_CODE(9, 5, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// The allocation of the group object table (object 3) does not fit into the 2048 octets: load state Error, table
// address 0 and the error code only in this object. The write of the property is rejected, Start Loading does not
// leave Error, Unload does and resets the error code, a following allocation that fits keeps it at 0.
static Telegram overflowTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC(1, 1, 0x00, 0x08, 0x00, 0x00, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC(3, 3, 0x09, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_LOAD_STATE(4, 3, LOAD_STATE_ERROR),
    TEL_TABLE_REFERENCE(5, 3, 0x00, 0x00),
    TEL_ERROR_CODE(6, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(7, 1, 0x00), TEL_ERROR_CODE(8, 2, 0x00), TEL_ERROR_CODE(9, 4, 0x00), TEL_ERROR_CODE(10, 5, 0x00),
    TEL_TABLE_REFERENCE(11, 1, 0x37, 0x00),
    TEL_VALUE_WRITE_1(12, 3, PID_ERROR_CODE_TEST, 0x00), TEL_VALUE_NEGATIVE(12, 3, PID_ERROR_CODE_TEST),
    TEL_ERROR_CODE(13, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(14, 3, 0x01, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(15, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(16, 3, 0x04, 0x00),
    TEL_ERROR_CODE(17, 3, 0x00),
    TEL_START_LOADING(18, 3), TEL_ALLOC(19, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_ERROR_CODE(20, 3, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// every object gets its own code: the overflow of the object 5 does not touch the object 4 and vice versa
static Telegram overflowOtherObjectsTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 5), TEL_ALLOC(1, 5, 0x09, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(2, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(3, 4, 0x00), TEL_ERROR_CODE(4, 1, 0x00),
    TEL_START_LOADING(5, 1), TEL_ALLOC(6, 1, 0x09, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(7, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(8, 5, 0x04, 0x00),
    TEL_ERROR_CODE(9, 5, 0x00), TEL_ERROR_CODE(10, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    {END, 0, 0, 0, nullptr, {0}}
};

// The limits come from UserEepromSYSTEMB. The sizes and addresses of the telegrams are 16 bit values here.
static constexpr uint32_t ALLOC_START = UserEepromSYSTEMB::allocationStart;
static constexpr uint32_t ALLOC_RANGE = UserEepromSYSTEMB::allocationEnd - UserEepromSYSTEMB::allocationStart;
static_assert(UserEepromSYSTEMB::allocationEnd <= 0xFFFF, "addresses of the test do not fit into 16 bit");
#define SIZE_H(n) (((n) >> 8) & 0xFF)
#define SIZE_L(n) ((n) & 0xFF)
// the first segment of the layout of the tests below: the object 1 at the start of the allocation range
#define SEGMENT_FIRST (0x10)

#define TEL_ALLOC_SIZE(seq, obj, size, state) \
    TEL_ALLOC(seq, obj, SIZE_H(size), SIZE_L(size), 0x00, 0x00, state)
#define TEL_TABLE_REFERENCE_AT(seq, obj, addr) TEL_TABLE_REFERENCE(seq, obj, SIZE_H(addr), SIZE_L(addr))
// PID_MCB_TABLE with the size in the octets 2..5 and the CRC 0, as long as the table was never loaded completely
#define TEL_MCB_SIZE_AT(seq, obj, size) TEL_MCB_SIZE_CRC(seq, obj, SIZE_H(size), SIZE_L(size), 0x00, 0x00)

// Reallocation of an existing segment that does not fit any more. An empty range gives the layout without a doubt:
// the first allocation of the object 1 is the lowest gap (allocation start), the one of the object 3 follows behind
// it (lowestFreeAddress() finds no gap below). The object 1 is not the topmost segment any more, so the new segment
// of a larger size does not stay at its base but goes behind all segments (allocatedEnd() of the other tables). One
// octet more than the range behind the two segments has: no room, reference 0, MCB size 0, code 6 only in the
// object 1. The segment of the object 3 stays untouched.
static constexpr uint32_t REALLOC_SIZE_TOO_LARGE = ALLOC_RANGE - 2 * SEGMENT_FIRST + 1;
static Telegram reallocationOverflowTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC_SIZE(1, 1, SEGMENT_FIRST, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SEGMENT_FIRST, 0x02),
    TEL_TABLE_REFERENCE_AT(4, 1, ALLOC_START), TEL_TABLE_REFERENCE_AT(5, 3, ALLOC_START + SEGMENT_FIRST),
    TEL_START_LOADING(6, 1), TEL_ALLOC_SIZE(7, 1, REALLOC_SIZE_TOO_LARGE, LOAD_STATE_ERROR),
    TEL_LOAD_STATE(8, 1, LOAD_STATE_ERROR),
    TEL_TABLE_REFERENCE_AT(9, 1, 0), TEL_MCB_SIZE_AT(10, 1, 0),
    TEL_ERROR_CODE(11, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(12, 3, 0x00),
    TEL_TABLE_REFERENCE_AT(13, 3, ALLOC_START + SEGMENT_FIRST), TEL_MCB_SIZE_AT(14, 3, SEGMENT_FIRST),
    TEL_LOAD_STATE(15, 3, 0x02),
    {END, 0, 0, 0, nullptr, {0}}
};

// Limit of the range: behind the segment of the object 1 the object 3 gets the rest up to allocationEnd. "Fits exactly"
// is a success without an error code, the table is at the end of the first segment. One octet more is an error.
static constexpr uint32_t SIZE_FITS_EXACTLY = ALLOC_RANGE - SEGMENT_FIRST;
static Telegram boundaryFitsTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC_SIZE(1, 1, SEGMENT_FIRST, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SIZE_FITS_EXACTLY, 0x02),
    TEL_LOAD_STATE(4, 3, 0x02), TEL_TABLE_REFERENCE_AT(5, 3, ALLOC_START + SEGMENT_FIRST),
    TEL_MCB_SIZE_AT(6, 3, SIZE_FITS_EXACTLY),
    TEL_ERROR_CODE(7, 3, 0x00), TEL_ERROR_CODE(8, 1, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram boundaryOneTooMuchTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC_SIZE(1, 1, SEGMENT_FIRST, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SIZE_FITS_EXACTLY + 1, LOAD_STATE_ERROR),
    TEL_LOAD_STATE(4, 3, LOAD_STATE_ERROR), TEL_TABLE_REFERENCE_AT(5, 3, 0), TEL_MCB_SIZE_AT(6, 3, 0),
    TEL_ERROR_CODE(7, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), TEL_ERROR_CODE(8, 1, 0x00),
    TEL_TABLE_REFERENCE_AT(9, 1, ALLOC_START),
    {END, 0, 0, 0, nullptr, {0}}
};

// The whole range for one table is the other limit: it fits exactly (object 4), one octet more does not (object 5)
static Telegram boundaryWholeRangeTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC_SIZE(1, 4, ALLOC_RANGE, 0x02),
    TEL_ERROR_CODE(2, 4, 0x00), TEL_TABLE_REFERENCE_AT(3, 4, ALLOC_START),
    TEL_START_LOADING(4, 5), TEL_ALLOC_SIZE(5, 5, 1, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(6, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), TEL_ERROR_CODE(7, 4, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

#define ERROR_CODE_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, NULL, tc_setup, NULL, NULL, NULL, TELEGRAMS}
ERROR_CODE_TEST_CASE(testCaseDescription, "SYSTEM B PID_ERROR_CODE description and default", descriptionTelegrams);
ERROR_CODE_TEST_CASE(testCaseOverflow, "SYSTEM B PID_ERROR_CODE allocation overflow and reset", overflowTelegrams);
ERROR_CODE_TEST_CASE(testCaseOverflowOtherObjects, "SYSTEM B PID_ERROR_CODE per object",
                     overflowOtherObjectsTelegrams);
ERROR_CODE_TEST_CASE(testCaseReallocationOverflow, "SYSTEM B PID_ERROR_CODE reallocation does not fit",
                     reallocationOverflowTelegrams);
ERROR_CODE_TEST_CASE(testCaseBoundaryFits, "SYSTEM B PID_ERROR_CODE allocation fits exactly", boundaryFitsTelegrams);
ERROR_CODE_TEST_CASE(testCaseBoundaryOneTooMuch, "SYSTEM B PID_ERROR_CODE allocation one octet too much",
                     boundaryOneTooMuchTelegrams);
ERROR_CODE_TEST_CASE(testCaseBoundaryWholeRange, "SYSTEM B PID_ERROR_CODE allocation of the whole range",
                     boundaryWholeRangeTelegrams);

TEST_CASE("SYSTEM B PID_ERROR_CODE", "[protocol][error-code]")
{
    executeTest(BCU_07B0, &testCaseReallocationOverflow);
    executeTest(BCU_07B0, &testCaseBoundaryFits);
    executeTest(BCU_07B0, &testCaseBoundaryOneTooMuch);
    executeTest(BCU_07B0, &testCaseBoundaryWholeRange);
    executeTest(BCU_07B0, &testCaseDescription);
    executeTest(BCU_07B0, &testCaseOverflow);
    executeTest(BCU_07B0, &testCaseOverflowOtherObjects);
}
