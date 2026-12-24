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
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

#define PID_ERROR_CODE_TEST (0x1C)
#define LoadStateError (0x03)
#define ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY (0x06)
#define ERROR_CODE_UNDEFINED_LOAD_COMMAND (0x0E)
// property_index of PID_ERROR_CODE: its position in the properties of the table objects and of the application
// programs (ADDR_TAB_PROPS to GROUP_OBJECT_TAB_PROPS and APP_PROGRAM1_PROPS, APP_PROGRAM2_PROPS in
// sblib/eib/systemb/properties.h), the description response holds it (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56)
constexpr int ERROR_CODE_INDEX_TABLE = 5;
constexpr int ERROR_CODE_INDEX_PROGRAM = 7;

// the property is read only (3/x in Vol 6 A.2.4 to A.2.8: read level 3, write level 0) and a PDT_ENUM8 (4.2.28)
#define PDT_ENUM8_RO (0x35)
#define ACCESS_ERROR_CODE_RO (0x30)

static Telegrams telErrorCode(const int seq, const int obj, const int code)
{
    return telegrams(
        telValueRead(seq, obj, PID_ERROR_CODE_TEST),
        telValueResponse1(seq, obj, PID_ERROR_CODE_TEST, code));
}
static Telegrams telErrorCodeDesc(const int seq, const int obj, const int index)
{
    return telegrams(
        telDescRead(seq, obj, PID_ERROR_CODE_TEST),
        telDescResponse(seq, obj, PID_ERROR_CODE_TEST, index, PDT_ENUM8_RO, 1, ACCESS_ERROR_CODE_RO));
}
// negative response of a property value service: no elements, start index 1
static Telegrams telValueNegative(const int seq, const int obj, const int pid)
{
    return telegrams(
        tel(TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, tpciData(seq), 0xD6, obj, pid, 0x00, 0x01}),
        telAckRx(seq));
}

