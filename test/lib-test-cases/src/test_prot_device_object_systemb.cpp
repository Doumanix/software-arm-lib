/*
 * Protocol tests of the device object (interface object 0) of SYSTEM B (mask version 07B0h): property descriptions of
 * all properties, PID_VERSION, PID_ROUTING_COUNT, PID_MAX_RETRY_COUNT and PID_PROGMODE
 * (KNX Spec 03_05_01 4.2.25, 4.3.2, 4.3.3, 4.3.5).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <sblib/version.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

#define PROG_PIN_TEST (PIO2_0) // a valid pin, BcuBase treats pin value 0 as "no programming pin"

// access byte of the property description of the device object (KNX Spec 06 Profiles A.2.3, column 07B0h): read level
// in the high nibble, write level in the low nibble; read only 3/x, writable 3/3, PID_HARDWARE_TYPE 3/1
#define ACCESS_RO (0x30)
#define ACCESS_RW (0x33)
#define ACCESS_HW (0x31)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->progPin = PROG_PIN_TEST;
    systemBSetup(tel, telCount);
}

static void tc_setupNoProgPin(Telegram* tel, uint16_t telCount)
{
    systemBSetup(tel, telCount);
    bcuUnderTest->progPin = 0;
}

// step functions: the stored bytes are the ones of a BCU at 010Eh (routing count) and 010Fh (nak and busy retries)
inline void setRouteCnt([[maybe_unused]] void* state, unsigned int value)
{
    bcuUnderTest->userEeprom->setUInt8(bcuUnderTest->userEeprom->startAddr() + UserEepromBCU1::routeCntOffset, value);
}

inline void checkRouteCnt([[maybe_unused]] void* state, unsigned int value)
{
    CHECK(bcuUnderTest->userEeprom->routeCnt() == value);
}

inline void setMaxRetransmit([[maybe_unused]] void* state, unsigned int value)
{
    bcuUnderTest->userEeprom->setUInt8(bcuUnderTest->userEeprom->startAddr() + UserEepromBCU1::maxRetransmitOffset,
                                       value);
}

inline void checkMaxRetransmit([[maybe_unused]] void* state, unsigned int value)
{
    CHECK(bcuUnderTest->userEeprom->maxRetransmit() == value);
}

// the programming mode and the parity bit of the status byte must be consistent: even parity of the whole byte
inline void checkProgrammingMode([[maybe_unused]] void* state, unsigned int value)
{
    CHECK(bcuUnderTest->programmingMode() == (value != 0));

    unsigned int ones = 0;
    for (uint8_t status = bcuUnderTest->layerStatus(); status != 0; status >>= 1)
    {
        ones += status & 1;
    }
    CHECK((ones % 2) == 0);
}

static Telegrams telSetRouteCnt(const int value)
{
    return telegrams(
        tel(LOOP, 0, 0, value, setRouteCnt, {0}));
}
static Telegrams telCheckRouteCnt(const int value)
{
    return telegrams(
        tel(LOOP, 0, 0, value, checkRouteCnt, {0}));
}
static Telegrams telSetMaxRetransmit(const int value)
{
    return telegrams(
        tel(LOOP, 0, 0, value, setMaxRetransmit, {0}));
}
static Telegrams telCheckMaxRetransmit(const int value)
{
    return telegrams(
        tel(LOOP, 0, 0, value, checkMaxRetransmit, {0}));
}
static Telegrams telCheckProgrammingMode(const int value)
{
    return telegrams(
        tel(LOOP, 0, 0, value, checkProgrammingMode, {0}));
}

// A_PropertyValue_Write with 0 elements, 2 elements and the start index 0: the octets behind the APDU must not be used
static Telegrams telWriteCount0(const int seq, const int obj, const int pid)
{
    return telegrams(
        tel(TEL_RX, 12, 0, 0, nullptr,
        {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7, obj, pid, 0x00, 0x01, 0xFF}),
        telAckTx(seq));
}
static Telegrams telWriteCount2(const int seq, const int obj, const int pid)
{
    return telegrams(
        tel(TEL_RX, 14, 0, 0, nullptr,
        {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7, obj, pid, 0x20, 0x01, 0xFF, 0xFF}),
        telAckTx(seq));
}
static Telegrams telWriteStart0(const int seq, const int obj, const int pid)
{
    return telegrams(
        tel(TEL_RX, 13, 0, 0, nullptr,
        {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(seq), 0xD7, obj, pid, 0x10, 0x00, 0xFF}),
        telAckTx(seq));
}

// negative response of a property value service: no elements, the given start index
static Telegrams telValueNegativeStart(const int seq, const int obj, const int pid, const int start)
{
    return telegrams(
        tel(TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, tpciData(seq), 0xD6, obj, pid, 0x00,
            start}),
        telAckRx(seq));
}
static Telegrams telValueNegative(const int seq, const int obj, const int pid)
{
    return telegrams(
        telValueNegativeStart(seq, obj, pid, 0x01));
}
// all properties of the device object, the first twelve ones are the ones the object had before. The requests 0 to 15
// ask in the order of DEVICE_OBJECT_PROPS (sblib/eib/systemb/properties.h), so the property_index of each response
// is its sequence number (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56); the requests 16 and 17 by the index confirm it.
static Telegrams descriptionTelegrams = telegrams(
    telConnect(),
    telDescRead(0, 0, 0x01), telDescResponse(0, 0, 0x01, 0, 0x04, 1, ACCESS_RO),  // PID_OBJECT_TYPE
    telDescRead(1, 0, 0x0E), telDescResponse(1, 0, 0x0E, 1, 0x91, 1, ACCESS_RW),  // PID_DEVICE_CONTROL
    telDescRead(2, 0, 0x05), telDescResponse(2, 0, 0x05, 2, 0x80, 1, ACCESS_RW),  // PID_LOAD_STATE_CONTROL
    telDescRead(3, 0, 0x08), telDescResponse(3, 0, 0x08, 3, 0x84, 1, ACCESS_RW),  // PID_SERVICE_CONTROL
    telDescRead(4, 0, 0x09), telDescResponse(4, 0, 0x09, 4, 0x02, 1, ACCESS_RO),  // PID_FIRMWARE_REVISION
    telDescRead(5, 0, 0x0B), telDescResponse(5, 0, 0x0B, 5, 0x16, 1, ACCESS_RO),  // PID_SERIAL_NUMBER
    telDescRead(6, 0, 0x0C), telDescResponse(6, 0, 0x0C, 6, 0x12, 1, ACCESS_RO),  // PID_MANUFACTURER_ID
    telDescRead(7, 0, 0x0F), telDescResponse(7, 0, 0x0F, 7, 0x1A, 1, ACCESS_RO),  // PID_ORDER_INFO
    telDescRead(8, 0, 0x10), telDescResponse(8, 0, 0x10, 8, 0x02, 1, ACCESS_RO),  // PID_PEI_TYPE
    telDescRead(9, 0, 0x11), telDescResponse(9, 0, 0x11, 9, 0x82, 1, ACCESS_RW),  // PID_PORT_CONFIGURATION, (3/3)
    telDescRead(10, 0, 0x4E), telDescResponse(10, 0, 0x4E, 10, 0x96, 1, ACCESS_HW), // PID_HARDWARE_TYPE
    telDescRead(11, 0, 0x38), telDescResponse(11, 0, 0x38, 11, 0x04, 1, ACCESS_RO), // PID_MAX_APDULENGTH
    // the new ones, PID_VERSION is PDT_VERSION, PID_PROGMODE is PDT_BITSET8 and writable
    telDescRead(12, 0, 0x19), telDescResponse(12, 0, 0x19, 12, 0x30, 1, ACCESS_RO), // PID_VERSION
    telDescRead(13, 0, 0x33), telDescResponse(13, 0, 0x33, 13, 0x82, 1, ACCESS_RW), // PID_ROUTING_COUNT
    telDescRead(14, 0, 0x34), telDescResponse(14, 0, 0x34, 14, 0x91, 1, ACCESS_RW), // PID_MAX_RETRY_COUNT
    telDescRead(15, 0, 0x36), telDescResponse(15, 0, 0x36, 15, 0xB3, 1, ACCESS_RW), // PID_PROGMODE
    // selected by the index, the property id is sent by the device
    tel(TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(16), 0xD8, 0x00, 0x00, 15}),
    telAckTx(16),
    tel(TEL_TX, 15, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(16), 0xD9, 0x00, 0x36, 15, 0xB3, 0x00, 0x01, ACCESS_RW}),
    telAckRx(16),
    tel(TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(17), 0xD8, 0x00, 0x00, 12}),
    telAckTx(17),
    tel(TEL_TX, 15, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, tpciData(17), 0xD9, 0x00, 0x19, 12, 0x30, 0x00, 0x01, ACCESS_RO}),
    telAckRx(17),
    // the group address table object has the access byte of Vol 6 A.2.4 (see test_prot_table_objects_systemb.cpp)
    telDescRead(18, 1, 0x05), telDescResponse(18, 1, 0x05, 1, 0x80, 1, ACCESS_RW),
    tel(END, 0, 0, 0, nullptr, {0}));

// DPT_Version (U5U5U6) of SBLIB_VERSION: magic number 0, version number = high byte, revision number = low byte
#define SBLIB_VERSION_DPT217 ((((SBLIB_VERSION) >> 8) << 6) | ((SBLIB_VERSION) & 0xFF))

static Telegrams versionTelegrams = telegrams(
    telConnect(),
    telValueRead(0, 0, 0x19),
    tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(0), 0xD6, 0x00, 0x19, 0x10, 0x01,
                              (SBLIB_VERSION_DPT217) >> 8, (SBLIB_VERSION_DPT217) & 0xFF}),
    telAckRx(0),
    tel(END, 0, 0, 0, nullptr, {0}));

// the value can not be written
static Telegrams versionWriteTelegrams = telegrams(
    telConnect(),
    telValueWrite5(0, 0, 0x19, 0x00, 0x00, 0x00, 0x00, 0x00),
    telValueNegative(0, 0, 0x19),
    tel(END, 0, 0, 0, nullptr, {0}));

// PID_ROUTING_COUNT: bit 4..6 are the routing counter, the reserved bits are read as 0 and ignored on write, the
// reserved bits of the stored byte are kept
static Telegrams routingCountTelegrams = telegrams(
    telConnect(),
    telSetRouteCnt(0x6F),
    telValueRead(0, 0, 0x33), telValueResponse1(0, 0, 0x33, 0x60),
    telValueWrite1(1, 0, 0x33, 0x25), telValueResponse1(1, 0, 0x33, 0x20),
    telCheckRouteCnt(0x2F),
    telValueWrite1(2, 0, 0x33, 0xFF), telValueResponse1(2, 0, 0x33, 0x70),
    telCheckRouteCnt(0x7F),
    telValueWrite1(3, 0, 0x33, 0x00), telValueResponse1(3, 0, 0x33, 0x00),
    telCheckRouteCnt(0x0F),
    telValueRead(4, 0, 0x33), telValueResponse1(4, 0, 0x33, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// PID_MAX_RETRY_COUNT: busy_retry in bit 4..6 and nak_retry in bit 0..2 of the property, in bit 7..5 and 2..0 of the
// stored byte, the default 33h of the property is 63h stored
static Telegrams maxRetryCountTelegrams = telegrams(
    telConnect(),
    telSetMaxRetransmit(0x63),
    telValueRead(0, 0, 0x34), telValueResponse1(0, 0, 0x34, 0x33),
    telValueWrite1(1, 0, 0x34, 0x52), telValueResponse1(1, 0, 0x34, 0x52),
    telCheckMaxRetransmit(0xA2),
    telValueRead(2, 0, 0x34), telValueResponse1(2, 0, 0x34, 0x52),
    // reserved bits 3 and 7 are ignored
    telValueWrite1(3, 0, 0x34, 0xFF), telValueResponse1(3, 0, 0x34, 0x77),
    telCheckMaxRetransmit(0xE7),
    // the reserved bits 3 and 4 of the stored byte are kept
    telSetMaxRetransmit(0x1A),
    telValueRead(4, 0, 0x34), telValueResponse1(4, 0, 0x34, 0x02),
    telValueWrite1(5, 0, 0x34, 0x31), telValueResponse1(5, 0, 0x34, 0x31),
    telCheckMaxRetransmit(0x79),
    tel(END, 0, 0, 0, nullptr, {0}));

// PID_PROGMODE: bit 0 is the programming mode, the default is 0 and the reserved bits are ignored on write
static Telegrams progModeTelegrams = telegrams(
    telConnect(),
    telCheckProgrammingMode(0),
    telValueRead(0, 0, 0x36), telValueResponse1(0, 0, 0x36, 0x00),
    telValueWrite1(1, 0, 0x36, 0x01), telValueResponse1(1, 0, 0x36, 0x01),
    telCheckProgrammingMode(1),
    telValueRead(2, 0, 0x36), telValueResponse1(2, 0, 0x36, 0x01),
    telValueWrite1(3, 0, 0x36, 0xFE), telValueResponse1(3, 0, 0x36, 0x00),
    telCheckProgrammingMode(0),
    telValueWrite1(4, 0, 0x36, 0xFF), telValueResponse1(4, 0, 0x36, 0x01),
    telCheckProgrammingMode(1),
    telValueWrite1(5, 0, 0x36, 0x00), telValueResponse1(5, 0, 0x36, 0x00),
    telCheckProgrammingMode(0),
    tel(END, 0, 0, 0, nullptr, {0}));

// writes without exactly one element are answered negatively, the routing count, the retries and the programming mode
// stay as they are
static Telegrams writeCountTelegrams = telegrams(
    telConnect(),
    telSetRouteCnt(0x6F),
    telSetMaxRetransmit(0x63),
    telWriteCount0(0, 0, 0x33), telValueNegative(0, 0, 0x33),
    telWriteCount2(1, 0, 0x33), telValueNegative(1, 0, 0x33),
    telWriteStart0(2, 0, 0x33), telValueNegativeStart(2, 0, 0x33, 0x00),
    telWriteCount0(3, 0, 0x34), telValueNegative(3, 0, 0x34),
    telWriteCount2(4, 0, 0x34), telValueNegative(4, 0, 0x34),
    telWriteStart0(5, 0, 0x34), telValueNegativeStart(5, 0, 0x34, 0x00),
    telCheckRouteCnt(0x6F),
    telCheckMaxRetransmit(0x63),
    telValueWrite1(6, 0, 0x36, 0x01), telValueResponse1(6, 0, 0x36, 0x01),
    telWriteCount0(7, 0, 0x36), telValueNegative(7, 0, 0x36),
    telWriteCount2(8, 0, 0x36), telValueNegative(8, 0, 0x36),
    telWriteStart0(9, 0, 0x36), telValueNegativeStart(9, 0, 0x36, 0x00),
    telCheckProgrammingMode(1),
    telValueRead(10, 0, 0x36), telValueResponse1(10, 0, 0x36, 0x01),
    tel(END, 0, 0, 0, nullptr, {0}));

// without a programming pin the mode can not be set, the write is answered negatively and the mode stays 0
static Telegrams progModeNoPinTelegrams = telegrams(
    telConnect(),
    telValueWrite1(0, 0, 0x36, 0x01),
    telValueNegative(0, 0, 0x36),
    telCheckProgrammingMode(0),
    telValueRead(1, 0, 0x36), telValueResponse1(1, 0, 0x36, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseDescription =
    makeSystemBTestCase("SYSTEM B device object property descriptions", descriptionTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseVersion =
    makeSystemBTestCase("SYSTEM B device object PID_VERSION", versionTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseVersionWrite =
    makeSystemBTestCase("SYSTEM B device object PID_VERSION write", versionWriteTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseRoutingCount =
    makeSystemBTestCase("SYSTEM B device object PID_ROUTING_COUNT", routingCountTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseMaxRetryCount =
    makeSystemBTestCase("SYSTEM B device object PID_MAX_RETRY_COUNT", maxRetryCountTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseWriteCount =
    makeSystemBTestCase("SYSTEM B device object write without one element",
                        writeCountTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseProgMode =
    makeSystemBTestCase("SYSTEM B device object PID_PROGMODE", progModeTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseProgModeNoPin =
    makeSystemBTestCase("SYSTEM B device object PID_PROGMODE without programming pin",
                        progModeNoPinTelegrams.data(), tc_setupNoProgPin, nullptr);

TEST_CASE("SYSTEM B device object", "[protocol][device-object]")
{
    executeTest(BCU_07B0, &testCaseDescription);
    executeTest(BCU_07B0, &testCaseVersion);
    executeTest(BCU_07B0, &testCaseVersionWrite);
    executeTest(BCU_07B0, &testCaseRoutingCount);
    executeTest(BCU_07B0, &testCaseMaxRetryCount);
    executeTest(BCU_07B0, &testCaseWriteCount);
    executeTest(BCU_07B0, &testCaseProgMode);
    executeTest(BCU_07B0, &testCaseProgModeNoPin);
}
