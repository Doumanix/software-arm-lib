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

// State after Load ap1 (prot_systemb_telegrams.h), uses 12 sequence numbers. Object 4 has no segment.
#define TEL_LOADED_AP1_N 12
static Telegrams telCheckLoadedAp1(const int s)
{
    return telegrams(
        telLoadState((s) + 0, 1, 0x01), telLoadState((s) + 1, 2, 0x01), telLoadState((s) + 2, 3, 0x01),
        telLoadState((s) + 3, 4, 0x01), telLoadState((s) + 4, 5, 0x00),
        telTableReference((s) + 5, 3, 0x37, 0x00), telTableReference((s) + 6, 1, 0x37, 0x10),
        telTableReference((s) + 7, 2, 0x37, 0x18),
        telTableMcbSizeCrc((s) + 8, 1, 0x00, 0x08, 0x9A, 0x1D),
        telTableMcbSizeCrc((s) + 9, 2, 0x00, 0x08, 0x7C, 0xA4),
        telTableMcbSizeCrc((s) + 10, 3, 0x00, 0x10, 0xC3, 0x19),
        telMcbSizeCrc((s) + 11, 4, 0x00, 0x00, 0x00, 0x00),
        telCheckApplicationRunning(1));
}

// Unload all (load procedure "all"), uses 5 sequence numbers
#define TEL_UNLOAD_ALL_N 5
static Telegrams telUnloadAll(const int s)
{
    return telegrams(
        telUnload((s) + 0, 1), telUnload((s) + 1, 2), telUnload((s) + 2, 3), telUnload((s) + 3, 4),
        telUnload((s) + 4, 5));
}

// State after Unload all, uses 15 sequence numbers
#define TEL_UNLOADED_ALL_N 15
static Telegrams telCheckUnloadedAll(const int s)
{
    return telegrams(
        telLoadState((s) + 0, 1, 0x00), telLoadState((s) + 1, 2, 0x00), telLoadState((s) + 2, 3, 0x00),
        telLoadState((s) + 3, 4, 0x00), telLoadState((s) + 4, 5, 0x00),
        telTableReference((s) + 5, 1, 0x00, 0x00), telTableReference((s) + 6, 2, 0x00, 0x00),
        telTableReference((s) + 7, 3, 0x00, 0x00), telTableReference((s) + 8, 4, 0x00, 0x00),
        telTableReference((s) + 9, 5, 0x00, 0x00),
        telTableMcbSizeCrc((s) + 10, 1, 0x00, 0x00, 0x00, 0x00),
        telTableMcbSizeCrc((s) + 11, 2, 0x00, 0x00, 0x00, 0x00),
        telTableMcbSizeCrc((s) + 12, 3, 0x00, 0x00, 0x00, 0x00),
        telMcbSizeCrc((s) + 13, 4, 0x00, 0x00, 0x00, 0x00),
        telMcbSizeCrc((s) + 14, 5, 0x00, 0x00, 0x00, 0x00),
        telCheckApplicationRunning(0));
}

#define TEL_SEQ_LOADED_AP1 (TEL_LOAD_AP1_N)
#define TEL_SEQ_CHECKED_AP1 (TEL_LOAD_AP1_N + TEL_LOADED_AP1_N)

static Telegrams loadAp1Telegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telCheckLoadedAp1(TEL_SEQ_LOADED_AP1),
    // A_Restart ends the procedure, it is confirmed with a T_ACK
    tel(TEL_RX, 8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(TEL_SEQ_CHECKED_AP1), 0x80}),
    telAckTx(TEL_SEQ_CHECKED_AP1),
    telCheckApplicationRunning(1),
    tel(END, 0, 0, 0, nullptr, {0}));

static Telegrams unloadAllTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telCheckLoadedAp1(TEL_SEQ_LOADED_AP1),
    telUnloadAll(TEL_SEQ_CHECKED_AP1),
    telCheckUnloadedAll(TEL_SEQ_CHECKED_AP1 + TEL_UNLOAD_ALL_N),
    tel(END, 0, 0, 0, nullptr, {0}));

