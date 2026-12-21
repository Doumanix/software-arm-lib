/*
 * Protocol tests of PID_ERROR_CODE (28) of the interface objects 1 to 5 of SYSTEM B (mask version 07B0h): the error
 * code 6 (insufficient non volatile memory, DPT_ErrorClass_System, KNX Spec 03_07_02 20.011) is set when the data
 * relative allocation does not fit (03_05_03 3.5.1.3) and reset to 0 when the object leaves the load state Error
 * (03_05_01 4.2.28).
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
#define LoadStateError (0x03)
#define ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY (0x06)
#define ERROR_CODE_CONFIGURATION_FAULT (0x03)
#define ERROR_CODE_UNDEFINED_LOAD_COMMAND (0x0E)

// the property is read only (3/x in Vol 6 A.2.4 to A.2.8: read level 3, write level 0) and a PDT_ENUM8 (4.2.28)
#define PDT_ENUM8_RO (0x35)
#define ACCESS_ERROR_CODE_RO (0x30)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

#define TEL_ERROR_CODE(seq, obj, code) TEL_VALUE_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_VALUE_RESPONSE_1(seq, obj, PID_ERROR_CODE_TEST, code)
#define TEL_ERROR_CODE_DESC(seq, obj) TEL_DESC_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_DESC_RESPONSE(seq, obj, PID_ERROR_CODE_TEST, PDT_ENUM8_RO, 1, ACCESS_ERROR_CODE_RO)
// negative response of a property value service: no elements, start index 1
#define TEL_VALUE_NEGATIVE(seq, obj, pid) \
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, TPCI_DATA(seq), 0xD6, obj, pid, 0x00, 0x01}}, \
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
    TEL_START_LOADING(2, 3), TEL_ALLOC(3, 3, 0x09, 0x00, 0x00, 0x00, LoadStateError),
    TEL_LOAD_STATE(4, 3, LoadStateError),
    TEL_TABLE_REFERENCE(5, 3, 0x00, 0x00),
    TEL_ERROR_CODE(6, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(7, 1, 0x00), TEL_ERROR_CODE(8, 2, 0x00), TEL_ERROR_CODE(9, 4, 0x00), TEL_ERROR_CODE(10, 5, 0x00),
    TEL_TABLE_REFERENCE(11, 1, 0x37, 0x00),
    TEL_VALUE_WRITE_1(12, 3, PID_ERROR_CODE_TEST, 0x00), TEL_VALUE_NEGATIVE(12, 3, PID_ERROR_CODE_TEST),
    TEL_ERROR_CODE(13, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(14, 3, 0x01, LoadStateError),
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
    TEL_START_LOADING(0, 5), TEL_ALLOC(1, 5, 0x09, 0x00, 0x00, 0x00, LoadStateError),
    TEL_ERROR_CODE(2, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(3, 4, 0x00), TEL_ERROR_CODE(4, 1, 0x00),
    TEL_START_LOADING(5, 1), TEL_ALLOC(6, 1, 0x09, 0x00, 0x00, 0x00, LoadStateError),
    TEL_ERROR_CODE(7, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(8, 5, 0x04, 0x00),
    TEL_ERROR_CODE(9, 5, 0x00), TEL_ERROR_CODE(10, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    {END, 0, 0, 0, nullptr, {0}}
};

// The limits come from UserEepromSYSTEMB. The sizes and addresses of the telegrams are 16 bit values here.
static constexpr uint32_t ALLOC_START = UserEepromSYSTEMB::ALLOCATION_START;
static constexpr uint32_t ALLOC_RANGE = UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START;
static_assert(UserEepromSYSTEMB::ALLOCATION_END <= 0xFFFF, "addresses of the test do not fit into 16 bit");
#define SIZE_H(n) (((n) >> 8) & 0xFF)
#define SIZE_L(n) ((n) & 0xFF)
// the first segment of the layout of the tests below: the object 1 at the start of the allocation range
#define SEGMENT_FIRST (0x10)

#define TEL_ALLOC_SIZE(seq, obj, size, state) \
    TEL_ALLOC(seq, obj, SIZE_H(size), SIZE_L(size), 0x00, 0x00, state)
#define TEL_TABLE_REFERENCE_AT(seq, obj, addr) TEL_TABLE_REFERENCE(seq, obj, SIZE_H(addr), SIZE_L(addr))
// PID_MCB_TABLE with the size in the octets 2..5 and the CRC 0, as long as the table was never loaded completely
#define TEL_MCB_SIZE_AT(seq, obj, size) TEL_TABLE_MCB_SIZE_CRC(seq, obj, SIZE_H(size), SIZE_L(size), 0x00, 0x00)

// Reallocation of an existing segment (KNX 03_05_03 3.5.1.2): the device allocates the new size again at the original
// base; if it exceeds the room there, the base is set to 0 to indicate the failure. The segment is never moved. An
// empty range gives the layout without a doubt: the object 1 at the allocation start, the object 3 directly behind it.
// (b) One octet more than the segment of the object 1 does not fit below the segment of the object 3: no room,
// reference 0, MCB size 0, Error and code 6 only in the object 1. The segment of the object 3 stays untouched.
static Telegram reallocationOverflowTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC_SIZE(1, 1, SEGMENT_FIRST, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SEGMENT_FIRST, 0x02),
    TEL_TABLE_REFERENCE_AT(4, 1, ALLOC_START), TEL_TABLE_REFERENCE_AT(5, 3, ALLOC_START + SEGMENT_FIRST),
    TEL_START_LOADING(6, 1), TEL_ALLOC_SIZE(7, 1, SEGMENT_FIRST + 1, LoadStateError),
    TEL_LOAD_STATE(8, 1, LoadStateError),
    TEL_TABLE_REFERENCE_AT(9, 1, 0), TEL_MCB_SIZE_AT(10, 1, 0),
    TEL_ERROR_CODE(11, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(12, 3, 0x00),
    TEL_TABLE_REFERENCE_AT(13, 3, ALLOC_START + SEGMENT_FIRST), TEL_MCB_SIZE_AT(14, 3, SEGMENT_FIRST),
    TEL_LOAD_STATE(15, 3, 0x02),
    {END, 0, 0, 0, nullptr, {0}}
};

// (a) A larger size of the topmost segment fits at its base up to ALLOCATION_END: the object 3 keeps its base, no code.
static constexpr uint32_t REALLOC_SIZE_UP_TO_END = ALLOC_RANGE - SEGMENT_FIRST;
static Telegram reallocationTopmostLargerTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC_SIZE(1, 1, SEGMENT_FIRST, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SEGMENT_FIRST, 0x02),
    TEL_ALLOC_SIZE(4, 3, REALLOC_SIZE_UP_TO_END, 0x02),
    TEL_LOAD_STATE(5, 3, 0x02), TEL_TABLE_REFERENCE_AT(6, 3, ALLOC_START + SEGMENT_FIRST),
    TEL_MCB_SIZE_AT(7, 3, REALLOC_SIZE_UP_TO_END), TEL_ERROR_CODE(8, 3, 0x00),
    TEL_TABLE_REFERENCE_AT(9, 1, ALLOC_START), TEL_MCB_SIZE_AT(10, 1, SEGMENT_FIRST),
    {END, 0, 0, 0, nullptr, {0}}
};

// (c) The same and a smaller size fit at the base below the segment of the object 3: the object 1 keeps its base.
static Telegram reallocationSameOrSmallerTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC_SIZE(1, 1, SEGMENT_FIRST, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SEGMENT_FIRST, 0x02),
    TEL_ALLOC_SIZE(4, 1, SEGMENT_FIRST, 0x02),
    TEL_TABLE_REFERENCE_AT(5, 1, ALLOC_START), TEL_MCB_SIZE_AT(6, 1, SEGMENT_FIRST),
    TEL_ALLOC_SIZE(7, 1, SEGMENT_FIRST / 2, 0x02),
    TEL_LOAD_STATE(8, 1, 0x02), TEL_TABLE_REFERENCE_AT(9, 1, ALLOC_START), TEL_MCB_SIZE_AT(10, 1, SEGMENT_FIRST / 2),
    TEL_ERROR_CODE(11, 1, 0x00),
    TEL_TABLE_REFERENCE_AT(12, 3, ALLOC_START + SEGMENT_FIRST), TEL_MCB_SIZE_AT(13, 3, SEGMENT_FIRST),
    {END, 0, 0, 0, nullptr, {0}}
};

// Limit of the range: behind the segment of the object 1 the object 3 gets the rest up to ALLOCATION_END. "Fits
// exactly" is a success without an error code, the table is at the end of the first segment. One octet more is an
// error.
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
    TEL_START_LOADING(2, 3), TEL_ALLOC_SIZE(3, 3, SIZE_FITS_EXACTLY + 1, LoadStateError),
    TEL_LOAD_STATE(4, 3, LoadStateError), TEL_TABLE_REFERENCE_AT(5, 3, 0), TEL_MCB_SIZE_AT(6, 3, 0),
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
    TEL_START_LOADING(4, 5), TEL_ALLOC_SIZE(5, 5, 1, LoadStateError),
    TEL_ERROR_CODE(6, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), TEL_ERROR_CODE(7, 4, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// Additional Load Controls (event 03h) with a segment type and the 8 octets of the segment
#define TEL_ADDITIONAL(seq, obj, type, d0, d1, d2, d3, d4, d5, d6, d7, state) \
    TEL_VALUE_WRITE_10(seq, obj, 0x05, 0x03, type, d0, d1, d2, d3, d4, d5, d6, d7), \
    TEL_VALUE_RESPONSE_1(seq, obj, 0x05, state)
#define LOAD_EVENT_UNLOAD (0x04)
#define LOAD_EVENT_LOAD_COMPLETED (0x02)
#define LOAD_STATE_LOADING (0x02)
#define LoadStateLoaded (0x01)
// Allocate absolute data segment (type 00h): start, length, access, memory type (3 = EEPROM), memory attributes,
// reserved
#define SEGMENT_ABS_DATA (0x00)
#define MEMORY_TYPE_EEPROM (0x03)
#define MEMORY_TYPE_NOT_SUPPORTED (0x05)
#define TEL_ABS_DATA(seq, obj, addr, length, memType, state) \
    TEL_ADDITIONAL(seq, obj, SEGMENT_ABS_DATA, SIZE_H(addr), SIZE_L(addr), SIZE_H(length), SIZE_L(length), 0x00, \
                   memType, 0x00, 0x00, state)
// segment control record (type 02h): start address, PEI type, manufacturer, application id, version
#define SEGMENT_CONTROL_RECORD (0x02)
#define TEL_SEGMENT_CONTROL_RECORD(seq, obj, state) \
    TEL_ADDITIONAL(seq, obj, SEGMENT_CONTROL_RECORD, 0x37, 0x00, 0x00, 0x00, 0x04, 0x20, 0x60, 0x01, state)

// Allocate absolute data segment, invalid: the start (object 1, 0xF000 is neither RAM nor EEPROM), the end (object 4,
// starts in the EEPROM and ends behind it) and the memory type (object 2, the memory itself is valid). The object 3
// with a valid segment is the control: it loads and has no code. The code is 3 (configuration fault, current
// behaviour, see the test case "codes the spec does not assign"), the codes of the other objects are not touched and
// Unload resets it.
#define ABS_DATA_INVALID_START (0xF000)
static Telegram absDataSegmentTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ABS_DATA(1, 1, ABS_DATA_INVALID_START, 0x10, MEMORY_TYPE_EEPROM, LoadStateError),
    TEL_LOAD_STATE(2, 1, LoadStateError), TEL_ERROR_CODE(3, 1, ERROR_CODE_CONFIGURATION_FAULT),
    TEL_START_LOADING(4, 2), TEL_ABS_DATA(5, 2, ALLOC_START, 0x10, MEMORY_TYPE_NOT_SUPPORTED, LoadStateError),
    TEL_LOAD_STATE(6, 2, LoadStateError), TEL_ERROR_CODE(7, 2, ERROR_CODE_CONFIGURATION_FAULT),
    TEL_START_LOADING(8, 3), TEL_ABS_DATA(9, 3, ALLOC_START, 0x10, MEMORY_TYPE_EEPROM, LOAD_STATE_LOADING),
    TEL_LOAD_STATE(10, 3, LOAD_STATE_LOADING), TEL_ERROR_CODE(11, 3, 0x00),
    TEL_START_LOADING(12, 4), TEL_ABS_DATA(13, 4, ALLOC_START, 0x1000, MEMORY_TYPE_EEPROM, LoadStateError),
    TEL_ERROR_CODE(14, 4, ERROR_CODE_CONFIGURATION_FAULT), TEL_ERROR_CODE(15, 5, 0x00),
    TEL_LOAD_EVENT(16, 1, LOAD_EVENT_UNLOAD, 0x00),
    TEL_ERROR_CODE(17, 1, 0x00), TEL_ERROR_CODE(18, 2, ERROR_CODE_CONFIGURATION_FAULT),
    TEL_ERROR_CODE(19, 4, ERROR_CODE_CONFIGURATION_FAULT),
    {END, 0, 0, 0, nullptr, {0}}
};

// Additional Load Controls other than the data relative allocation end in Error in the load state Loaded (Table 94):
// code 14 (undefined load command, current behaviour). Start Loading in Error keeps it, Unload resets it. Another
// object is not touched.
static Telegram additionalInLoadedTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC_SIZE(1, 4, SEGMENT_FIRST, LOAD_STATE_LOADING),
    TEL_LOAD_EVENT(2, 4, LOAD_EVENT_LOAD_COMPLETED, LoadStateLoaded),
    TEL_ERROR_CODE(3, 4, 0x00),
    TEL_ABS_DATA(4, 4, ALLOC_START, SEGMENT_FIRST, MEMORY_TYPE_EEPROM, LoadStateError),
    TEL_LOAD_STATE(5, 4, LoadStateError), TEL_ERROR_CODE(6, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_ERROR_CODE(7, 1, 0x00),
    TEL_LOAD_EVENT(8, 4, 0x01, LoadStateError), TEL_ERROR_CODE(9, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_LOAD_EVENT(10, 4, LOAD_EVENT_UNLOAD, 0x00), TEL_ERROR_CODE(11, 4, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// KNX 03_05_03 3.5.1.2: "An allocation (if necessary) shall occur if a segment is in the state Loading. In all other
// states the memory allocation shall be ignored." The data relative allocation leaves the load state, the table
// reference and the error code unchanged in Unloaded (object 4 before loading), in Loaded (object 4 with its segment)
// and in Error (object 1 after an allocation that does not fit, code 6).
static constexpr uint8_t LOAD_STATE_UNLOADED = 0x00;
static Telegram allocationOutsideLoadingTelegrams[] =
{
    TEL_CONNECT,
    TEL_ALLOC_SIZE(0, 4, SEGMENT_FIRST, LOAD_STATE_UNLOADED),
    TEL_LOAD_STATE(1, 4, LOAD_STATE_UNLOADED), TEL_TABLE_REFERENCE_AT(2, 4, 0), TEL_ERROR_CODE(3, 4, 0x00),
    TEL_START_LOADING(4, 4), TEL_ALLOC_SIZE(5, 4, SEGMENT_FIRST, LOAD_STATE_LOADING),
    TEL_LOAD_EVENT(6, 4, LOAD_EVENT_LOAD_COMPLETED, LoadStateLoaded),
    TEL_ALLOC_SIZE(7, 4, ALLOC_RANGE, LoadStateLoaded),
    TEL_LOAD_STATE(8, 4, LoadStateLoaded), TEL_TABLE_REFERENCE_AT(9, 4, ALLOC_START), TEL_ERROR_CODE(10, 4, 0x00),
    TEL_START_LOADING(11, 1), TEL_ALLOC_SIZE(12, 1, ALLOC_RANGE, LoadStateError),
    TEL_ALLOC_SIZE(13, 1, SEGMENT_FIRST, LoadStateError),
    TEL_LOAD_STATE(14, 1, LoadStateError), TEL_TABLE_REFERENCE_AT(15, 1, 0),
    TEL_ERROR_CODE(16, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    {END, 0, 0, 0, nullptr, {0}}
};

// The segment control record is defined for the address table, the association table and the application programs
// (03_05_02 3.31.1), SYSTEM B has them at the fixed indexes 1, 2, 4 and 5 (03_05_03 3.9.3.3). The object 4 and the
// object 1 accept it and stay without code. The group object table (object 3) has no such state machine, it ends in
// Error with code 14 (undefined load command, current behaviour), Unload resets the code.
static Telegram segmentControlRecordTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_SEGMENT_CONTROL_RECORD(1, 4, LOAD_STATE_LOADING),
    TEL_LOAD_STATE(2, 4, LOAD_STATE_LOADING), TEL_ERROR_CODE(3, 4, 0x00),
    TEL_START_LOADING(4, 1), TEL_SEGMENT_CONTROL_RECORD(5, 1, LOAD_STATE_LOADING),
    TEL_ERROR_CODE(6, 1, 0x00),
    TEL_START_LOADING(7, 3), TEL_SEGMENT_CONTROL_RECORD(8, 3, LoadStateError),
    TEL_LOAD_STATE(9, 3, LoadStateError), TEL_ERROR_CODE(10, 3, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_LOAD_EVENT(11, 3, LOAD_EVENT_UNLOAD, 0x00), TEL_ERROR_CODE(12, 3, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// The device object (index 0) has the load state, but no PID_ERROR_CODE and no byte for it in the EEPROM: the failed
// allocation puts it into Error and sets no code, the codes of the objects 1 to 5 stay 0.
static Telegram deviceObjectNoCodeTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 0), TEL_ALLOC_SIZE(1, 0, SEGMENT_FIRST, LoadStateError),
    TEL_LOAD_STATE(2, 0, LoadStateError),
    TEL_ERROR_CODE(3, 1, 0x00), TEL_ERROR_CODE(4, 2, 0x00), TEL_ERROR_CODE(5, 3, 0x00), TEL_ERROR_CODE(6, 4, 0x00),
    TEL_ERROR_CODE(7, 5, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

#define ERROR_CODE_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
ERROR_CODE_TEST_CASE(testCaseDescription, "SYSTEM B PID_ERROR_CODE description and default", descriptionTelegrams);
ERROR_CODE_TEST_CASE(testCaseOverflow, "SYSTEM B PID_ERROR_CODE allocation overflow and reset", overflowTelegrams);
ERROR_CODE_TEST_CASE(testCaseOverflowOtherObjects, "SYSTEM B PID_ERROR_CODE per object",
                     overflowOtherObjectsTelegrams);
ERROR_CODE_TEST_CASE(testCaseReallocationOverflow,
                     "SYSTEM B PID_ERROR_CODE reallocation does not fit at the base, Error instead of moving",
                     reallocationOverflowTelegrams);
ERROR_CODE_TEST_CASE(testCaseReallocationTopmostLarger, "SYSTEM B reallocation larger, fits at the base of the topmost",
                     reallocationTopmostLargerTelegrams);
ERROR_CODE_TEST_CASE(testCaseReallocationSameOrSmaller, "SYSTEM B reallocation same or smaller size keeps the base",
                     reallocationSameOrSmallerTelegrams);
ERROR_CODE_TEST_CASE(testCaseBoundaryFits, "SYSTEM B PID_ERROR_CODE allocation fits exactly", boundaryFitsTelegrams);
ERROR_CODE_TEST_CASE(testCaseBoundaryOneTooMuch, "SYSTEM B PID_ERROR_CODE allocation one octet too much",
                     boundaryOneTooMuchTelegrams);
ERROR_CODE_TEST_CASE(testCaseBoundaryWholeRange, "SYSTEM B PID_ERROR_CODE allocation of the whole range",
                     boundaryWholeRangeTelegrams);

ERROR_CODE_TEST_CASE(testCaseAbsDataSegment, "SYSTEM B PID_ERROR_CODE invalid absolute data segment",
                     absDataSegmentTelegrams);
ERROR_CODE_TEST_CASE(testCaseAdditionalInLoaded, "SYSTEM B PID_ERROR_CODE additional load control in Loaded",
                     additionalInLoadedTelegrams);
ERROR_CODE_TEST_CASE(testCaseAllocationOutsideLoading, "SYSTEM B data relative allocation outside of Loading",
                     allocationOutsideLoadingTelegrams);
ERROR_CODE_TEST_CASE(testCaseSegmentControlRecord, "SYSTEM B PID_ERROR_CODE segment control record",
                     segmentControlRecordTelegrams);
ERROR_CODE_TEST_CASE(testCaseDeviceObjectNoCode, "SYSTEM B PID_ERROR_CODE device object has no code",
                     deviceObjectNoCodeTelegrams);

TEST_CASE("SYSTEM B PID_ERROR_CODE", "[protocol][error-code]")
{
    executeTest(BCU_07B0, &testCaseDeviceObjectNoCode);
    executeTest(BCU_07B0, &testCaseBoundaryFits);
    executeTest(BCU_07B0, &testCaseBoundaryOneTooMuch);
    executeTest(BCU_07B0, &testCaseBoundaryWholeRange);
    executeTest(BCU_07B0, &testCaseDescription);
    executeTest(BCU_07B0, &testCaseOverflow);
    executeTest(BCU_07B0, &testCaseOverflowOtherObjects);
}

// Current behaviour, the spec leaves it open: KNX 03_05_01 4.2.28 (p. 40) refers to the list of DPT_ErrorClass_System
// and assigns no code to an invalid absolute data segment, to an Additional Load Control in Loaded or to a segment
// control record of the group object table. The library sets the codes 3 and 14 here.
TEST_CASE("SYSTEM B PID_ERROR_CODE current behaviour: codes the spec does not assign",
          "[protocol][error-code][systemB][interpretation]")
{
    executeTest(BCU_07B0, &testCaseAbsDataSegment);
    executeTest(BCU_07B0, &testCaseAdditionalInLoaded);
    executeTest(BCU_07B0, &testCaseSegmentControlRecord);
}

// KNX 03_05_03 3.5.1.2: the data relative allocation is ignored in every load state except Loading
TEST_CASE("SYSTEM B data relative allocation outside of Loading is ignored", "[protocol][error-code][systemB]")
{
    executeTest(BCU_07B0, &testCaseAllocationOutsideLoading);
}

// KNX 03_05_03 3.5.1.2: a segment with a base is allocated again at the original base or the base is set to 0
TEST_CASE("SYSTEM B reallocation at the original base", "[protocol][error-code][systemB]")
{
    executeTest(BCU_07B0, &testCaseReallocationTopmostLarger);
    executeTest(BCU_07B0, &testCaseReallocationOverflow);
    executeTest(BCU_07B0, &testCaseReallocationSameOrSmaller);
}