// description and the default after start: no error in all five objects
static Telegrams descriptionTelegrams = telegrams(
    telConnect(),
    telErrorCodeDesc(0, 1, ERROR_CODE_INDEX_TABLE), telErrorCodeDesc(1, 2, ERROR_CODE_INDEX_TABLE),
    telErrorCodeDesc(2, 3, ERROR_CODE_INDEX_TABLE), telErrorCodeDesc(3, 4, ERROR_CODE_INDEX_PROGRAM),
    telErrorCodeDesc(4, 5, ERROR_CODE_INDEX_PROGRAM),
    telErrorCode(5, 1, 0x00), telErrorCode(6, 2, 0x00), telErrorCode(7, 3, 0x00), telErrorCode(8, 4, 0x00),
    telErrorCode(9, 5, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// The allocation of the group object table (object 3) does not fit into the 2048 octets: load state Error, table
// address 0 and the error code only in this object. The write of the property is rejected, Start Loading does not
// leave Error, Unload does and resets the error code, a following allocation that fits keeps it at 0.
static Telegrams overflowTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAlloc(1, 1, 0x00, 0x08, 0x00, 0x00, 0x02),
    telStartLoading(2, 3), telAlloc(3, 3, 0x09, 0x00, 0x00, 0x00, LoadStateError),
    telLoadState(4, 3, LoadStateError),
    telTableReference(5, 3, 0x00, 0x00),
    telErrorCode(6, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    telErrorCode(7, 1, 0x00), telErrorCode(8, 2, 0x00), telErrorCode(9, 4, 0x00), telErrorCode(10, 5, 0x00),
    telTableReference(11, 1, 0x37, 0x00),
    telValueWrite1(12, 3, PID_ERROR_CODE_TEST, 0x00), telValueNegative(12, 3, PID_ERROR_CODE_TEST),
    telErrorCode(13, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    telLoadEvent(14, 3, 0x01, LoadStateError),
    telErrorCode(15, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    telLoadEvent(16, 3, 0x04, 0x00),
    telErrorCode(17, 3, 0x00),
    telStartLoading(18, 3), telAlloc(19, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telErrorCode(20, 3, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// every object gets its own code: the overflow of the object 5 does not touch the object 4 and vice versa
static Telegrams overflowOtherObjectsTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 5), telAlloc(1, 5, 0x09, 0x00, 0x00, 0x00, LoadStateError),
    telErrorCode(2, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    telErrorCode(3, 4, 0x00), telErrorCode(4, 1, 0x00),
    telStartLoading(5, 1), telAlloc(6, 1, 0x09, 0x00, 0x00, 0x00, LoadStateError),
    telErrorCode(7, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    telLoadEvent(8, 5, 0x04, 0x00),
    telErrorCode(9, 5, 0x00), telErrorCode(10, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    tel(END, 0, 0, 0, nullptr, {0}));

// The range of the data relative allocation of SYSTEM B is 3700h..3EFFh, the layout of the user EEPROM the library
// chose (userEepromSYSTEMB.h, ALLOCATION_START and ALLOCATION_END); KNX 03_05_03 3.5.1.2 leaves it to the device.
// The sizes and addresses of the telegrams are 16 bit values here.
static constexpr uint32_t ALLOC_START = 0x3700;
static constexpr uint32_t ALLOC_END = 0x3F00; // behind the last octet
static constexpr uint32_t ALLOC_RANGE = ALLOC_END - ALLOC_START;
static_assert(ALLOC_END <= UINT16_MAX, "addresses of the test do not fit into 16 bit");
constexpr int sizeH(const int n)
{
    return (((n) >> 8) & 0xFF);
}
constexpr int sizeL(const int n)
{
    return ((n) & 0xFF);
}
// the first segment of the layout of the tests below: the object 1 at the start of the allocation range
#define SEGMENT_FIRST (0x10)

static Telegrams telAllocSize(const int seq, const int obj, const int size, const int state)
{
    return telegrams(
        telAlloc(seq, obj, sizeH(size), sizeL(size), 0x00, 0x00, state));
}
static Telegrams telTableReferenceAt(const int seq, const int obj, const int addr)
{
    return telegrams(
        telTableReference(seq, obj, sizeH(addr), sizeL(addr)));
}
// PID_MCB_TABLE with the size in the octets 2..5 and the CRC 0, as long as the table was never loaded completely
static Telegrams telMcbSizeAt(const int seq, const int obj, const int size)
{
    return telegrams(
        telTableMcbSizeCrc(seq, obj, sizeH(size), sizeL(size), 0x00, 0x00));
}

// Reallocation of an existing segment (KNX 03_05_03 3.5.1.2): the device allocates the new size again at the original
// base; if it exceeds the room there, the base is set to 0 to indicate the failure. The segment is never moved. An
// empty range gives the layout without a doubt: the object 1 at the allocation start, the object 3 directly behind it.
// (b) One octet more than the segment of the object 1 does not fit below the segment of the object 3: no room,
// reference 0, MCB size 0, Error and code 6 only in the object 1. The segment of the object 3 stays untouched.
static Telegrams reallocationOverflowTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAllocSize(1, 1, SEGMENT_FIRST, 0x02),
    telStartLoading(2, 3), telAllocSize(3, 3, SEGMENT_FIRST, 0x02),
    telTableReferenceAt(4, 1, ALLOC_START), telTableReferenceAt(5, 3, ALLOC_START + SEGMENT_FIRST),
    telStartLoading(6, 1), telAllocSize(7, 1, SEGMENT_FIRST + 1, LoadStateError),
    telLoadState(8, 1, LoadStateError),
    telTableReferenceAt(9, 1, 0), telMcbSizeAt(10, 1, 0),
    telErrorCode(11, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    telErrorCode(12, 3, 0x00),
    telTableReferenceAt(13, 3, ALLOC_START + SEGMENT_FIRST), telMcbSizeAt(14, 3, SEGMENT_FIRST),
    telLoadState(15, 3, 0x02),
    tel(END, 0, 0, 0, nullptr, {0}));

// (a) A larger size of the topmost segment fits at its base up to ALLOCATION_END: the object 3 keeps its base, no code.
static constexpr uint32_t REALLOC_SIZE_UP_TO_END = ALLOC_RANGE - SEGMENT_FIRST;
static Telegrams reallocationTopmostLargerTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAllocSize(1, 1, SEGMENT_FIRST, 0x02),
    telStartLoading(2, 3), telAllocSize(3, 3, SEGMENT_FIRST, 0x02),
    telAllocSize(4, 3, REALLOC_SIZE_UP_TO_END, 0x02),
    telLoadState(5, 3, 0x02), telTableReferenceAt(6, 3, ALLOC_START + SEGMENT_FIRST),
    telMcbSizeAt(7, 3, REALLOC_SIZE_UP_TO_END), telErrorCode(8, 3, 0x00),
    telTableReferenceAt(9, 1, ALLOC_START), telMcbSizeAt(10, 1, SEGMENT_FIRST),
    tel(END, 0, 0, 0, nullptr, {0}));

// (c) The same and a smaller size fit at the base below the segment of the object 3: the object 1 keeps its base.
static Telegrams reallocationSameOrSmallerTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAllocSize(1, 1, SEGMENT_FIRST, 0x02),
    telStartLoading(2, 3), telAllocSize(3, 3, SEGMENT_FIRST, 0x02),
    telAllocSize(4, 1, SEGMENT_FIRST, 0x02),
    telTableReferenceAt(5, 1, ALLOC_START), telMcbSizeAt(6, 1, SEGMENT_FIRST),
    telAllocSize(7, 1, SEGMENT_FIRST / 2, 0x02),
    telLoadState(8, 1, 0x02), telTableReferenceAt(9, 1, ALLOC_START), telMcbSizeAt(10, 1, SEGMENT_FIRST / 2),
    telErrorCode(11, 1, 0x00),
    telTableReferenceAt(12, 3, ALLOC_START + SEGMENT_FIRST), telMcbSizeAt(13, 3, SEGMENT_FIRST),
    tel(END, 0, 0, 0, nullptr, {0}));

// Limit of the range: behind the segment of the object 1 the object 3 gets the rest up to ALLOCATION_END. "Fits
// exactly" is a success without an error code, the table is at the end of the first segment. One octet more is an
// error.
static constexpr uint32_t SIZE_FITS_EXACTLY = ALLOC_RANGE - SEGMENT_FIRST;
static Telegrams boundaryFitsTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAllocSize(1, 1, SEGMENT_FIRST, 0x02),
    telStartLoading(2, 3), telAllocSize(3, 3, SIZE_FITS_EXACTLY, 0x02),
    telLoadState(4, 3, 0x02), telTableReferenceAt(5, 3, ALLOC_START + SEGMENT_FIRST),
    telMcbSizeAt(6, 3, SIZE_FITS_EXACTLY),
    telErrorCode(7, 3, 0x00), telErrorCode(8, 1, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

static Telegrams boundaryOneTooMuchTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAllocSize(1, 1, SEGMENT_FIRST, 0x02),
    telStartLoading(2, 3), telAllocSize(3, 3, SIZE_FITS_EXACTLY + 1, LoadStateError),
    telLoadState(4, 3, LoadStateError), telTableReferenceAt(5, 3, 0), telMcbSizeAt(6, 3, 0),
    telErrorCode(7, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), telErrorCode(8, 1, 0x00),
    telTableReferenceAt(9, 1, ALLOC_START),
    tel(END, 0, 0, 0, nullptr, {0}));

// The whole range for one table is the other limit: it fits exactly (object 4), one octet more does not (object 5)
static Telegrams boundaryWholeRangeTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAllocSize(1, 4, ALLOC_RANGE, 0x02),
    telErrorCode(2, 4, 0x00), telTableReferenceAt(3, 4, ALLOC_START),
    telStartLoading(4, 5), telAllocSize(5, 5, 1, LoadStateError),
    telErrorCode(6, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), telErrorCode(7, 4, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// Additional Load Controls (event 03h) with a segment type and the 8 octets of the segment
static Telegrams telAdditional(const int seq, const int obj, const int type, const int d0, const int d1, const int d2,
                               const int d3, const int d4, const int d5, const int d6, const int d7, const int state)
{
    return telegrams(
        telValueWrite10(seq, obj, 0x05, 0x03, type, d0, d1, d2, d3, d4, d5, d6, d7),
        telValueResponse1(seq, obj, 0x05, state));
}
#define LOAD_EVENT_UNLOAD (0x04)
#define LOAD_EVENT_LOAD_COMPLETED (0x02)
#define LOAD_STATE_LOADING (0x02)
#define LoadStateLoaded (0x01)
// Allocate absolute data segment (type 00h): start, length, access, memory type (3 = EEPROM), memory attributes,
// reserved
#define SEGMENT_ABS_DATA (0x00)
#define MEMORY_TYPE_EEPROM (0x03)
static Telegrams telAbsData(const int seq, const int obj, const int addr, const int length, const int memType,
                            const int state)
{
    return telegrams(
        telAdditional(seq, obj, SEGMENT_ABS_DATA, sizeH(addr), sizeL(addr), sizeH(length), sizeL(length), 0x00,
        memType, 0x00, 0x00, state));
}

// Additional Load Controls other than the data relative allocation end in Error in the load state Loaded (Table 94):
// code 14 (undefined load command, current behaviour). Start Loading in Error keeps it, Unload resets it. Another
// object is not touched.
static Telegrams additionalInLoadedTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAllocSize(1, 4, SEGMENT_FIRST, LOAD_STATE_LOADING),
    telLoadEvent(2, 4, LOAD_EVENT_LOAD_COMPLETED, LoadStateLoaded),
    telErrorCode(3, 4, 0x00),
    telAbsData(4, 4, ALLOC_START, SEGMENT_FIRST, MEMORY_TYPE_EEPROM, LoadStateError),
    telLoadState(5, 4, LoadStateError), telErrorCode(6, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    telErrorCode(7, 1, 0x00),
    telLoadEvent(8, 4, 0x01, LoadStateError), telErrorCode(9, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    telLoadEvent(10, 4, LOAD_EVENT_UNLOAD, 0x00), telErrorCode(11, 4, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// KNX 03_05_03 3.5.1.2: "An allocation (if necessary) shall occur if a segment is in the state Loading. In all other
// states the memory allocation shall be ignored." The data relative allocation leaves the load state, the table
// reference and the error code unchanged in Unloaded (object 4 before loading), in Loaded (object 4 with its segment)
// and in Error (object 1 after an allocation that does not fit, code 6).
static constexpr uint8_t LOAD_STATE_UNLOADED = 0x00;
static Telegrams allocationOutsideLoadingTelegrams = telegrams(
    telConnect(),
    telAllocSize(0, 4, SEGMENT_FIRST, LOAD_STATE_UNLOADED),
    telLoadState(1, 4, LOAD_STATE_UNLOADED), telTableReferenceAt(2, 4, 0), telErrorCode(3, 4, 0x00),
    telStartLoading(4, 4), telAllocSize(5, 4, SEGMENT_FIRST, LOAD_STATE_LOADING),
    telLoadEvent(6, 4, LOAD_EVENT_LOAD_COMPLETED, LoadStateLoaded),
    telAllocSize(7, 4, ALLOC_RANGE, LoadStateLoaded),
    telLoadState(8, 4, LoadStateLoaded), telTableReferenceAt(9, 4, ALLOC_START), telErrorCode(10, 4, 0x00),
    telStartLoading(11, 1), telAllocSize(12, 1, ALLOC_RANGE, LoadStateError),
    telAllocSize(13, 1, SEGMENT_FIRST, LoadStateError),
    telLoadState(14, 1, LoadStateError), telTableReferenceAt(15, 1, 0),
    telErrorCode(16, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    tel(END, 0, 0, 0, nullptr, {0}));

// The device object (index 0) has the load state, but no PID_ERROR_CODE and no byte for it in the EEPROM: the failed
// allocation puts it into Error and sets no code, the codes of the objects 1 to 5 stay 0.
static Telegrams deviceObjectNoCodeTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 0), telAllocSize(1, 0, SEGMENT_FIRST, LoadStateError),
    telLoadState(2, 0, LoadStateError),
    telErrorCode(3, 1, 0x00), telErrorCode(4, 2, 0x00), telErrorCode(5, 3, 0x00), telErrorCode(6, 4, 0x00),
    telErrorCode(7, 5, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseDescription =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE description and default",
                        descriptionTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseOverflow =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE allocation overflow and reset",
                        overflowTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseOverflowOtherObjects =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE per object",
                        overflowOtherObjectsTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseReallocationOverflow =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE reallocation does not fit at the base, Error instead of moving",
                        reallocationOverflowTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseReallocationTopmostLarger =
    makeSystemBTestCase("SYSTEM B reallocation larger, fits at the base of the topmost",
                        reallocationTopmostLargerTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseReallocationSameOrSmaller =
    makeSystemBTestCase("SYSTEM B reallocation same or smaller size keeps the base",
                        reallocationSameOrSmallerTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseBoundaryFits =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE allocation fits exactly",
                        boundaryFitsTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseBoundaryOneTooMuch =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE allocation one octet too much",
                        boundaryOneTooMuchTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseBoundaryWholeRange =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE allocation of the whole range",
                        boundaryWholeRangeTelegrams.data(), systemBSetup, nullptr);

static Test_Case testCaseAdditionalInLoaded =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE additional load control in Loaded",
                        additionalInLoadedTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseAllocationOutsideLoading =
    makeSystemBTestCase("SYSTEM B data relative allocation outside of Loading",
                        allocationOutsideLoadingTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseDeviceObjectNoCode =
    makeSystemBTestCase("SYSTEM B PID_ERROR_CODE device object has no code",
                        deviceObjectNoCodeTelegrams.data(), systemBSetup, nullptr);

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
// and assigns no code to an Additional Load Control in Loaded. The library sets the code 14 here.
TEST_CASE("SYSTEM B PID_ERROR_CODE current behaviour: codes the spec does not assign",
          "[protocol][error-code][systemB][interpretation]")
{
    executeTest(BCU_07B0, &testCaseAdditionalInLoaded);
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