// the ETS repeats the download: the second run gets the same bases and CRCs
static Telegrams loadAp1TwiceTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telCheckLoadedAp1(TEL_SEQ_LOADED_AP1),
    telLoadAp1(TEL_SEQ_CHECKED_AP1),
    telCheckLoadedAp1(TEL_SEQ_CHECKED_AP1 + TEL_LOAD_AP1_N),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseLoadAp1 =
    makeSystemBTestCase("SYSTEM B procedure Load ap1", loadAp1Telegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseUnloadAll =
    makeSystemBTestCase("SYSTEM B procedure Unload all", unloadAllTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseLoadAp1Twice =
    makeSystemBTestCase("SYSTEM B procedure Load ap1 twice",
                        loadAp1TwiceTelegrams.data(), systemBSetupVerifyMode, nullptr);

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
static Telegrams telRunState(const int seq, const int state)
{
    return telegrams(
        telValueRead(seq, 4, 0x06), telValueResponse1(seq, 4, 0x06, state));
}
static Telegrams telRunEvent(const int seq, const int event, const int state)
{
    return telegrams(
        telValueWrite1(seq, 4, 0x06, event), telValueResponse1(seq, 4, 0x06, state));
}
// a write with count and start index that is rejected: the response has no elements
static Telegrams telRunEventRejected(const int seq, const int count, const int start, const int event)
{
    return telegrams(
        tel(TEL_RX, 13, 0, 0, nullptr,
        {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7, 4, 0x06, (count) << 4, start,
        event}),
        telAckTx(seq),
        telValueResponseNeg(seq, 4, 0x06, start));
}

// a write of one element without the data octet, it is rejected: the response has no elements
static Telegrams telRunEventNoData(const int seq)
{
    return telegrams(
        tel(TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, tpciData(seq), 0xD7, 4, 0x06, 0x10, 0x01}),
        telAckTx(seq),
        telValueResponseNeg(seq, 4, 0x06, 1));
}
// element 0 of the property: the number of elements is 1
static Telegrams telRunElements(const int seq)
{
    return telegrams(
        tel(TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, tpciData(seq), 0xD5, 4, 0x06, 0x10, 0x00}),
        telAckTx(seq),
        tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq), 0xD6, 4, 0x06, 0x10, 0x00,
        0x00, 0x01}),
        telAckRx(seq));
}
// a write of 10 octets, the event in the first octet
static Telegrams telRunEvent10(const int seq, const int event, const int state)
{
    return telegrams(
        tel(TEL_RX, 22, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x6F, tpciData(seq), 0xD7, 4, 0x06, 0x10, 0x01,
            event,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}),
        telAckTx(seq),
        telValueResponse1(seq, 4, 0x06, state));
}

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
static Telegrams telCheckRestart(const int scheduled)
{
    return telegrams(
        tel(LOOP, 0, 1, scheduled, checkScheduledRestart, {0}));
}
// the device disconnects before the restart like with A_Restart (03_05_02 3.7.1.1)
static Telegrams telDeviceDisconnect()
{
    return telegrams(
        tel(TEL_TX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0x81}));
}

// Stop takes the loaded application to Terminated, it does not run; Stop and No Operation keep Terminated
static Telegrams runStopTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunState(TEL_SEQ_LOADED_AP1, 0x01),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 1, 0x02, 0x03),
    telCheckApplicationRunning(0),
    telRunState(TEL_SEQ_LOADED_AP1 + 2, 0x03),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 3, 0x02, 0x03),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 4, 0x00, 0x03),
    telCheckApplicationRunning(0),
    telCheckRestart(NO_RESTART),
    tel(END, 0, 0, 0, nullptr, {0}));

// Restart of the stopped application: Running, the device restarts after the response
static Telegrams runRestartTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunEvent(TEL_SEQ_LOADED_AP1, 0x02, 0x03),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 1, 0x01, 0x01),
    telCheckApplicationRunning(1),
    telCheckRestart(RESTART_SCHEDULED),
    tel(LOOP, 0, 1, 0, nullptr, {0}),
    telDeviceDisconnect(),
    tel(END, 0, 0, 0, nullptr, {0}));

// No Operation and the unknown events 03h and FFh (4.24.2.3.3: ignored) leave the running application unchanged
static Telegrams runNoOperationTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunEvent(TEL_SEQ_LOADED_AP1, 0x00, 0x01),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 1, 0x03, 0x01),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 2, 0xFF, 0x01),
    telCheckApplicationRunning(1),
    telCheckRestart(NO_RESTART),
    tel(END, 0, 0, 0, nullptr, {0}));

// The application program 1 is not loaded: Halted, Stop and Restart do not change it and the device does not restart.
// Load ap1 then starts the application.
static Telegrams runNotLoadedTelegrams = telegrams(
    telConnect(),
    telRunState(0, 0x00),
    telRunEvent(1, 0x02, 0x00),
    telRunEvent(2, 0x01, 0x00),
    telRunEvent(3, 0x00, 0x00),
    telCheckRestart(NO_RESTART),
    telLoadAp1(4),
    telRunState(4 + TEL_LOAD_AP1_N, 0x01),
    telCheckApplicationRunning(1),
    tel(END, 0, 0, 0, nullptr, {0}));

