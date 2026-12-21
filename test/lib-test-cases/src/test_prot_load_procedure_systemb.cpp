/*
 * Protocol tests of the ETS load procedures "Load ap1" and "Unload all" of SYSTEM B (mask version 07B0h).
 * The telegram sequence follows the procedures of the mask version in the knx_master.xml of the product database.
 * With the loaded application program 1, the run state events written to PID_RUN_STATE_CONTROL (KNX 03_05_01
 * 4.24.2.3).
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

// the ETS writes the tables with the verify mode, a write is answered with the written data
static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
    bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
}

#define TEL_UNLOAD(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x04, 0x00)
#define TEL_LOAD_COMPLETED(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x02, 0x01)

// Load ap1 (load procedure "ap1"), s is the sequence number of the first telegram, the procedure uses 25 numbers:
// unload the objects 5 to 1, start loading object 4, the objects 3, 1 and 2 with their data relative segments (sizes
// 16, 8 and 8 octets, allocated ascending from 0x3700), write the tables 3, 2 and 1 (the memory addresses 0x0500,
// 0x0518 and 0x0510 are 0x3700, 0x3718 and 0x3710) and read them back, write the version of the application program,
// load completed 4 to 1. The tables hold the octets 30h..3Fh (object 3), 20h..27h (object 2) and 10h..17h (object 1).
#define TEL_LOAD_AP1_N 25
#define TEL_LOAD_AP1(s) \
    TEL_UNLOAD((s) + 0, 5), TEL_UNLOAD((s) + 1, 4), TEL_UNLOAD((s) + 2, 3), TEL_UNLOAD((s) + 3, 2), \
    TEL_UNLOAD((s) + 4, 1), \
    TEL_START_LOADING((s) + 5, 4), \
    TEL_START_LOADING((s) + 6, 3), TEL_ALLOC((s) + 7, 3, 0x00, 0x10, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 8, 1), TEL_ALLOC((s) + 9, 1, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 10, 2), TEL_ALLOC((s) + 11, 2, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_MEMORY_WRITE_8((s) + 12, 0x05, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_WRITE_8((s) + 13, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_WRITE_8((s) + 14, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_WRITE_8((s) + 15, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_MEMORY_READ_8((s) + 16, 0x05, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_READ_8((s) + 17, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_READ_8((s) + 18, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_READ_8((s) + 19, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_VALUE_WRITE_5((s) + 20, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 20, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_LOAD_COMPLETED((s) + 21, 4), TEL_LOAD_COMPLETED((s) + 22, 3), TEL_LOAD_COMPLETED((s) + 23, 2), \
    TEL_LOAD_COMPLETED((s) + 24, 1)

// State after Load ap1, uses 12 sequence numbers. The CRC16 of the segments (start value 1D0Fh, see
// test_prot_apci.cpp): octets 10h..17h 9A1Dh, octets 20h..27h 7CA4h, octets 30h..3Fh DB65h. Object 4 has no segment.
#define TEL_LOADED_AP1_N 12
#define TEL_CHECK_LOADED_AP1(s) \
    TEL_LOAD_STATE((s) + 0, 1, 0x01), TEL_LOAD_STATE((s) + 1, 2, 0x01), TEL_LOAD_STATE((s) + 2, 3, 0x01), \
    TEL_LOAD_STATE((s) + 3, 4, 0x01), TEL_LOAD_STATE((s) + 4, 5, 0x00), \
    TEL_TABLE_REFERENCE((s) + 5, 3, 0x37, 0x00), TEL_TABLE_REFERENCE((s) + 6, 1, 0x37, 0x10), \
    TEL_TABLE_REFERENCE((s) + 7, 2, 0x37, 0x18), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 8, 1, 0x00, 0x08, 0x9A, 0x1D), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 9, 2, 0x00, 0x08, 0x7C, 0xA4), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 10, 3, 0x00, 0x10, 0xDB, 0x65), \
    TEL_MCB_SIZE_CRC((s) + 11, 4, 0x00, 0x00, 0x00, 0x00), \
    TEL_CHECK_APPLICATION_RUNNING(1)

// Unload all (load procedure "all"), uses 5 sequence numbers
#define TEL_UNLOAD_ALL_N 5
#define TEL_UNLOAD_ALL(s) \
    TEL_UNLOAD((s) + 0, 1), TEL_UNLOAD((s) + 1, 2), TEL_UNLOAD((s) + 2, 3), TEL_UNLOAD((s) + 3, 4), \
    TEL_UNLOAD((s) + 4, 5)

// State after Unload all, uses 15 sequence numbers
#define TEL_UNLOADED_ALL_N 15
#define TEL_CHECK_UNLOADED_ALL(s) \
    TEL_LOAD_STATE((s) + 0, 1, 0x00), TEL_LOAD_STATE((s) + 1, 2, 0x00), TEL_LOAD_STATE((s) + 2, 3, 0x00), \
    TEL_LOAD_STATE((s) + 3, 4, 0x00), TEL_LOAD_STATE((s) + 4, 5, 0x00), \
    TEL_TABLE_REFERENCE((s) + 5, 1, 0x00, 0x00), TEL_TABLE_REFERENCE((s) + 6, 2, 0x00, 0x00), \
    TEL_TABLE_REFERENCE((s) + 7, 3, 0x00, 0x00), TEL_TABLE_REFERENCE((s) + 8, 4, 0x00, 0x00), \
    TEL_TABLE_REFERENCE((s) + 9, 5, 0x00, 0x00), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 10, 1, 0x00, 0x00, 0x00, 0x00), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 11, 2, 0x00, 0x00, 0x00, 0x00), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 12, 3, 0x00, 0x00, 0x00, 0x00), \
    TEL_MCB_SIZE_CRC((s) + 13, 4, 0x00, 0x00, 0x00, 0x00), \
    TEL_MCB_SIZE_CRC((s) + 14, 5, 0x00, 0x00, 0x00, 0x00), \
    TEL_CHECK_APPLICATION_RUNNING(0)

#define TEL_SEQ_LOADED_AP1 (TEL_LOAD_AP1_N)
#define TEL_SEQ_CHECKED_AP1 (TEL_LOAD_AP1_N + TEL_LOADED_AP1_N)

static Telegram loadAp1Telegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_CHECK_LOADED_AP1(TEL_SEQ_LOADED_AP1),
    // A_Restart ends the procedure, it is confirmed with a T_ACK
    {TEL_RX, 8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(TEL_SEQ_CHECKED_AP1), 0x80}},
    TEL_ACK_TX(TEL_SEQ_CHECKED_AP1),
    TEL_CHECK_APPLICATION_RUNNING(1),
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram unloadAllTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_CHECK_LOADED_AP1(TEL_SEQ_LOADED_AP1),
    TEL_UNLOAD_ALL(TEL_SEQ_CHECKED_AP1),
    TEL_CHECK_UNLOADED_ALL(TEL_SEQ_CHECKED_AP1 + TEL_UNLOAD_ALL_N),
    {END, 0, 0, 0, nullptr, {0}}
};

// the ETS repeats the download: the second run gets the same bases and CRCs
static Telegram loadAp1TwiceTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_CHECK_LOADED_AP1(TEL_SEQ_LOADED_AP1),
    TEL_LOAD_AP1(TEL_SEQ_CHECKED_AP1),
    TEL_CHECK_LOADED_AP1(TEL_SEQ_CHECKED_AP1 + TEL_LOAD_AP1_N),
    {END, 0, 0, 0, nullptr, {0}}
};

#define PROCEDURE_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
PROCEDURE_TEST_CASE(testCaseLoadAp1, "SYSTEM B procedure Load ap1", loadAp1Telegrams);
PROCEDURE_TEST_CASE(testCaseUnloadAll, "SYSTEM B procedure Unload all", unloadAllTelegrams);
PROCEDURE_TEST_CASE(testCaseLoadAp1Twice, "SYSTEM B procedure Load ap1 twice", loadAp1TwiceTelegrams);

TEST_CASE("SYSTEM B load procedures", "[protocol][load-procedure]")
{
    executeTest(BCU_07B0, &testCaseLoadAp1);
    executeTest(BCU_07B0, &testCaseUnloadAll);
    executeTest(BCU_07B0, &testCaseLoadAp1Twice);
}

// PID_RUN_STATE_CONTROL (06h) of the application program 1 (KNX 03_05_01 4.24.2.3): the run states Halted 00h,
// Running 01h and Terminated 03h (Table 95), the events No Operation 00h, Restart 01h and Stop 02h (Table 96). A
// write is answered with the run state read back.
// The property has the type PDT_CONTROL (4.24.2.1, note 94): one element, read as the run state of one octet, a
// write holds the event in its first octet, also in the 10 octets of a PDT_CONTROL write (03_07_03 PDT_CONTROL).
#define TEL_RUN_STATE(seq, state) TEL_VALUE_READ(seq, 4, 0x06), TEL_VALUE_RESPONSE_1(seq, 4, 0x06, state)
#define TEL_RUN_EVENT(seq, event, state) \
    TEL_VALUE_WRITE_1(seq, 4, 0x06, event), TEL_VALUE_RESPONSE_1(seq, 4, 0x06, state)
// a write with count and start index that is rejected: the response has no elements
#define TEL_RUN_EVENT_REJECTED(seq, count, start, event) \
    {TEL_RX, 13, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, 4, 0x06, (count) << 4, start, \
                              event}}, \
    TEL_ACK_TX(seq), \
    TEL_VALUE_RESPONSE_NEG(seq, 4, 0x06, start)

// a write of one element without the data octet, it is rejected: the response has no elements
#define TEL_RUN_EVENT_NO_DATA(seq) \
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, TPCI_DATA(seq), 0xD7, 4, 0x06, 0x10, 0x01}}, \
    TEL_ACK_TX(seq), \
    TEL_VALUE_RESPONSE_NEG(seq, 4, 0x06, 1)
// element 0 of the property: the number of elements is 1
#define TEL_RUN_ELEMENTS(seq) \
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, TPCI_DATA(seq), 0xD5, 4, 0x06, 0x10, 0x00}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(seq), 0xD6, 4, 0x06, 0x10, 0x00, \
                              0x00, 0x01}}, \
    TEL_ACK_RX(seq)
// a write of 10 octets, the event in the first octet
#define TEL_RUN_EVENT_10(seq, event, state) \
    {TEL_RX, 22, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x6F, TPCI_DATA(seq), 0xD7, 4, 0x06, 0x10, 0x01, event, \
                              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}}, \
    TEL_ACK_TX(seq), \
    TEL_VALUE_RESPONSE_1(seq, 4, 0x06, state)

// The restart of the BCU is observed by its effect: a scheduled restart makes loop() send the T_Disconnect of the
// direct connection before the restart (03_05_02 3.7.1.1), the device is connected in these tests. So after loop() a
// frame waits to be sent if the event Restart scheduled a restart, and none waits if it did not.
// step function (variable = 1: a restart is scheduled, 0: none)
static void checkScheduledRestart([[maybe_unused]] void* state, unsigned int restartScheduled)
{
    if (restartScheduled != 0)
    {
        CHECK(bcuUnderTest->bus->sendingFrame());
    }
    else
    {
        CHECK_FALSE(bcuUnderTest->bus->sendingFrame());
    }
}
static constexpr unsigned int NO_RESTART = 0;
static constexpr unsigned int RESTART_SCHEDULED = 1;
#define TEL_CHECK_RESTART(scheduled) {LOOP, 0, 1, scheduled, checkScheduledRestart, {0}}
// the device disconnects before the restart like with A_Restart (03_05_02 3.7.1.1)
#define TEL_DEVICE_DISCONNECT {TEL_TX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0x81}}

// Stop takes the loaded application to Terminated, it does not run; Stop and No Operation keep Terminated
static Telegram runStopTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_STATE(TEL_SEQ_LOADED_AP1, 0x01),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 1, 0x02, 0x03),
    TEL_CHECK_APPLICATION_RUNNING(0),
    TEL_RUN_STATE(TEL_SEQ_LOADED_AP1 + 2, 0x03),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 3, 0x02, 0x03),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 4, 0x00, 0x03),
    TEL_CHECK_APPLICATION_RUNNING(0),
    TEL_CHECK_RESTART(NO_RESTART),
    {END, 0, 0, 0, nullptr, {0}}
};

// Restart of the stopped application: Running, the device restarts after the response
static Telegram runRestartTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1, 0x02, 0x03),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 1, 0x01, 0x01),
    TEL_CHECK_APPLICATION_RUNNING(1),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    {LOOP, 0, 1, 0, nullptr, {0}},
    TEL_DEVICE_DISCONNECT,
    {END, 0, 0, 0, nullptr, {0}}
};

// No Operation and the unknown events 03h and FFh (4.24.2.3.3: ignored) leave the running application unchanged
static Telegram runNoOperationTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1, 0x00, 0x01),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 1, 0x03, 0x01),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 2, 0xFF, 0x01),
    TEL_CHECK_APPLICATION_RUNNING(1),
    TEL_CHECK_RESTART(NO_RESTART),
    {END, 0, 0, 0, nullptr, {0}}
};

// The application program 1 is not loaded: Halted, Stop and Restart do not change it and the device does not restart.
// Load ap1 then starts the application.
static Telegram runNotLoadedTelegrams[] =
{
    TEL_CONNECT,
    TEL_RUN_STATE(0, 0x00),
    TEL_RUN_EVENT(1, 0x02, 0x00),
    TEL_RUN_EVENT(2, 0x01, 0x00),
    TEL_RUN_EVENT(3, 0x00, 0x00),
    TEL_CHECK_RESTART(NO_RESTART),
    TEL_LOAD_AP1(4),
    TEL_RUN_STATE(4 + TEL_LOAD_AP1_N, 0x01),
    TEL_CHECK_APPLICATION_RUNNING(1),
    {END, 0, 0, 0, nullptr, {0}}
};

// Unload takes the stopped application to Halted, Load ap1 starts it again (Table 97, Figure 65)
static Telegram runStopReloadTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1, 0x02, 0x03),
    TEL_LOAD_AP1(TEL_SEQ_LOADED_AP1 + 1),
    TEL_RUN_STATE(TEL_SEQ_LOADED_AP1 + 1 + TEL_LOAD_AP1_N, 0x01),
    TEL_CHECK_APPLICATION_RUNNING(1),
    {END, 0, 0, 0, nullptr, {0}}
};

// A write without the data octet is rejected, the state is unchanged
static Telegram runNoDataTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_EVENT_NO_DATA(TEL_SEQ_LOADED_AP1),
    TEL_RUN_STATE(TEL_SEQ_LOADED_AP1 + 1, 0x01),
    TEL_CHECK_APPLICATION_RUNNING(1),
    TEL_CHECK_RESTART(NO_RESTART),
    {END, 0, 0, 0, nullptr, {0}}
};

// Format of PDT_CONTROL: one element of one octet, a write of 10 octets is the event of its first octet
static Telegram runFormatTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_ELEMENTS(TEL_SEQ_LOADED_AP1),
    TEL_RUN_STATE(TEL_SEQ_LOADED_AP1 + 1, 0x01),
    TEL_RUN_EVENT_10(TEL_SEQ_LOADED_AP1 + 2, 0x02, 0x03),
    TEL_CHECK_APPLICATION_RUNNING(0),
    TEL_RUN_EVENT_10(TEL_SEQ_LOADED_AP1 + 3, 0x00, 0x03),
    TEL_RUN_EVENT(TEL_SEQ_LOADED_AP1 + 4, 0x01, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    {END, 0, 0, 0, nullptr, {0}}
};

// One element at the start index 1 only: count 0, count 2, start index 0 and 2 are rejected, the state is unchanged
static Telegram runRejectedTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1(0),
    TEL_RUN_EVENT_REJECTED(TEL_SEQ_LOADED_AP1, 0, 1, 0x02),
    TEL_RUN_EVENT_REJECTED(TEL_SEQ_LOADED_AP1 + 1, 2, 1, 0x02),
    TEL_RUN_EVENT_REJECTED(TEL_SEQ_LOADED_AP1 + 2, 1, 0, 0x02),
    TEL_RUN_EVENT_REJECTED(TEL_SEQ_LOADED_AP1 + 3, 1, 2, 0x02),
    TEL_RUN_STATE(TEL_SEQ_LOADED_AP1 + 4, 0x01),
    TEL_CHECK_APPLICATION_RUNNING(1),
    {END, 0, 0, 0, nullptr, {0}}
};

// PID_RUN_STATE_CONTROL of the application program 2 (interface program, 06 Profiles A.2.7, column 07B0h "3/(3)") in
// the minimum implementation of KNX 03_05_01 4.24.2.1: read only, it shows the current state. The executable part can
// only run if it is Loaded (4.24.2.3.4): Running in Loaded, Halted ("halted or not loaded", Table 95) in Unloaded,
// Loading and Error. A write is rejected like for every read only property, the response has no elements. The
// application program 1 does not follow the object 5, it stays Halted while it is not loaded.
static constexpr uint8_t INTERFACE_PROGRAM = 5;
static constexpr uint8_t RUN_STATE_HALTED_TABLE_95 = 0x00;
static constexpr uint8_t RUN_STATE_RUNNING_TABLE_95 = 0x01;
static constexpr uint8_t RUN_EVENT_STOP_TABLE_96 = 0x02;
static constexpr uint8_t START_INDEX = 1;
static constexpr uint8_t LOAD_STATE_ERROR = 0x03;
static Telegram interfaceProgramRunStateTelegrams[] =
{
    TEL_CONNECT,
    TEL_VALUE_READ(0, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    TEL_VALUE_RESPONSE_1(0, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    TEL_START_LOADING(1, INTERFACE_PROGRAM),
    TEL_VALUE_READ(2, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    TEL_VALUE_RESPONSE_1(2, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    TEL_LOAD_COMPLETED(3, INTERFACE_PROGRAM),
    TEL_VALUE_READ(4, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    TEL_VALUE_RESPONSE_1(4, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_RUNNING_TABLE_95),
    TEL_RUN_STATE(5, RUN_STATE_HALTED_TABLE_95),
    TEL_VALUE_WRITE_1(6, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_EVENT_STOP_TABLE_96),
    TEL_VALUE_RESPONSE_NEG(6, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, START_INDEX),
    TEL_VALUE_READ(7, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    TEL_VALUE_RESPONSE_1(7, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_RUNNING_TABLE_95),
    TEL_UNLOAD(8, INTERFACE_PROGRAM),
    TEL_VALUE_READ(9, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    TEL_VALUE_RESPONSE_1(9, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    // Error: a data relative allocation of size 0 (03_07_02 20.011, code 8)
    TEL_START_LOADING(10, INTERFACE_PROGRAM),
    TEL_ALLOC(11, INTERFACE_PROGRAM, 0x00, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_VALUE_READ(12, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    TEL_VALUE_RESPONSE_1(12, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    {END, 0, 0, 0, nullptr, {0}}
};

PROCEDURE_TEST_CASE(testCaseRunStop, "SYSTEM B run state event Stop", runStopTelegrams);
PROCEDURE_TEST_CASE(testCaseRunRestart, "SYSTEM B run state event Restart", runRestartTelegrams);
PROCEDURE_TEST_CASE(testCaseRunNoOperation, "SYSTEM B run state events No Operation and unknown",
                    runNoOperationTelegrams);
PROCEDURE_TEST_CASE(testCaseRunNotLoaded, "SYSTEM B run state events while not loaded", runNotLoadedTelegrams);
PROCEDURE_TEST_CASE(testCaseRunStopReload, "SYSTEM B run state after Stop and Load ap1", runStopReloadTelegrams);
PROCEDURE_TEST_CASE(testCaseRunRejected, "SYSTEM B run state write rejected", runRejectedTelegrams);
PROCEDURE_TEST_CASE(testCaseRunNoData, "SYSTEM B run state write without data", runNoDataTelegrams);
PROCEDURE_TEST_CASE(testCaseRunFormat, "SYSTEM B run state format PDT_CONTROL", runFormatTelegrams);
PROCEDURE_TEST_CASE(testCaseInterfaceProgramRunState, "SYSTEM B run state of the application program 2",
                    interfaceProgramRunStateTelegrams);

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL write: Stop", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunStop);
}

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL write: Restart", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunRestart);
}

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL write: No Operation and unknown events", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunNoOperation);
}

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL write: application program 1 not loaded", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunNotLoaded);
    executeTest(BCU_07B0, &testCaseRunStopReload);
}

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL write: rejected requests", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunRejected);
}

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL write without data octet", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunNoData);
}

TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL format PDT_CONTROL", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseRunFormat);
}

// 06 Profiles A.2.7 and KNX 03_05_01 4.24.2.1, 4.24.2.3.4: the run state of the object 5 follows its load state
TEST_CASE("SYSTEM B PID_RUN_STATE_CONTROL of the application program 2", "[protocol][run-state][systemB]")
{
    executeTest(BCU_07B0, &testCaseInterfaceProgramRunState);
}
