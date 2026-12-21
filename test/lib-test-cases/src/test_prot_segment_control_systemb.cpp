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

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

#define PID_PROGRAM_VERSION_TEST (0x0D)
#define PID_PEI_TYPE_TEST (0x10)
#define PID_MANUFACTURER_ID_TEST (0x0C)
#define PID_ERROR_CODE_TEST (0x1C)
#define LOAD_STATE_UNLOADED (0x00)
#define LoadStateLoaded (0x01)
#define LoadStateError (0x03)
#define ERROR_CODE_UNDEFINED_LOAD_COMMAND (0x0E)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

// Load event 03h with the segment control record: start address, PEI type, manufacturer, application id, version
#define TEL_RECORD(seq, obj, a0, a1, pei, m0, m1, t0, t1, v, state) \
    TEL_VALUE_WRITE_10(seq, obj, 0x05, 0x03, 0x02, a0, a1, pei, m0, m1, t0, t1, v), \
    TEL_VALUE_RESPONSE_1(seq, obj, 0x05, state)
#define TEL_ERROR_CODE(seq, obj, code) TEL_VALUE_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_VALUE_RESPONSE_1(seq, obj, PID_ERROR_CODE_TEST, code)
#define TEL_PEI_TYPE(seq, obj, pei) TEL_VALUE_READ(seq, obj, PID_PEI_TYPE_TEST), \
    TEL_VALUE_RESPONSE_1(seq, obj, PID_PEI_TYPE_TEST, pei)
#define TEL_PROGRAM_VERSION(seq, obj, m0, m1, t0, t1, v) TEL_VALUE_READ(seq, obj, PID_PROGRAM_VERSION_TEST), \
    TEL_VALUE_RESPONSE_5(seq, obj, PID_PROGRAM_VERSION_TEST, m0, m1, t0, t1, v)
// PID_MANUFACTURER_ID of the device object is the manufacturer of the device (0004h, set by the application)
#define TEL_DEVICE_MANUFACTURER(seq) TEL_VALUE_READ(seq, 0, PID_MANUFACTURER_ID_TEST), \
    TEL_VALUE_RESPONSE_2(seq, 0, PID_MANUFACTURER_ID_TEST, 0x00, 0x04)

// The record in Unloaded is ignored (03_05_01 Table 94). In Loading every interface object 1 to 5 rejects it with
// Error and the code 14: table reference, PEI type and program version stay 0, the device object keeps its
// manufacturer. Unload resets the code, the absolute data segment is rejected like the absolute task segment.
static Telegram rejectedTelegrams[] =
{
    TEL_CONNECT,
    TEL_RECORD(0, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LOAD_STATE_UNLOADED),
    TEL_TABLE_REFERENCE(1, 4, 0x00, 0x00),
    TEL_START_LOADING(2, 4),
    TEL_RECORD(3, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_LOAD_STATE(4, 4, LoadStateError), TEL_ERROR_CODE(5, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_TABLE_REFERENCE(6, 4, 0x00, 0x00), TEL_PEI_TYPE(7, 4, 0x00),
    TEL_PROGRAM_VERSION(8, 4, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_DEVICE_MANUFACTURER(9),
    TEL_START_LOADING(10, 5),
    TEL_RECORD(11, 5, 0x38, 0x00, 0x15, 0x00, 0x83, 0x56, 0x78, 0x03, LoadStateError),
    TEL_ERROR_CODE(12, 5, ERROR_CODE_UNDEFINED_LOAD_COMMAND), TEL_TABLE_REFERENCE(13, 5, 0x00, 0x00),
    TEL_PEI_TYPE(14, 5, 0x00), TEL_PROGRAM_VERSION(15, 5, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_START_LOADING(16, 1),
    TEL_RECORD(17, 1, 0x37, 0x40, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_ERROR_CODE(18, 1, ERROR_CODE_UNDEFINED_LOAD_COMMAND), TEL_TABLE_REFERENCE(19, 1, 0x00, 0x00),
    TEL_START_LOADING(20, 2),
    TEL_RECORD(21, 2, 0x37, 0x50, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_ERROR_CODE(22, 2, ERROR_CODE_UNDEFINED_LOAD_COMMAND), TEL_TABLE_REFERENCE(23, 2, 0x00, 0x00),
    TEL_START_LOADING(24, 3),
    TEL_RECORD(25, 3, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_ERROR_CODE(26, 3, ERROR_CODE_UNDEFINED_LOAD_COMMAND), TEL_TABLE_REFERENCE(27, 3, 0x00, 0x00),
    TEL_LOAD_EVENT(28, 4, 0x04, LOAD_STATE_UNLOADED), TEL_ERROR_CODE(29, 4, 0x00),
    TEL_START_LOADING(30, 4),
    // absolute data segment (type 00h): start 3700h, length 10h, access 00h, memory type EEPROM (03h), attributes 00h
    TEL_VALUE_WRITE_10(31, 4, 0x05, 0x03, 0x00, 0x37, 0x00, 0x00, 0x10, 0x00, 0x03, 0x00, 0x00),
    TEL_VALUE_RESPONSE_1(31, 4, 0x05, LoadStateError),
    TEL_ERROR_CODE(32, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND), TEL_TABLE_REFERENCE(33, 4, 0x00, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};
// records in Loading: objects 4, 5, 1, 2, 3 and the absolute data segment of the object 4; each ends in fatalError()
// of a debug build like an unknown segment type (propertiesSYSTEMB.cpp, loadProperty)
static constexpr int REJECTED_RECORDS = 6;

// In Loaded the record ends in Error (03_05_01 Table 94) with the code 14 (current behaviour, see the test case
// below); the device object (index 0) has no error code and ends in Error in Loading
static Telegram loadedTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_LOAD_EVENT(1, 4, 0x02, LoadStateLoaded),
    TEL_RECORD(2, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_ERROR_CODE(3, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_TABLE_REFERENCE(4, 4, 0x00, 0x00), TEL_PEI_TYPE(5, 4, 0x00),
    TEL_START_LOADING(6, 0),
    TEL_RECORD(7, 0, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_DEVICE_MANUFACTURER(8),
    {END, 0, 0, 0, nullptr, {0}}
};
static constexpr int LOADED_RECORDS_IN_LOADING = 1; // the record of the device object

#define RECORD_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
RECORD_TEST_CASE(testCaseRejected, "SYSTEM B segment control record rejected", rejectedTelegrams);
RECORD_TEST_CASE(testCaseLoaded, "SYSTEM B segment control record in Loaded", loadedTelegrams);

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