// Unload takes the stopped application to Halted, Load ap1 starts it again (Table 97, Figure 65)
static Telegrams runStopReloadTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunEvent(TEL_SEQ_LOADED_AP1, 0x02, 0x03),
    telLoadAp1(TEL_SEQ_LOADED_AP1 + 1),
    telRunState(TEL_SEQ_LOADED_AP1 + 1 + TEL_LOAD_AP1_N, 0x01),
    telCheckApplicationRunning(1),
    tel(END, 0, 0, 0, nullptr, {0}));

// A write without the data octet is rejected, the state is unchanged
static Telegrams runNoDataTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunEventNoData(TEL_SEQ_LOADED_AP1),
    telRunState(TEL_SEQ_LOADED_AP1 + 1, 0x01),
    telCheckApplicationRunning(1),
    telCheckRestart(NO_RESTART),
    tel(END, 0, 0, 0, nullptr, {0}));

// Format of PDT_CONTROL: one element of one octet, a write of 10 octets is the event of its first octet
static Telegrams runFormatTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunElements(TEL_SEQ_LOADED_AP1),
    telRunState(TEL_SEQ_LOADED_AP1 + 1, 0x01),
    telRunEvent10(TEL_SEQ_LOADED_AP1 + 2, 0x02, 0x03),
    telCheckApplicationRunning(0),
    telRunEvent10(TEL_SEQ_LOADED_AP1 + 3, 0x00, 0x03),
    telRunEvent(TEL_SEQ_LOADED_AP1 + 4, 0x01, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    tel(END, 0, 0, 0, nullptr, {0}));

// One element at the start index 1 only: count 0, count 2, start index 0 and 2 are rejected, the state is unchanged
static Telegrams runRejectedTelegrams = telegrams(
    telConnect(),
    telLoadAp1(0),
    telRunEventRejected(TEL_SEQ_LOADED_AP1, 0, 1, 0x02),
    telRunEventRejected(TEL_SEQ_LOADED_AP1 + 1, 2, 1, 0x02),
    telRunEventRejected(TEL_SEQ_LOADED_AP1 + 2, 1, 0, 0x02),
    telRunEventRejected(TEL_SEQ_LOADED_AP1 + 3, 1, 2, 0x02),
    telRunState(TEL_SEQ_LOADED_AP1 + 4, 0x01),
    telCheckApplicationRunning(1),
    tel(END, 0, 0, 0, nullptr, {0}));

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
static Telegrams interfaceProgramRunStateTelegrams = telegrams(
    telConnect(),
    telValueRead(0, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    telValueResponse1(0, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    telStartLoading(1, INTERFACE_PROGRAM),
    telValueRead(2, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    telValueResponse1(2, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    telLoadCompleted(3, INTERFACE_PROGRAM),
    telValueRead(4, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    telValueResponse1(4, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_RUNNING_TABLE_95),
    telRunState(5, RUN_STATE_HALTED_TABLE_95),
    telValueWrite1(6, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_EVENT_STOP_TABLE_96),
    telValueResponseNeg(6, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, START_INDEX),
    telValueRead(7, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    telValueResponse1(7, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_RUNNING_TABLE_95),
    telUnload(8, INTERFACE_PROGRAM),
    telValueRead(9, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    telValueResponse1(9, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    // Error: a data relative allocation of size 0 (03_07_02 20.011, code 8)
    telStartLoading(10, INTERFACE_PROGRAM),
    telAlloc(11, INTERFACE_PROGRAM, 0x00, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    telValueRead(12, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL),
    telValueResponse1(12, INTERFACE_PROGRAM, PID_RUN_STATE_CONTROL, RUN_STATE_HALTED_TABLE_95),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseRunStop =
    makeSystemBTestCase("SYSTEM B run state event Stop", runStopTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunRestart =
    makeSystemBTestCase("SYSTEM B run state event Restart",
                        runRestartTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunNoOperation =
    makeSystemBTestCase("SYSTEM B run state events No Operation and unknown",
                        runNoOperationTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunNotLoaded =
    makeSystemBTestCase("SYSTEM B run state events while not loaded",
                        runNotLoadedTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunStopReload =
    makeSystemBTestCase("SYSTEM B run state after Stop and Load ap1",
                        runStopReloadTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunRejected =
    makeSystemBTestCase("SYSTEM B run state write rejected",
                        runRejectedTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunNoData =
    makeSystemBTestCase("SYSTEM B run state write without data",
                        runNoDataTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseRunFormat =
    makeSystemBTestCase("SYSTEM B run state format PDT_CONTROL",
                        runFormatTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseInterfaceProgramRunState =
    makeSystemBTestCase("SYSTEM B run state of the application program 2",
                        interfaceProgramRunStateTelegrams.data(), systemBSetupVerifyMode, nullptr);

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
