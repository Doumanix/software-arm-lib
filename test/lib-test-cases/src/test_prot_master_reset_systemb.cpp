/*
 * Protocol tests of the Master Reset (A_Restart with an Erase Code, KNX Spec 03_05_02 3.7.1.2) of SYSTEM B (mask
 * version 07B0h).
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

#define DEFAULT_KNX_ADDRESS (0xFFFF) // default individual address 15.15.255

#define PID_ERROR_CODE_TEST (0x1C)
#define LoadStateError (0x03)
#define ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY (0x06)

constexpr uint32_t FIRST_ELEMENT = 1; // element 1 of an MCB, like the start index of PID_MCB_TABLE

// The reset of the device is observed by the callback that the BCU calls directly before the reset
// (UsrCallbackType::reset). The callback takes a snapshot of the user EEPROM image at this point, which is what the
// flush writes to the flash. The reset itself does nothing on the host (NVIC_SystemReset() of the CPU emulation).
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
            snapshot.errorCode[i] = eeprom->store().errorCode(i);
            snapshot.tableAddr[i] = eeprom->store().tableAddr(i);
            snapshot.mcbSize[i] = eeprom->store().mcbSize(i, FIRST_ELEMENT);
            snapshot.allocationSize[i] = eeprom->allocationSize(i);
            snapshot.mcbAccess[i] = eeprom->store().mcbAccess(i, FIRST_ELEMENT);
        }
        memcpy(snapshot.table1, bcuUnderTest->userMemoryPtr(0x3710), sizeof(snapshot.table1));
        memcpy(snapshot.table2, bcuUnderTest->userMemoryPtr(0x3718), sizeof(snapshot.table2));
        memcpy(snapshot.table3, bcuUnderTest->userMemoryPtr(0x3700), sizeof(snapshot.table3));
        snapshot.allocationUsed = countAllocationUsed();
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
    systemBSetupVerifyMode(tel, telCount);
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
static Telegrams telCheckRestart(const int scheduled)
{
    return telegrams(
        tel(LOOP, 0, 1, scheduled, checkScheduledRestart, {0}));
}

// Number of calls of loop() that the restart needs at most: the timeout has expired, the reset is the first action
static constexpr int RESTART_LOOP_LIMIT = 4;

// The restart is executed after its timeout (250 ms): run the BCU until the callback saw the reset. The reset waits
// in Bus::end() for a state of the simulated bus that only its interrupts reach; a stopped bus is paused already, so
// Bus::end() returns at once.
static void runUntilReset([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    bcuUnderTest->bus->stopImmediately();
    for (int i = 0; (i < RESTART_LOOP_LIMIT) && (resetCallback.resetCount == 0); i++)
    {
        bcuUnderTest->loop();
    }
    CHECK(resetCallback.resetCount == 1);
}
static Telegrams telRestartTimeout()
{
    return telegrams(
        tel(TIMER_TICK, 300, 0, 0, nullptr, {}), tel(LOOP, 0, 0, 0, runUntilReset, {0}));
}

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
static Telegrams telCheckResetImage(const int address)
{
    return telegrams(
        tel(LOOP, 0, 0, address, checkResetImage, {0}));
}

// step function to check the snapshot of a Confirmed Restart: the device was reset once and nothing was changed
static void checkResetUnchanged([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    const EepromSnapshot& snap = resetCallback.snapshot;
    CHECK(resetCallback.resetCount == 1);
    CHECK(snap.ownAddress == SYSTEMB_OWN_ADDRESS);
    CHECK(snap.iaInEeprom[0] == (SYSTEMB_OWN_ADDRESS >> 8));
    CHECK(snap.iaInEeprom[1] == (SYSTEMB_OWN_ADDRESS & 0xFF));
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
static Telegrams telCheckResetUnchanged()
{
    return telegrams(
        tel(LOOP, 0, 0, 0, checkResetUnchanged, {0}));
}

// step function to check that the device was not reset
static void checkNoReset([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    CHECK(resetCallback.resetCount == 0);
}
static Telegrams telCheckNoReset()
{
    return telegrams(
        tel(LOOP, 0, 0, 0, checkNoReset, {0}));
}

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
static Telegrams telCheckOwnAddress(const int address)
{
    return telegrams(
        tel(LOOP, 0, 0, address, checkOwnAddress, {0}));
}

static Telegrams telErrorCode(const int seq, const int obj, const int code)
{
    return telegrams(
        telValueRead(seq, obj, PID_ERROR_CODE_TEST),
        telValueResponse1(seq, obj, PID_ERROR_CODE_TEST, code));
}

// A_Restart with restart type 1 (Master Reset), the Erase Code and the Channel Number, confirmed with a T_ACK
static Telegrams telMasterReset(const int seq, const int eraseCode, const int channel)
{
    return telegrams(
        tel(TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0x81, eraseCode, channel}),
        telAckTx(seq));
}
// A_Restart_Response with the Error Code and the Process Time (2 octets, in seconds)
static Telegrams telMasterResetResponse(const int seq, const int errorCode, const int timeH, const int timeL)
{
    return telegrams(
        tel(TEL_TX, 11, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, tpciData(seq), 0xA1, errorCode, timeH,
            timeL}),
        telAckRx(seq));
}
static Telegrams telErrorUnsupportedEraseCode(const int seq, const int eraseCode)
{
    return telegrams(
        telMasterReset(seq, eraseCode, 0x00), telMasterResetResponse(seq, 0x02, 0x00, 0x00),
        telCheckRestart(NO_RESTART));
}
// the device disconnects before the restart (3.7.1.1)
static Telegrams telDeviceDisconnect()
{
    return telegrams(
        tel(TEL_TX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0x81}));
}


// Start state, 41 sequence numbers: Load ap1, then the allocation of 2304 octets for the object 5 does not fit into
// the 2048 octets. The object 5 is in the load state Error with the error code 6, the other objects are loaded.
#define TEL_SETUP_N 41
static Telegrams telSetup()
{
    return telegrams(
        telConnect(),
        telLoadAp1(0),
        telStartLoading(25, 5), telAlloc(26, 5, 0x09, 0x00, 0x00, 0x00, LoadStateError),
        telErrorCode(27, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
        telLoadState(28, 1, 0x01), telLoadState(29, 2, 0x01), telLoadState(30, 3, 0x01),
        telLoadState(31, 4, 0x01), telLoadState(32, 5, LoadStateError),
        telTableReference(33, 3, 0x37, 0x00), telTableReference(34, 1, 0x37, 0x10),
        telTableReference(35, 2, 0x37, 0x18),
        telMemoryRead8(36, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17),
        telMemoryRead8(37, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27),
        telTableMcbSizeCrc(38, 1, 0x00, 0x08, 0x9A, 0x1D), telTableMcbSizeCrc(39, 2, 0x00, 0x08, 0x7C, 0xA4),
        telTableMcbSizeCrc(40, 3, 0x00, 0x10, 0xC3, 0x19),
        telCheckApplicationRunning(1));
}
// the sequence number of the first telegram after the start state is 41

// Nothing is reset, 24 sequence numbers: the state of the start state
#define TEL_CHECK_NOTHING_RESET_N 24
static Telegrams telCheckNothingReset(const int s)
{
    return telegrams(
        telLoadState((s) + 0, 1, 0x01), telLoadState((s) + 1, 2, 0x01), telLoadState((s) + 2, 3, 0x01),
        telLoadState((s) + 3, 4, 0x01), telLoadState((s) + 4, 5, LoadStateError),
        telErrorCode((s) + 5, 1, 0x00), telErrorCode((s) + 6, 2, 0x00), telErrorCode((s) + 7, 3, 0x00),
        telErrorCode((s) + 8, 4, 0x00), telErrorCode((s) + 9, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
        telTableReference((s) + 10, 1, 0x37, 0x10), telTableReference((s) + 11, 2, 0x37, 0x18),
        telTableReference((s) + 12, 3, 0x37, 0x00), telTableReference((s) + 13, 4, 0x00, 0x00),
        telTableReference((s) + 14, 5, 0x00, 0x00),
        telTableMcbSizeCrc((s) + 15, 1, 0x00, 0x08, 0x9A, 0x1D),
        telTableMcbSizeCrc((s) + 16, 2, 0x00, 0x08, 0x7C, 0xA4),
        telTableMcbSizeCrc((s) + 17, 3, 0x00, 0x10, 0xC3, 0x19),
        telMemoryRead8((s) + 18, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17),
        telMemoryRead8((s) + 19, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27),
        telMemoryRead8((s) + 20, 0x05, 0x00, 0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37),
        telMemoryRead8((s) + 21, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F),
        telMcbSizeCrc((s) + 22, 4, 0x00, 0x00, 0x00, 0x00), telMcbSizeCrc((s) + 23, 5, 0x00, 0x00, 0x00, 0x00),
        telCheckApplicationRunning(1));
}

// Confirmed Restart: the response confirms with Process Time 1 s, the device restarts and resets nothing
static Telegrams confirmedRestartTelegrams = telegrams(
    telSetup(),
    telMasterReset(41, 0x01, 0x00), telMasterResetResponse(41, 0x00, 0x00, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    telDeviceDisconnect(),
    telConnect(),
    telCheckNothingReset(0),
    telRestartTimeout(),
    telCheckResetUnchanged(),
    tel(END, 0, 0, 0, nullptr, {0}));

// Factory Reset without IA: the state read after the reconnect is still the old one, the Resources are reset only
// with the restart
static Telegrams factoryResetWithoutIaTelegrams = telegrams(
    telSetup(),
    telMasterReset(41, 0x07, 0x00), telMasterResetResponse(41, 0x00, 0x00, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    telDeviceDisconnect(),
    telConnect(),
    telCheckNothingReset(0),
    telRestartTimeout(),
    telCheckResetImage(SYSTEMB_OWN_ADDRESS),
    tel(END, 0, 0, 0, nullptr, {0}));

// Factory Reset: like 07h, the IA is reset when the restart is executed, not before
static Telegrams factoryResetTelegrams = telegrams(
    telSetup(),
    telMasterReset(41, 0x02, 0x00), telMasterResetResponse(41, 0x00, 0x00, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    telDeviceDisconnect(),
    telConnect(),
    telCheckNothingReset(0),
    telRestartTimeout(),
    telCheckResetImage(DEFAULT_KNX_ADDRESS),
    tel(END, 0, 0, 0, nullptr, {0}));

// Erase Codes that are not supported (and the reserved ones): Error Code 02h, Process Time 0, no restart. The
// connection stays and nothing is reset.
static Telegrams unsupportedEraseCodesTelegrams = telegrams(
    telSetup(),
    telErrorUnsupportedEraseCode(41, 0x03), // ResetIA
    telErrorUnsupportedEraseCode(42, 0x04), // ResetAP
    telErrorUnsupportedEraseCode(43, 0x05), // ResetParam
    telErrorUnsupportedEraseCode(44, 0x06), // ResetLinks
    telErrorUnsupportedEraseCode(45, 0x08), // persistently stored application data
    telErrorUnsupportedEraseCode(46, 0x09), // reserved
    telErrorUnsupportedEraseCode(47, 0xFF), // reserved
    telErrorUnsupportedEraseCode(48, 0x00),
    tel(TIMER_TICK, 300, 4, 0, nullptr, {}),
    telCheckNoReset(),
    telCheckRestart(NO_RESTART),
    telCheckNothingReset(49),
    telCheckOwnAddress(SYSTEMB_OWN_ADDRESS),
    tel(LOOP, 0, 0, START_ALLOCATION_USED, checkAllocationUsed, {0}),
    tel(END, 0, 0, 0, nullptr, {0}));

// A Channel Number other than 00h (SYSTEM B has no application channels): Error Code 03h for the Erase Codes 01h, 02h
// and 07h, no restart, nothing is reset. An Erase Code that is not supported is answered as such, whatever the Channel
// Number is.
static Telegrams invalidChannelTelegrams = telegrams(
    telSetup(),
    telMasterReset(41, 0x02, 0x01), telMasterResetResponse(41, 0x03, 0x00, 0x00),
    telCheckRestart(NO_RESTART),
    telMasterReset(42, 0x07, 0x01), telMasterResetResponse(42, 0x03, 0x00, 0x00),
    telCheckRestart(NO_RESTART),
    telMasterReset(43, 0x07, 0xFE), telMasterResetResponse(43, 0x03, 0x00, 0x00),
    telCheckRestart(NO_RESTART),
    telMasterReset(44, 0x01, 0x01), telMasterResetResponse(44, 0x03, 0x00, 0x00),
    telCheckRestart(NO_RESTART),
    telMasterReset(45, 0x03, 0x01), telMasterResetResponse(45, 0x02, 0x00, 0x00),
    telCheckRestart(NO_RESTART),
    tel(TIMER_TICK, 300, 4, 0, nullptr, {}),
    telCheckNoReset(),
    telCheckNothingReset(46),
    telCheckOwnAddress(SYSTEMB_OWN_ADDRESS),
    tel(LOOP, 0, 0, START_ALLOCATION_USED, checkAllocationUsed, {0}),
    tel(END, 0, 0, 0, nullptr, {0}));

// the elements 2 and 3 of the MCB of the application program 1 that masterResetMcbTelegrams.data() writes
static const uint8_t mcbElement2[8] = {0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22};
static const uint8_t mcbElement3[8] = {0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44};

// step function to check that the elements 2 and 3 of the MCB of the application program 1 hold what the ETS wrote,
// before the Factory Reset
static void checkMcbWritten([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    auto* eeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    uint8_t element[8] = {};
    REQUIRE(eeprom->read(eeprom->store().mcbElementAddress(3, 2), element, sizeof(element)));
    CHECK(memcmp(element, mcbElement2, sizeof(element)) == 0);
    REQUIRE(eeprom->read(eeprom->store().mcbElementAddress(3, 3), element, sizeof(element)));
    CHECK(memcmp(element, mcbElement3, sizeof(element)) == 0);
}
static Telegrams telCheckMcbWritten()
{
    return telegrams(
        tel(LOOP, 0, 0, 0, checkMcbWritten, {0}));
}

// step function to check the MCB of the application program 1 after the Factory Reset
static void checkMcbAfterReset([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    auto* eeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    CHECK(resetCallback.resetCount == 1);
    CHECK(eeprom->store().mcbSize(3, 1) == 0);
    CHECK(eeprom->store().mcbCrc(3, 1) == 0);
    for (uint32_t i = 0; i < 5; i++)
    {
        CHECK(eeprom->allocationSize(i) == 0);
    }
    // the lowest access level for the address, association and group object table, 0 for the application programs
    CHECK(eeprom->store().mcbAccess(0, FIRST_ELEMENT) == 0x33);
    CHECK(eeprom->store().mcbAccess(1, FIRST_ELEMENT) == 0x33);
    CHECK(eeprom->store().mcbAccess(2, FIRST_ELEMENT) == 0x33);
    CHECK(eeprom->store().mcbAccess(3, FIRST_ELEMENT) == 0x00);
    CHECK(eeprom->store().mcbAccess(4, FIRST_ELEMENT) == 0x00);

    // all elements are cleared, also the elements 2 and 3 that the ETS wrote
    const uint8_t zero[8] = {};
    uint8_t element[8] = {};
    REQUIRE(eeprom->read(eeprom->store().mcbElementAddress(3, 2), element, sizeof(element)));
    CHECK(memcmp(element, zero, sizeof(element)) == 0);
    REQUIRE(eeprom->read(eeprom->store().mcbElementAddress(3, 3), element, sizeof(element)));
    CHECK(memcmp(element, zero, sizeof(element)) == 0);
}
static Telegrams telCheckMcbAfterReset()
{
    return telegrams(
        tel(LOOP, 0, 0, 0, checkMcbAfterReset, {0}));
}

// Factory Reset without IA after the ETS wrote the elements 2 and 3 of the MCB of the application program 1
static Telegrams masterResetMcbTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telMcbWriteEcho(2, 4, 0x02, 0x00, 0x00, 0x04, 0xDB, 0x00, 0x32, 0x11, 0x22),
    telMcbWriteEcho(3, 4, 0x03, 0x00, 0x00, 0x01, 0x24, 0x01, 0x32, 0x33, 0x44),
    telCheckMcbWritten(),
    telMasterReset(4, 0x07, 0x00), telMasterResetResponse(4, 0x00, 0x00, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    telDeviceDisconnect(),
    telRestartTimeout(),
    telCheckMcbAfterReset(),
    tel(END, 0, 0, 0, nullptr, {0}));

// Factory Reset without IA after the Unload of all tables: the Unload keeps the data in the memory, so the old group
// addresses are still there until the Master Reset sets the memory of the allocation to 00h (03_05_02 3.7.1.2.3.2.2)
static Telegrams factoryResetAfterUnloadTelegrams = telegrams(
    telSetup(),
    telUnload(41, 5), telUnload(42, 4), telUnload(43, 3), telUnload(44, 2), telUnload(45, 1),
    tel(LOOP, 0, 0, START_ALLOCATION_USED, checkAllocationUsed, {0}),
    telMasterReset(46, 0x07, 0x00), telMasterResetResponse(46, 0x00, 0x00, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    telDeviceDisconnect(),
    telRestartTimeout(),
    tel(LOOP, 0, 0, 0, checkAllocationErased, {0}),
    tel(END, 0, 0, 0, nullptr, {0}));

// The tables 3 to 5 (group object table, application programs 1 and 2) hold data in their segments of 16 octets at
// 0x3700, 0x3710 and 0x3720, 8 octets each. Factory Reset sets them to 00h as well.
static constexpr uint32_t OBJECTS_3_TO_5_ALLOCATION_USED = 24;
static Telegrams factoryResetObjects3To5Telegrams = telegrams(
    telConnect(),
    telStartLoading(0, 3), telAlloc(1, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telStartLoading(2, 4), telAlloc(3, 4, 0x00, 0x10, 0x00, 0x00, 0x02),
    telStartLoading(4, 5), telAlloc(5, 5, 0x00, 0x10, 0x00, 0x00, 0x02),
    telMemoryWrite8(6, 0x05, 0x00, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58),
    telMemoryWrite8(7, 0x05, 0x10, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68),
    telMemoryWrite8(8, 0x05, 0x20, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78),
    tel(LOOP, 0, 0, OBJECTS_3_TO_5_ALLOCATION_USED, checkAllocationUsed, {0}),
    telMasterReset(9, 0x02, 0x00), telMasterResetResponse(9, 0x00, 0x00, 0x01),
    telCheckRestart(RESTART_SCHEDULED),
    telDeviceDisconnect(),
    telRestartTimeout(),
    tel(LOOP, 0, 0, 0, checkAllocationErased, {0}),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseConfirmedRestart =
    makeSystemBTestCase("SYSTEM B Master Reset 01h Confirmed Restart",
                        confirmedRestartTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseFactoryResetWithoutIa =
    makeSystemBTestCase("SYSTEM B Master Reset 07h Factory Reset without IA",
                        factoryResetWithoutIaTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseFactoryReset =
    makeSystemBTestCase("SYSTEM B Master Reset 02h Factory Reset", factoryResetTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseUnsupportedEraseCodes =
    makeSystemBTestCase("SYSTEM B Master Reset unsupported Erase Codes",
                        unsupportedEraseCodesTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseInvalidChannel =
    makeSystemBTestCase("SYSTEM B Master Reset invalid Channel Number",
                        invalidChannelTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseMcb =
    makeSystemBTestCase("SYSTEM B Master Reset 07h MCB of the application program 1",
                        masterResetMcbTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseAfterUnload =
    makeSystemBTestCase("SYSTEM B Master Reset 07h Memory after Unload",
                        factoryResetAfterUnloadTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseObjects3To5 =
    makeSystemBTestCase("SYSTEM B Master Reset 02h Memory of the objects 3 to 5",
                        factoryResetObjects3To5Telegrams.data(), tc_setup, nullptr);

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
