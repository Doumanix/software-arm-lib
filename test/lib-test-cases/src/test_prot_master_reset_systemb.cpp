/*
 * Protocol tests of the Master Reset (A_Restart with an Erase Code, KNX Spec 03_05_02 3.7.1.2) and of A_Key_Write
 * (03_03_07 3.5.8) of SYSTEM B (mask version 07B0h).
 * Supported Erase Codes are 01h (Confirmed Restart), 02h (Factory Reset) and 07h (Factory Reset without IA). The
 * other Erase Codes are answered with "Unsupported Erase Code", Process Time 0 and without restart.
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
#define DEFAULT_KNX_ADDRESS (0xFFFF) // default individual address 15.15.255

#define PID_ERROR_CODE_TEST (0x1C)
#define LoadStateError (0x03)
#define ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY (0x06)

// The reset of the device is observed by the callback that the BCU calls directly before the reset
// (UsrCallbackType::reset). The host test cannot run the reset itself: it waits for a state of the simulated bus that
// only its interrupts reach. So the callback takes a snapshot of the user EEPROM image at this point, which is what the
// flush writes to the flash, and stops the loop of the BCU with an exception.
struct ResetReached
{
};

struct EepromSnapshot
{
    uint16_t ownAddress;
    uint8_t iaInEeprom[2]; // the individual address at its fixed place in the EEPROM image
    bool modified;
    uint8_t loadState[5];  // objects 1 to 5
    uint8_t errorCode[5];
    uint32_t tableAddr[5];
    uint32_t mcbSize[5];
    uint32_t allocationSize[5];
    uint8_t mcbAccess[5];
    uint8_t table1[8];  // address table
    uint8_t table2[8];  // association table
    uint8_t table3[16]; // group object table
    uint32_t allocationUsed; // the number of octets other than 00h in the whole memory of the allocation
};

// the number of octets other than 00h in the memory that the data relative allocation hands out (03_05_03 3.5.1.2)
static uint32_t countAllocationUsed()
{
    static constexpr uint32_t READ_CHUNK_SIZE = 64;
    static_assert((UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START) % READ_CHUNK_SIZE == 0,
                  "the allocation is read in whole chunks");
    uint32_t used = 0;
    for (uint32_t address = UserEepromSYSTEMB::ALLOCATION_START; address < UserEepromSYSTEMB::ALLOCATION_END;
         address += READ_CHUNK_SIZE)
    {
        uint8_t chunk[READ_CHUNK_SIZE];
        REQUIRE(bcuUnderTest->readUserMemory(address, chunk, sizeof(chunk)));
        for (const uint8_t octet : chunk)
        {
            if (octet != 0)
            {
                used++;
            }
        }
    }
    return used;
}

class ResetCallback : public UsrCallback
{
public:
    void Notify(const UsrCallbackType type) override
    {
        if (type != UsrCallbackType::reset)
        {
            return;
        }

        resetCount++;
        auto* eeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
        snapshot.ownAddress = bcuUnderTest->ownAddress();
        const uint8_t* ia = bcuUnderTest->userMemoryPtr(eeprom->startAddr() + UserEepromBCU1::addrTabOffset);
        snapshot.iaInEeprom[0] = ia[0];
        snapshot.iaInEeprom[1] = ia[1];
        snapshot.modified = eeprom->isModified();
        for (uint32_t i = 0; i < 5; i++)
        {
            snapshot.loadState[i] = eeprom->loadState(i + 1);
            snapshot.errorCode[i] = eeprom->errorCode(i);
            snapshot.tableAddr[i] = eeprom->tableAddr(i);
            snapshot.mcbSize[i] = eeprom->mcbSize(i);
            snapshot.allocationSize[i] = eeprom->allocationSize(i);
            snapshot.mcbAccess[i] = eeprom->mcbAccess(i);
        }
        memcpy(snapshot.table1, bcuUnderTest->userMemoryPtr(0x3710), sizeof(snapshot.table1));
        memcpy(snapshot.table2, bcuUnderTest->userMemoryPtr(0x3718), sizeof(snapshot.table2));
        memcpy(snapshot.table3, bcuUnderTest->userMemoryPtr(0x3700), sizeof(snapshot.table3));
        snapshot.allocationUsed = countAllocationUsed();
        throw ResetReached();
    }

    unsigned int resetCount = 0;
    EepromSnapshot snapshot = {};
};

static ResetCallback resetCallback;

// the ETS writes the tables with the verify mode, a write is answered with the written data
static void tc_setup(Telegram* tel, uint16_t telCount)
{
    resetCallback.resetCount = 0;
    bcuUnderTest->setUsrCallback(&resetCallback);
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
    bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
}

// The restart of the BCU is observed by its effect: a scheduled restart makes loop() send the T_Disconnect of the
// direct connection before the restart (03_05_02 3.7.1.1), the device is connected in these tests. So after loop() a
// frame waits to be sent if the Master Reset scheduled a restart, and none waits if it did not.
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

// Number of calls of loop() that the restart needs at most: the timeout has expired, the reset is the first action
static constexpr int RESTART_LOOP_LIMIT = 4;

// The restart is executed after its timeout (250 ms): run the BCU until the callback stops it before the reset.
// Without the callback the reset would wait in Bus::end() for a state of the simulated bus that only its interrupts
// reach, the test would hang. A stopped bus is paused already, so the loop returns and the test fails below instead.
static void runUntilReset([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    bool resetReached = false;
    bcuUnderTest->bus->stopImmediately();
    try
    {
        for (int i = 0; i < RESTART_LOOP_LIMIT; i++)
        {
            bcuUnderTest->loop();
        }
    }
    catch (const ResetReached&)
    {
        resetReached = true;
    }
    CHECK(resetReached);
}
#define TEL_RESTART_TIMEOUT {TIMER_TICK, 300, 0, 0, nullptr, {}}, {LOOP, 0, 0, 0, runUntilReset, {0}}

// the data of the start state below
static const uint8_t startTable1[8] = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17};
static const uint8_t startTable2[8] = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27};
static const uint8_t startTable3[16] = {0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37,
                                        0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F};

// the octets other than 00h of the three tables of the start state: all but the two 00h at the start of startTable3
static constexpr uint32_t START_TABLE3_ZERO_OCTETS = 2;
static constexpr uint32_t START_ALLOCATION_USED =
    sizeof(startTable1) + sizeof(startTable2) + sizeof(startTable3) - START_TABLE3_ZERO_OCTETS;

// step function to check the snapshot of a Factory Reset (variable = the individual address at the reset)
static void checkResetImage([[maybe_unused]] void* state, unsigned int expectedAddress)
{
    const EepromSnapshot& snap = resetCallback.snapshot;
    CHECK(resetCallback.resetCount == 1);
    CHECK(snap.ownAddress == expectedAddress);
    CHECK(snap.iaInEeprom[0] == (expectedAddress >> 8));
    CHECK(snap.iaInEeprom[1] == (expectedAddress & 0xFF));
    CHECK(snap.modified); // the flush writes the changes to the flash
    const uint8_t resetMcbAccess[5] = {0x33, 0x33, 0x33, 0, 0};
    for (int i = 0; i < 5; i++)
    {
        CHECK(snap.loadState[i] == 0); // Unloaded
        CHECK(snap.errorCode[i] == 0);
        CHECK(snap.mcbSize[i] == 0);
        CHECK(snap.allocationSize[i] == 0);
        CHECK(snap.mcbAccess[i] == resetMcbAccess[i]); // the lowest access level for the objects 1 to 3
        CHECK(snap.tableAddr[i] == 0); // no memory allocated, like after an Unload (03_05_03 3.5.1.2 p. 40)
    }
    const uint8_t zero[sizeof(snap.table3)] = {0};
    CHECK(memcmp(snap.table1, zero, sizeof(snap.table1)) == 0);
    CHECK(memcmp(snap.table2, zero, sizeof(snap.table2)) == 0);
    CHECK(memcmp(snap.table3, zero, sizeof(snap.table3)) == 0);
    // the memory that is not allocated any more is set to 00h, whichever table used it (03_05_02 3.7.1.2.3.2.2)
    CHECK(snap.allocationUsed == 0);
}
#define TEL_CHECK_RESET_IMAGE(address) {LOOP, 0, 0, address, checkResetImage, {0}}

// step function to check the snapshot of a Confirmed Restart: the device was reset once and nothing was changed
static void checkResetUnchanged([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    const EepromSnapshot& snap = resetCallback.snapshot;
    CHECK(resetCallback.resetCount == 1);
    CHECK(snap.ownAddress == OWN_KNX_ADDRESS);
    CHECK(snap.iaInEeprom[0] == (OWN_KNX_ADDRESS >> 8));
    CHECK(snap.iaInEeprom[1] == (OWN_KNX_ADDRESS & 0xFF));
    const uint8_t startLoadState[5] = {1, 1, 1, 1, LoadStateError};
    const uint8_t startErrorCode[5] = {0, 0, 0, 0, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY};
    const uint32_t startTableAddr[5] = {0x3710, 0x3718, 0x3700, 0, 0};
    const uint32_t startMcbSize[5] = {8, 8, 16, 0, 0};
    for (int i = 0; i < 5; i++)
    {
        CHECK(snap.loadState[i] == startLoadState[i]);
        CHECK(snap.errorCode[i] == startErrorCode[i]);
        CHECK(snap.tableAddr[i] == startTableAddr[i]);
        CHECK(snap.mcbSize[i] == startMcbSize[i]);
        CHECK(snap.allocationSize[i] == startMcbSize[i]);
    }
    CHECK(memcmp(snap.table1, startTable1, sizeof(startTable1)) == 0);
    CHECK(memcmp(snap.table2, startTable2, sizeof(startTable2)) == 0);
    CHECK(memcmp(snap.table3, startTable3, sizeof(startTable3)) == 0);
    CHECK(snap.allocationUsed == START_ALLOCATION_USED);
}
#define TEL_CHECK_RESET_UNCHANGED {LOOP, 0, 0, 0, checkResetUnchanged, {0}}

// step function to check that the device was not reset
static void checkNoReset([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    CHECK(resetCallback.resetCount == 0);
}
#define TEL_CHECK_NO_RESET {LOOP, 0, 0, 0, checkNoReset, {0}}

// step function to check the memory of the allocation now (variable = the number of octets other than 00h)
static void checkAllocationUsed([[maybe_unused]] void* state, unsigned int expectedUsed)
{
    CHECK(countAllocationUsed() == expectedUsed);
}

// step function to check the snapshot of a Factory Reset: the memory of the allocation was set to 00h
static void checkAllocationErased([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    CHECK(resetCallback.resetCount == 1);
    CHECK(resetCallback.snapshot.allocationUsed == 0);
}

// step function to check the individual address of the device (variable = expected address)
static void checkOwnAddress([[maybe_unused]] void* state, unsigned int expectedAddress)
{
    CHECK(bcuUnderTest->ownAddress() == expectedAddress);
}
#define TEL_CHECK_OWN_ADDRESS(address) {LOOP, 0, 0, address, checkOwnAddress, {0}}

#define TEL_ERROR_CODE(seq, obj, code) TEL_VALUE_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_VALUE_RESPONSE_1(seq, obj, PID_ERROR_CODE_TEST, code)

// A_Restart with restart type 1 (Master Reset), the Erase Code and the Channel Number, confirmed with a T_ACK
#define TEL_MASTER_RESET(seq, eraseCode, channel) \
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0x81, eraseCode, channel}}, \
    TEL_ACK_TX(seq)
// A_Restart_Response with the Error Code and the Process Time (2 octets, in seconds)
#define TEL_MASTER_RESET_RESPONSE(seq, errorCode, timeH, timeL) \
    {TEL_TX, 11, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, TPCI_DATA(seq), 0xA1, errorCode, timeH, timeL}}, \
    TEL_ACK_RX(seq)
#define TEL_ERROR_UNSUPPORTED_ERASE_CODE(seq, eraseCode) \
    TEL_MASTER_RESET(seq, eraseCode, 0x00), TEL_MASTER_RESET_RESPONSE(seq, 0x02, 0x00, 0x00), \
    TEL_CHECK_RESTART(NO_RESTART)
// the device disconnects before the restart (3.7.1.1)
#define TEL_DEVICE_DISCONNECT {TEL_TX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0x81}}

#define TEL_UNLOAD(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x04, 0x00)
#define TEL_LOAD_COMPLETED(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x02, 0x01)

// Load ap1 (load procedure "ap1") with 25 sequence numbers, see test_prot_load_procedure_systemb.cpp: the tables 3, 1
// and 2 (sizes 16, 8 and 8 octets) are allocated at 0x3700, 0x3710 and 0x3718 and hold the octets 00h, 00h, 32h..3Fh,
// 10h..17h and 20h..27h. The group object table (object 3) starts with the number of group objects 0000h, so the
// running application does not evaluate it. The CRC16 of the segments are 9A1Dh (object 1), 7CA4h (object 2) and
// C319h (object 3).
#define TEL_LOAD_AP1_N 25
#define TEL_LOAD_AP1(s) \
    TEL_UNLOAD((s) + 0, 5), TEL_UNLOAD((s) + 1, 4), TEL_UNLOAD((s) + 2, 3), TEL_UNLOAD((s) + 3, 2), \
    TEL_UNLOAD((s) + 4, 1), \
    TEL_START_LOADING((s) + 5, 4), \
    TEL_START_LOADING((s) + 6, 3), TEL_ALLOC((s) + 7, 3, 0x00, 0x10, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 8, 1), TEL_ALLOC((s) + 9, 1, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 10, 2), TEL_ALLOC((s) + 11, 2, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_MEMORY_WRITE_8((s) + 12, 0x05, 0x00, 0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_WRITE_8((s) + 13, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_WRITE_8((s) + 14, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_WRITE_8((s) + 15, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_MEMORY_READ_8((s) + 16, 0x05, 0x00, 0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_READ_8((s) + 17, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_READ_8((s) + 18, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_READ_8((s) + 19, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_VALUE_WRITE_5((s) + 20, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 20, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_LOAD_COMPLETED((s) + 21, 4), TEL_LOAD_COMPLETED((s) + 22, 3), TEL_LOAD_COMPLETED((s) + 23, 2), \
    TEL_LOAD_COMPLETED((s) + 24, 1)

// Start state, 41 sequence numbers: Load ap1, then the allocation of 2304 octets for the object 5 does not fit into
// the 2048 octets. The object 5 is in the load state Error with the error code 6, the other objects are loaded.
#define TEL_SETUP_N 41
#define TEL_SETUP \
    TEL_CONNECT, \
    TEL_LOAD_AP1(0), \
    TEL_START_LOADING(25, 5), TEL_ALLOC(26, 5, 0x09, 0x00, 0x00, 0x00, LoadStateError), \
    TEL_ERROR_CODE(27, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), \
    TEL_LOAD_STATE(28, 1, 0x01), TEL_LOAD_STATE(29, 2, 0x01), TEL_LOAD_STATE(30, 3, 0x01), \
    TEL_LOAD_STATE(31, 4, 0x01), TEL_LOAD_STATE(32, 5, LoadStateError), \
    TEL_TABLE_REFERENCE(33, 3, 0x37, 0x00), TEL_TABLE_REFERENCE(34, 1, 0x37, 0x10), \
    TEL_TABLE_REFERENCE(35, 2, 0x37, 0x18), \
    TEL_MEMORY_READ_8(36, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_MEMORY_READ_8(37, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_TABLE_MCB_SIZE_CRC(38, 1, 0x00, 0x08, 0x9A, 0x1D), TEL_TABLE_MCB_SIZE_CRC(39, 2, 0x00, 0x08, 0x7C, 0xA4), \
    TEL_TABLE_MCB_SIZE_CRC(40, 3, 0x00, 0x10, 0xC3, 0x19), \
    TEL_CHECK_APPLICATION_RUNNING(1)
// the sequence number of the first telegram after the start state is 41

// Nothing is reset, 24 sequence numbers: the state of the start state
#define TEL_CHECK_NOTHING_RESET_N 24
#define TEL_CHECK_NOTHING_RESET(s) \
    TEL_LOAD_STATE((s) + 0, 1, 0x01), TEL_LOAD_STATE((s) + 1, 2, 0x01), TEL_LOAD_STATE((s) + 2, 3, 0x01), \
    TEL_LOAD_STATE((s) + 3, 4, 0x01), TEL_LOAD_STATE((s) + 4, 5, LoadStateError), \
    TEL_ERROR_CODE((s) + 5, 1, 0x00), TEL_ERROR_CODE((s) + 6, 2, 0x00), TEL_ERROR_CODE((s) + 7, 3, 0x00), \
    TEL_ERROR_CODE((s) + 8, 4, 0x00), TEL_ERROR_CODE((s) + 9, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY), \
    TEL_TABLE_REFERENCE((s) + 10, 1, 0x37, 0x10), TEL_TABLE_REFERENCE((s) + 11, 2, 0x37, 0x18), \
    TEL_TABLE_REFERENCE((s) + 12, 3, 0x37, 0x00), TEL_TABLE_REFERENCE((s) + 13, 4, 0x00, 0x00), \
    TEL_TABLE_REFERENCE((s) + 14, 5, 0x00, 0x00), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 15, 1, 0x00, 0x08, 0x9A, 0x1D), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 16, 2, 0x00, 0x08, 0x7C, 0xA4), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 17, 3, 0x00, 0x10, 0xC3, 0x19), \
    TEL_MEMORY_READ_8((s) + 18, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_MEMORY_READ_8((s) + 19, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_READ_8((s) + 20, 0x05, 0x00, 0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_READ_8((s) + 21, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MCB_SIZE_CRC((s) + 22, 4, 0x00, 0x00, 0x00, 0x00), TEL_MCB_SIZE_CRC((s) + 23, 5, 0x00, 0x00, 0x00, 0x00), \
    TEL_CHECK_APPLICATION_RUNNING(1)

// Confirmed Restart: the response confirms with Process Time 1 s, the device restarts and resets nothing
static Telegram confirmedRestartTelegrams[] =
{
    TEL_SETUP,
    TEL_MASTER_RESET(41, 0x01, 0x00), TEL_MASTER_RESET_RESPONSE(41, 0x00, 0x00, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    TEL_DEVICE_DISCONNECT,
    TEL_CONNECT,
    TEL_CHECK_NOTHING_RESET(0),
    TEL_RESTART_TIMEOUT,
    TEL_CHECK_RESET_UNCHANGED,
    {END, 0, 0, 0, nullptr, {0}}
};

// Factory Reset without IA: the state read after the reconnect is still the old one, the Resources are reset only
// with the restart
static Telegram factoryResetWithoutIaTelegrams[] =
{
    TEL_SETUP,
    TEL_MASTER_RESET(41, 0x07, 0x00), TEL_MASTER_RESET_RESPONSE(41, 0x00, 0x00, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    TEL_DEVICE_DISCONNECT,
    TEL_CONNECT,
    TEL_CHECK_NOTHING_RESET(0),
    TEL_RESTART_TIMEOUT,
    TEL_CHECK_RESET_IMAGE(OWN_KNX_ADDRESS),
    {END, 0, 0, 0, nullptr, {0}}
};

// Factory Reset: like 07h, the IA is reset when the restart is executed, not before
static Telegram factoryResetTelegrams[] =
{
    TEL_SETUP,
    TEL_MASTER_RESET(41, 0x02, 0x00), TEL_MASTER_RESET_RESPONSE(41, 0x00, 0x00, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    TEL_DEVICE_DISCONNECT,
    TEL_CONNECT,
    TEL_CHECK_NOTHING_RESET(0),
    TEL_RESTART_TIMEOUT,
    TEL_CHECK_RESET_IMAGE(DEFAULT_KNX_ADDRESS),
    {END, 0, 0, 0, nullptr, {0}}
};

// Erase Codes that are not supported (and the reserved ones): Error Code 02h, Process Time 0, no restart. The
// connection stays and nothing is reset.
static Telegram unsupportedEraseCodesTelegrams[] =
{
    TEL_SETUP,
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(41, 0x03), // ResetIA
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(42, 0x04), // ResetAP
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(43, 0x05), // ResetParam
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(44, 0x06), // ResetLinks
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(45, 0x08), // persistently stored application data
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(46, 0x09), // reserved
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(47, 0xFF), // reserved
    TEL_ERROR_UNSUPPORTED_ERASE_CODE(48, 0x00),
    {TIMER_TICK, 300, 4, 0, nullptr, {}},
    TEL_CHECK_NO_RESET,
    TEL_CHECK_RESTART(NO_RESTART),
    TEL_CHECK_NOTHING_RESET(49),
    TEL_CHECK_OWN_ADDRESS(OWN_KNX_ADDRESS),
    {LOOP, 0, 0, START_ALLOCATION_USED, checkAllocationUsed, {0}},
    {END, 0, 0, 0, nullptr, {0}}
};

// A Channel Number other than 00h (SYSTEM B has no application channels): Error Code 03h for the Erase Codes 01h, 02h
// and 07h, no restart, nothing is reset. An Erase Code that is not supported is answered as such, whatever the Channel
// Number is.
static Telegram invalidChannelTelegrams[] =
{
    TEL_SETUP,
    TEL_MASTER_RESET(41, 0x02, 0x01), TEL_MASTER_RESET_RESPONSE(41, 0x03, 0x00, 0x00),
    TEL_CHECK_RESTART(NO_RESTART),
    TEL_MASTER_RESET(42, 0x07, 0x01), TEL_MASTER_RESET_RESPONSE(42, 0x03, 0x00, 0x00),
    TEL_CHECK_RESTART(NO_RESTART),
    TEL_MASTER_RESET(43, 0x07, 0xFE), TEL_MASTER_RESET_RESPONSE(43, 0x03, 0x00, 0x00),
    TEL_CHECK_RESTART(NO_RESTART),
    TEL_MASTER_RESET(44, 0x01, 0x01), TEL_MASTER_RESET_RESPONSE(44, 0x03, 0x00, 0x00),
    TEL_CHECK_RESTART(NO_RESTART),
    TEL_MASTER_RESET(45, 0x03, 0x01), TEL_MASTER_RESET_RESPONSE(45, 0x02, 0x00, 0x00),
    TEL_CHECK_RESTART(NO_RESTART),
    {TIMER_TICK, 300, 4, 0, nullptr, {}},
    TEL_CHECK_NO_RESET,
    TEL_CHECK_NOTHING_RESET(46),
    TEL_CHECK_OWN_ADDRESS(OWN_KNX_ADDRESS),
    {LOOP, 0, 0, START_ALLOCATION_USED, checkAllocationUsed, {0}},
    {END, 0, 0, 0, nullptr, {0}}
};

// the elements 2 and 3 of the MCB of the application program 1 that masterResetMcbTelegrams writes
static const uint8_t mcbElement2[8] = {0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22};
static const uint8_t mcbElement3[8] = {0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44};

// step function to check that the elements 2 and 3 of the MCB of the application program 1 hold what the ETS wrote,
// before the Factory Reset
static void checkMcbWritten([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    auto* eeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    uint8_t element[8] = {};
    REQUIRE(eeprom->read(UserEepromSYSTEMB::mcbElementAddress(3, 2), element, sizeof(element)));
    CHECK(memcmp(element, mcbElement2, sizeof(element)) == 0);
    REQUIRE(eeprom->read(UserEepromSYSTEMB::mcbElementAddress(3, 3), element, sizeof(element)));
    CHECK(memcmp(element, mcbElement3, sizeof(element)) == 0);
}
#define TEL_CHECK_MCB_WRITTEN {LOOP, 0, 0, 0, checkMcbWritten, {0}}

// step function to check the MCB of the application program 1 after the Factory Reset
static void checkMcbAfterReset([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    auto* eeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    CHECK(resetCallback.resetCount == 1);
    CHECK(eeprom->mcbSize(3, 1) == 0);
    CHECK(eeprom->mcbCrc(3, 1) == 0);
    for (uint32_t i = 0; i < 5; i++)
    {
        CHECK(eeprom->allocationSize(i) == 0);
    }
    // the lowest access level for the address, association and group object table, 0 for the application programs
    CHECK(eeprom->mcbAccess(0) == 0x33);
    CHECK(eeprom->mcbAccess(1) == 0x33);
    CHECK(eeprom->mcbAccess(2) == 0x33);
    CHECK(eeprom->mcbAccess(3) == 0x00);
    CHECK(eeprom->mcbAccess(4) == 0x00);

    // all elements are cleared, also the elements 2 and 3 that the ETS wrote
    const uint8_t zero[8] = {};
    uint8_t element[8] = {};
    REQUIRE(eeprom->read(UserEepromSYSTEMB::mcbElementAddress(3, 2), element, sizeof(element)));
    CHECK(memcmp(element, zero, sizeof(element)) == 0);
    REQUIRE(eeprom->read(UserEepromSYSTEMB::mcbElementAddress(3, 3), element, sizeof(element)));
    CHECK(memcmp(element, zero, sizeof(element)) == 0);
}
#define TEL_CHECK_MCB_AFTER_RESET {LOOP, 0, 0, 0, checkMcbAfterReset, {0}}

// Factory Reset without IA after the ETS wrote the elements 2 and 3 of the MCB of the application program 1
static Telegram masterResetMcbTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_MCB_WRITE_ECHO(2, 4, 0x02, 0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22),
    TEL_MCB_WRITE_ECHO(3, 4, 0x03, 0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44),
    TEL_CHECK_MCB_WRITTEN,
    TEL_MASTER_RESET(4, 0x07, 0x00), TEL_MASTER_RESET_RESPONSE(4, 0x00, 0x00, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    TEL_DEVICE_DISCONNECT,
    TEL_RESTART_TIMEOUT,
    TEL_CHECK_MCB_AFTER_RESET,
    {END, 0, 0, 0, nullptr, {0}}
};

// Factory Reset without IA after the Unload of all tables: the Unload keeps the data in the memory, so the old group
// addresses are still there until the Master Reset sets the memory of the allocation to 00h (03_05_02 3.7.1.2.3.2.2)
static Telegram factoryResetAfterUnloadTelegrams[] =
{
    TEL_SETUP,
    TEL_UNLOAD(41, 5), TEL_UNLOAD(42, 4), TEL_UNLOAD(43, 3), TEL_UNLOAD(44, 2), TEL_UNLOAD(45, 1),
    {LOOP, 0, 0, START_ALLOCATION_USED, checkAllocationUsed, {0}},
    TEL_MASTER_RESET(46, 0x07, 0x00), TEL_MASTER_RESET_RESPONSE(46, 0x00, 0x00, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    TEL_DEVICE_DISCONNECT,
    TEL_RESTART_TIMEOUT,
    {LOOP, 0, 0, 0, checkAllocationErased, {0}},
    {END, 0, 0, 0, nullptr, {0}}
};

// The tables 3 to 5 (group object table, application programs 1 and 2) hold data in their segments of 16 octets at
// 0x3700, 0x3710 and 0x3720, 8 octets each. Factory Reset sets them to 00h as well.
static constexpr uint32_t OBJECTS_3_TO_5_ALLOCATION_USED = 24;
static Telegram factoryResetObjects3To5Telegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 3), TEL_ALLOC(1, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_START_LOADING(2, 4), TEL_ALLOC(3, 4, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_START_LOADING(4, 5), TEL_ALLOC(5, 5, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_MEMORY_WRITE_8(6, 0x05, 0x00, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58),
    TEL_MEMORY_WRITE_8(7, 0x05, 0x10, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68),
    TEL_MEMORY_WRITE_8(8, 0x05, 0x20, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78),
    {LOOP, 0, 0, OBJECTS_3_TO_5_ALLOCATION_USED, checkAllocationUsed, {0}},
    TEL_MASTER_RESET(9, 0x02, 0x00), TEL_MASTER_RESET_RESPONSE(9, 0x00, 0x00, 0x01),
    TEL_CHECK_RESTART(RESTART_SCHEDULED),
    TEL_DEVICE_DISCONNECT,
    TEL_RESTART_TIMEOUT,
    {LOOP, 0, 0, 0, checkAllocationErased, {0}},
    {END, 0, 0, 0, nullptr, {0}}
};

// A_Key_Write: the response holds the level of the request for the 4 access levels, FFh for a level beyond them. A key
// is not stored, A_Authorize_Request still gets the level 0 for any key.
#define TEL_KEY_WRITE(seq, level, k0, k1, k2, k3) \
    {TEL_RX, 13, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, TPCI_DATA(seq), 0xD3, level, k0, k1, k2, k3}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 9, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x62, TPCI_DATA(seq), 0xD4, level}}, \
    TEL_ACK_RX(seq)
#define TEL_KEY_WRITE_DENIED(seq, level, k0, k1, k2, k3) \
    {TEL_RX, 13, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, TPCI_DATA(seq), 0xD3, level, k0, k1, k2, k3}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 9, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x62, TPCI_DATA(seq), 0xD4, 0xFF}}, \
    TEL_ACK_RX(seq)
#define TEL_AUTHORIZE(seq, k0, k1, k2, k3) \
    {TEL_RX, 13, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, TPCI_DATA(seq), 0xD1, 0x00, k0, k1, k2, k3}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 9, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x62, TPCI_DATA(seq), 0xD2, 0x00}}, \
    TEL_ACK_RX(seq)

static Telegram keyWriteTelegrams[] =
{
    TEL_CONNECT,
    TEL_KEY_WRITE(0, 0x00, 0x12, 0x34, 0x56, 0x78),
    TEL_KEY_WRITE(1, 0x01, 0x12, 0x34, 0x56, 0x78),
    TEL_KEY_WRITE(2, 0x02, 0x12, 0x34, 0x56, 0x78),
    TEL_KEY_WRITE(3, 0x03, 0x12, 0x34, 0x56, 0x78),
    TEL_KEY_WRITE(4, 0x03, 0xFF, 0xFF, 0xFF, 0xFF), // deletes the key of the level
    TEL_KEY_WRITE_DENIED(5, 0x04, 0x12, 0x34, 0x56, 0x78),
    TEL_KEY_WRITE_DENIED(6, 0x0F, 0x12, 0x34, 0x56, 0x78),
    TEL_AUTHORIZE(7, 0x12, 0x34, 0x56, 0x78),
    TEL_AUTHORIZE(8, 0xFF, 0xFF, 0xFF, 0xFF),
    {END, 0, 0, 0, nullptr, {0}}
};

#define MASTER_RESET_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
MASTER_RESET_TEST_CASE(testCaseConfirmedRestart, "SYSTEM B Master Reset 01h Confirmed Restart",
                       confirmedRestartTelegrams);
MASTER_RESET_TEST_CASE(testCaseFactoryResetWithoutIa, "SYSTEM B Master Reset 07h Factory Reset without IA",
                       factoryResetWithoutIaTelegrams);
MASTER_RESET_TEST_CASE(testCaseFactoryReset, "SYSTEM B Master Reset 02h Factory Reset", factoryResetTelegrams);
MASTER_RESET_TEST_CASE(testCaseUnsupportedEraseCodes, "SYSTEM B Master Reset unsupported Erase Codes",
                       unsupportedEraseCodesTelegrams);
MASTER_RESET_TEST_CASE(testCaseInvalidChannel, "SYSTEM B Master Reset invalid Channel Number",
                       invalidChannelTelegrams);
MASTER_RESET_TEST_CASE(testCaseMcb, "SYSTEM B Master Reset 07h MCB of the application program 1",
                       masterResetMcbTelegrams);
MASTER_RESET_TEST_CASE(testCaseAfterUnload, "SYSTEM B Master Reset 07h Memory after Unload",
                       factoryResetAfterUnloadTelegrams);
MASTER_RESET_TEST_CASE(testCaseObjects3To5, "SYSTEM B Master Reset 02h Memory of the objects 3 to 5",
                       factoryResetObjects3To5Telegrams);
MASTER_RESET_TEST_CASE(testCaseKeyWrite, "SYSTEM B A_Key_Write", keyWriteTelegrams);

TEST_CASE("SYSTEM B Master Reset", "[protocol][master-reset][systemB]")
{
    executeTest(BCU_07B0, &testCaseConfirmedRestart);
    executeTest(BCU_07B0, &testCaseFactoryResetWithoutIa);
    executeTest(BCU_07B0, &testCaseFactoryReset);
    executeTest(BCU_07B0, &testCaseUnsupportedEraseCodes);
    executeTest(BCU_07B0, &testCaseInvalidChannel);
    executeTest(BCU_07B0, &testCaseMcb);
    executeTest(BCU_07B0, &testCaseAfterUnload);
    executeTest(BCU_07B0, &testCaseObjects3To5);
}

TEST_CASE("SYSTEM B A_Key_Write", "[protocol][key-write]")
{
    executeTest(BCU_07B0, &testCaseKeyWrite);
}
