/*
 * Protocol tests of the segment control record (Additional Load Controls with the segment type 00h, absolute data
 * segment, or 02h, absolute task segment) at SYSTEM B (mask version 07B0h). KNX 03_05_03 3.5.1.2 Table 4 defines only
 * the data relative allocation (0Bh) as Additional Load Control of System B, so the record is an undefined load
 * command: in Loading the load state goes to Error with PID_ERROR_CODE 14 "undefined load command received" (KNX
 * 03_07_02 20.011), and no field of the record is written.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"
#include "fatal_error_throws.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

#define PID_PROGRAM_VERSION_TEST (0x0D)
#define PID_PEI_TYPE_TEST (0x10)
#define PID_MANUFACTURER_ID_TEST (0x0C)
#define PID_ERROR_CODE_TEST (0x1C)
#define LOAD_STATE_UNLOADED (0x00)
#define LoadStateLoaded (0x01)
#define LoadStateError (0x03)
#define ERROR_CODE_UNDEFINED_LOAD_COMMAND (0x0E)

// Load event 03h with the segment control record: start address, PEI type, manufacturer, application id, version
static Telegrams telRecord(const int seq, const int obj, const int a0, const int a1, const int pei, const int m0,
                           const int m1, const int t0, const int t1, const int v, const int state)
{
    return telegrams(
        telValueWrite10(seq, obj, 0x05, 0x03, 0x02, a0, a1, pei, m0, m1, t0, t1, v),
        telValueResponse1(seq, obj, 0x05, state));
}
static Telegrams telErrorCode(const int seq, const int obj, const int code)
{
    return telegrams(
        telValueRead(seq, obj, PID_ERROR_CODE_TEST),
        telValueResponse1(seq, obj, PID_ERROR_CODE_TEST, code));
}
static Telegrams telPeiType(const int seq, const int obj, const int pei)
{
    return telegrams(
        telValueRead(seq, obj, PID_PEI_TYPE_TEST),
        telValueResponse1(seq, obj, PID_PEI_TYPE_TEST, pei));
}
static Telegrams telProgramVersion(const int seq, const int obj, const int m0, const int m1, const int t0, const int t1,
                                   const int v)
{
    return telegrams(
        telValueRead(seq, obj, PID_PROGRAM_VERSION_TEST),
        telValueResponse5(seq, obj, PID_PROGRAM_VERSION_TEST, m0, m1, t0, t1, v));
}
// PID_MANUFACTURER_ID of the device object is the manufacturer of the device (0004h, set by the application)
static Telegrams telDeviceManufacturer(const int seq)
{
    return telegrams(
        telValueRead(seq, 0, PID_MANUFACTURER_ID_TEST),
        telValueResponse2(seq, 0, PID_MANUFACTURER_ID_TEST, 0x00, 0x04));
}

// The record in Unloaded is ignored (03_05_01 Table 94). In Loading every interface object 1 to 5 rejects it with
// Error and the code 14: table reference, PEI type and program version stay 0, the device object keeps its
// manufacturer. Unload resets the code, the absolute data segment is rejected like the absolute task segment.
static Telegrams rejectedTelegrams = telegrams(
    telConnect(),
    telRecord(0, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LOAD_STATE_UNLOADED),
    telTableReference(1, 4, 0x00, 0x00),
    telStartLoading(2, 4),
    telRecord(3, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    telLoadState(4, 4, LoadStateError), telErrorCode(5, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    telTableReference(6, 4, 0x00, 0x00), telPeiType(7, 4, 0x00),
    telProgramVersion(8, 4, 0x00, 0x00, 0x00, 0x00, 0x00),
    telDeviceManufacturer(9),
    telStartLoading(10, 5),
    telRecord(11, 5, 0x38, 0x00, 0x15, 0x00, 0x83, 0x56, 0x78, 0x03, LoadStateError),
    telErrorCode(12, 5, ERROR_CODE_UNDEFINED_LOAD_COMMAND), telTableReference(13, 5, 0x00, 0x00),
    telPeiType(14, 5, 0x00), telProgramVersion(15, 5, 0x00, 0x00, 0x00, 0x00, 0x00),
    telStartLoading(16, 1),
    telRecord(17, 1, 0x37, 0x40, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    telErrorCode(18, 1, ERROR_CODE_UNDEFINED_LOAD_COMMAND), telTableReference(19, 1, 0x00, 0x00),
    telStartLoading(20, 2),
    telRecord(21, 2, 0x37, 0x50, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    telErrorCode(22, 2, ERROR_CODE_UNDEFINED_LOAD_COMMAND), telTableReference(23, 2, 0x00, 0x00),
    telStartLoading(24, 3),
    telRecord(25, 3, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    telErrorCode(26, 3, ERROR_CODE_UNDEFINED_LOAD_COMMAND), telTableReference(27, 3, 0x00, 0x00),
    telLoadEvent(28, 4, 0x04, LOAD_STATE_UNLOADED), telErrorCode(29, 4, 0x00),
    telStartLoading(30, 4),
    // absolute data segment (type 00h): start 3700h, length 10h, access 00h, memory type EEPROM (03h), attributes 00h
    telValueWrite10(31, 4, 0x05, 0x03, 0x00, 0x37, 0x00, 0x00, 0x10, 0x00, 0x03, 0x00, 0x00),
    telValueResponse1(31, 4, 0x05, LoadStateError),
    telErrorCode(32, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND), telTableReference(33, 4, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));
// records in Loading: objects 4, 5, 1, 2, 3 and the absolute data segment of the object 4; each ends in fatalError()
// of a debug build like an unknown segment type (propertiesSYSTEMB.cpp, loadProperty)
static constexpr int REJECTED_RECORDS = 6;

// In Loaded the record ends in Error (03_05_01 Table 94) with the code 14 (current behaviour, see the test case
// below); the device object (index 0) has no error code and ends in Error in Loading
static Telegrams loadedTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telLoadEvent(1, 4, 0x02, LoadStateLoaded),
    telRecord(2, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    telErrorCode(3, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    telTableReference(4, 4, 0x00, 0x00), telPeiType(5, 4, 0x00),
    telStartLoading(6, 0),
    telRecord(7, 0, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    telDeviceManufacturer(8),
    tel(END, 0, 0, 0, nullptr, {0}));
static constexpr int LOADED_RECORDS_IN_LOADING = 1; // the record of the device object

static Test_Case testCaseRejected = makeSystemBTestCase("SYSTEM B segment control record rejected",
                                                        rejectedTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseLoaded = makeSystemBTestCase("SYSTEM B segment control record in Loaded",
                                                      loadedTelegrams.data(), systemBSetup, nullptr);

// KNX 03_05_03 3.5.1.2 Table 4: the record is no load control of System B
TEST_CASE("SYSTEM B segment control record", "[protocol][segment-control][systemB]")
{
    FAILS_HARD_IN_DEBUG_TIMES(REJECTED_RECORDS, executeTest(BCU_07B0, &testCaseRejected));
}

// Current behaviour, the spec leaves it open: in Loaded the state machines end in Error for an Additional Load
// Control (KNX 03_05_01 Table 94), but 4.2.28 (p. 40) assigns no error code to the record in Loaded, and the device
// object (index 0) has no PID_ERROR_CODE. The library sets the code 14 in Loaded and no code for the device object.
TEST_CASE("SYSTEM B segment control record current behaviour: Loaded and device object",
          "[protocol][segment-control][systemB][interpretation]")
{
    FAILS_HARD_IN_DEBUG_TIMES(LOADED_RECORDS_IN_LOADING, executeTest(BCU_07B0, &testCaseLoaded));
}
