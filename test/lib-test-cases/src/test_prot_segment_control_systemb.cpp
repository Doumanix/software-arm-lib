/*
 * Protocol tests of the segment control record (Additional Load Control, segment type 02h, AllocAbsTaskSeg) of
 * SYSTEM B (mask version 07B0h). KNX 03_05_02 3.31.1 defines the record for the address table, the association table,
 * the application program and the PEI program; SYSTEM B has them at the fixed object indexes 1, 2, 4 and 5 (03_05_03
 * 3.9.3.3). The record sets the table reference and, for the application programs, PID_PEI_TYPE and
 * PID_PROGRAM_VERSION of the object.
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

#define PID_PROGRAM_VERSION_TEST (0x0D)
#define PID_PEI_TYPE_TEST (0x10)
#define PID_MANUFACTURER_ID_TEST (0x0C)
#define PID_ERROR_CODE_TEST (0x1C)
#define LOAD_STATE_UNLOADED (0x00)
#define LoadStateLoaded (0x01)
#define LOAD_STATE_LOADING (0x02)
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

// Application program 1 (index 4): table reference 3700h, PEI type 14h and the application 0083h 1234h version 02h
// of the record; the device object keeps its manufacturer. The application program 2 is not touched.
static Telegram applicationProgram1Telegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4),
    TEL_RECORD(1, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LOAD_STATE_LOADING),
    TEL_LOAD_STATE(2, 4, LOAD_STATE_LOADING), TEL_ERROR_CODE(3, 4, 0x00),
    TEL_TABLE_REFERENCE(4, 4, 0x37, 0x00),
    TEL_PEI_TYPE(5, 4, 0x14),
    TEL_PROGRAM_VERSION(6, 4, 0x00, 0x83, 0x12, 0x34, 0x02),
    TEL_DEVICE_MANUFACTURER(7),
    TEL_TABLE_REFERENCE(8, 5, 0x00, 0x00), TEL_PEI_TYPE(9, 5, 0x00),
    TEL_PROGRAM_VERSION(10, 5, 0x00, 0x00, 0x00, 0x00, 0x00),
    // Load Completed: the record does not stop the object from reaching Loaded
    TEL_LOAD_EVENT(11, 4, 0x02, LoadStateLoaded),
    {END, 0, 0, 0, nullptr, {0}}
};

// Application program 2 (index 5): table reference 3800h, PEI type 15h and the application 0083h 5678h version 03h
// in the object 5; the object 4 is not touched
static Telegram applicationProgram2Telegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 5),
    TEL_RECORD(1, 5, 0x38, 0x00, 0x15, 0x00, 0x83, 0x56, 0x78, 0x03, LOAD_STATE_LOADING),
    TEL_LOAD_STATE(2, 5, LOAD_STATE_LOADING), TEL_ERROR_CODE(3, 5, 0x00),
    TEL_TABLE_REFERENCE(4, 5, 0x38, 0x00),
    TEL_PEI_TYPE(5, 5, 0x15),
    TEL_PROGRAM_VERSION(6, 5, 0x00, 0x83, 0x56, 0x78, 0x03),
    TEL_DEVICE_MANUFACTURER(7),
    TEL_TABLE_REFERENCE(8, 4, 0x00, 0x00),
    TEL_PROGRAM_VERSION(9, 4, 0x00, 0x00, 0x00, 0x00, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// Address table (index 1) and association table (index 2): only the table reference, the table ID and its version
// have no property there. The application program 1 keeps PEI type and version.
static Telegram tablesTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1),
    TEL_RECORD(1, 1, 0x37, 0x40, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LOAD_STATE_LOADING),
    TEL_START_LOADING(2, 2),
    TEL_RECORD(3, 2, 0x37, 0x50, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LOAD_STATE_LOADING),
    TEL_TABLE_REFERENCE(4, 1, 0x37, 0x40), TEL_TABLE_REFERENCE(5, 2, 0x37, 0x50),
    TEL_ERROR_CODE(6, 1, 0x00), TEL_ERROR_CODE(7, 2, 0x00),
    TEL_PEI_TYPE(8, 4, 0x00), TEL_PROGRAM_VERSION(9, 4, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_TABLE_REFERENCE(10, 3, 0x00, 0x00),
    TEL_DEVICE_MANUFACTURER(11),
    {END, 0, 0, 0, nullptr, {0}}
};

// Group object table (index 3): no state machine of 03_05_02 3.31.1 has the record, Error with code 14 (current
// behaviour, see the test case below); the table reference and the application programs are not touched, Unload
// resets the code
static Telegram groupObjectTableTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 3),
    TEL_RECORD(1, 3, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_LOAD_STATE(2, 3, LoadStateError), TEL_ERROR_CODE(3, 3, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_TABLE_REFERENCE(4, 3, 0x00, 0x00),
    TEL_PEI_TYPE(5, 4, 0x00), TEL_PROGRAM_VERSION(6, 4, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_DEVICE_MANUFACTURER(7),
    TEL_LOAD_EVENT(8, 3, 0x04, LOAD_STATE_UNLOADED), TEL_ERROR_CODE(9, 3, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// Load states (03_05_01 Table 94): in Unloaded the record is ignored, in Loaded it ends in Error with code 14; the
// device object (index 0) is no table and ends in Error without a code
static Telegram loadStateTelegrams[] =
{
    TEL_CONNECT,
    TEL_RECORD(0, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LOAD_STATE_UNLOADED),
    TEL_TABLE_REFERENCE(1, 4, 0x00, 0x00), TEL_PEI_TYPE(2, 4, 0x00),
    TEL_START_LOADING(3, 4), TEL_LOAD_EVENT(4, 4, 0x02, LoadStateLoaded),
    TEL_RECORD(5, 4, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_ERROR_CODE(6, 4, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
    TEL_TABLE_REFERENCE(7, 4, 0x00, 0x00), TEL_PEI_TYPE(8, 4, 0x00),
    TEL_START_LOADING(9, 0),
    TEL_RECORD(10, 0, 0x37, 0x00, 0x14, 0x00, 0x83, 0x12, 0x34, 0x02, LoadStateError),
    TEL_DEVICE_MANUFACTURER(11),
    {END, 0, 0, 0, nullptr, {0}}
};

#define RECORD_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
RECORD_TEST_CASE(testCaseApplicationProgram1, "SYSTEM B segment control record, application program 1",
                 applicationProgram1Telegrams);
RECORD_TEST_CASE(testCaseApplicationProgram2, "SYSTEM B segment control record, application program 2",
                 applicationProgram2Telegrams);
RECORD_TEST_CASE(testCaseTables, "SYSTEM B segment control record, address and association table", tablesTelegrams);
RECORD_TEST_CASE(testCaseGroupObjectTable, "SYSTEM B segment control record, group object table",
                 groupObjectTableTelegrams);
RECORD_TEST_CASE(testCaseLoadState, "SYSTEM B segment control record, load states", loadStateTelegrams);

TEST_CASE("SYSTEM B segment control record", "[protocol][segment-control]")
{
    executeTest(BCU_07B0, &testCaseApplicationProgram1);
    executeTest(BCU_07B0, &testCaseApplicationProgram2);
    executeTest(BCU_07B0, &testCaseTables);
}

// Current behaviour, the spec leaves it open: in Loaded the state machines end in Error for an Additional Load
// Control (KNX 03_05_01 Table 94), but 4.2.28 (p. 40) assigns no error code to the record in Loaded, and 03_05_02
// 3.31.1 defines no state machine for the device object (index 0). The library sets the code 14 for the record in
// Loaded and no code for the device object.
TEST_CASE("SYSTEM B segment control record current behaviour: load states",
          "[protocol][segment-control][systemB][interpretation]")
{
    executeTest(BCU_07B0, &testCaseLoadState);
}

// Current behaviour, the spec leaves it open: KNX 03_05_02 3.31.1 (p. 133) lists the state machines of the address
// table, the association table, the application program and the PEI program, none of the group object table, and
// 03_05_01 4.2.28 (p. 40) assigns no error code to this case.
TEST_CASE("SYSTEM B segment control record current behaviour: group object table",
          "[protocol][segment-control][systemB][interpretation]")
{
    executeTest(BCU_07B0, &testCaseGroupObjectTable);
}
