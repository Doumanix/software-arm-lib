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

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

#define PROG_PIN_TEST (PIO2_0) // a valid pin, BcuBase treats pin value 0 as "no programming pin"

// access byte of the property description of the device object (KNX Spec 06 Profiles A.2.3, column 07B0h): read level
// in the high nibble, write level in the low nibble; read only 3/x, writable 3/3, PID_HARDWARE_TYPE 3/1
#define ACCESS_RO (0x30)
#define ACCESS_RW (0x33)
#define ACCESS_HW (0x31)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    bcuUnderTest->progPin = PROG_PIN_TEST;
    telegramPreparation(bcuUnderTest, tel, telCount);
}

static void tc_setupNoProgPin(Telegram* tel, uint16_t telCount)
{
    tc_setup(tel, telCount);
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

#define TEL_SET_ROUTE_CNT(value) {LOOP, 0, 0, value, setRouteCnt, {0}}
#define TEL_CHECK_ROUTE_CNT(value) {LOOP, 0, 0, value, checkRouteCnt, {0}}
#define TEL_SET_MAX_RETRANSMIT(value) {LOOP, 0, 0, value, setMaxRetransmit, {0}}
#define TEL_CHECK_MAX_RETRANSMIT(value) {LOOP, 0, 0, value, checkMaxRetransmit, {0}}
#define TEL_CHECK_PROGRAMMING_MODE(value) {LOOP, 0, 0, value, checkProgrammingMode, {0}}

// A_PropertyValue_Write with 0 elements, 2 elements and the start index 0: the octets behind the APDU must not be used
#define TEL_WRITE_COUNT_0(seq, obj, pid) \
    {TEL_RX, 12, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, pid, 0x00, 0x01, 0xFF}}, \
    TEL_ACK_TX(seq)
#define TEL_WRITE_COUNT_2(seq, obj, pid) \
    {TEL_RX, 14, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, pid, 0x20, 0x01, 0xFF, 0xFF}}, \
    TEL_ACK_TX(seq)
#define TEL_WRITE_START_0(seq, obj, pid) \
    {TEL_RX, 13, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, pid, 0x10, 0x00, 0xFF}}, \
    TEL_ACK_TX(seq)

// negative response of a property value service: no elements, the given start index
#define TEL_VALUE_NEGATIVE(seq, obj, pid) TEL_VALUE_NEGATIVE_START(seq, obj, pid, 0x01)
#define TEL_VALUE_NEGATIVE_START(seq, obj, pid, start) \
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, TPCI_DATA(seq), 0xD6, obj, pid, 0x00, start}}, \
    TEL_ACK_RX(seq)
// all properties of the device object, the first twelve ones are the ones the object had before
static Telegram descriptionTelegrams[] =
{
    TEL_CONNECT,
    TEL_DESC_READ(0, 0, 0x01), TEL_DESC_RESPONSE(0, 0, 0x01, 0x04, 1, ACCESS_RO),  // PID_OBJECT_TYPE
    TEL_DESC_READ(1, 0, 0x0E), TEL_DESC_RESPONSE(1, 0, 0x0E, 0x91, 1, ACCESS_RW),  // PID_DEVICE_CONTROL
    TEL_DESC_READ(2, 0, 0x05), TEL_DESC_RESPONSE(2, 0, 0x05, 0x80, 1, ACCESS_RW),  // PID_LOAD_STATE_CONTROL
    TEL_DESC_READ(3, 0, 0x08), TEL_DESC_RESPONSE(3, 0, 0x08, 0x84, 1, ACCESS_RW),  // PID_SERVICE_CONTROL
    TEL_DESC_READ(4, 0, 0x09), TEL_DESC_RESPONSE(4, 0, 0x09, 0x02, 1, ACCESS_RO),  // PID_FIRMWARE_REVISION
    TEL_DESC_READ(5, 0, 0x0B), TEL_DESC_RESPONSE(5, 0, 0x0B, 0x16, 1, ACCESS_RO),  // PID_SERIAL_NUMBER
    TEL_DESC_READ(6, 0, 0x0C), TEL_DESC_RESPONSE(6, 0, 0x0C, 0x12, 1, ACCESS_RO),  // PID_MANUFACTURER_ID
    TEL_DESC_READ(7, 0, 0x0F), TEL_DESC_RESPONSE(7, 0, 0x0F, 0x1A, 1, ACCESS_RO),  // PID_ORDER_INFO
    TEL_DESC_READ(8, 0, 0x10), TEL_DESC_RESPONSE(8, 0, 0x10, 0x02, 1, ACCESS_RO),  // PID_PEI_TYPE
    TEL_DESC_READ(9, 0, 0x11), TEL_DESC_RESPONSE(9, 0, 0x11, 0x02, 1, ACCESS_RO),  // PID_PORT_CONFIGURATION
    TEL_DESC_READ(10, 0, 0x4E), TEL_DESC_RESPONSE(10, 0, 0x4E, 0x96, 1, ACCESS_HW), // PID_HARDWARE_TYPE
    TEL_DESC_READ(11, 0, 0x38), TEL_DESC_RESPONSE(11, 0, 0x38, 0x04, 1, ACCESS_RO), // PID_MAX_APDULENGTH
    // the new ones, PID_VERSION is PDT_VERSION, PID_PROGMODE is PDT_BITSET8 and writable
    TEL_DESC_READ(12, 0, 0x19), TEL_DESC_RESPONSE(12, 0, 0x19, 0x30, 1, ACCESS_RO), // PID_VERSION
    TEL_DESC_READ(13, 0, 0x33), TEL_DESC_RESPONSE(13, 0, 0x33, 0x82, 1, ACCESS_RW), // PID_ROUTING_COUNT
    TEL_DESC_READ(14, 0, 0x34), TEL_DESC_RESPONSE(14, 0, 0x34, 0x91, 1, ACCESS_RW), // PID_MAX_RETRY_COUNT
    TEL_DESC_READ(15, 0, 0x36), TEL_DESC_RESPONSE(15, 0, 0x36, 0xB3, 1, ACCESS_RW), // PID_PROGMODE
    // selected by the index, the property id is sent by the device
    {TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(16), 0xD8, 0x00, 0x00, 15}},
    TEL_ACK_TX(16),
    {TEL_TX, 15, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, TPCI_DATA(16), 0xD9, 0x00, 0x36, 15, 0xB3, 0x00, 0x01, ACCESS_RW}},
    TEL_ACK_RX(16),
    {TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(17), 0xD8, 0x00, 0x00, 12}},
    TEL_ACK_TX(17),
    {TEL_TX, 15, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, TPCI_DATA(17), 0xD9, 0x00, 0x19, 12, 0x30, 0x00, 0x01, ACCESS_RO}},
    TEL_ACK_RX(17),
    // the group address table object has the access byte of Vol 6 A.2.4 (see test_prot_table_objects_systemb.cpp)
    TEL_DESC_READ(18, 1, 0x05), TEL_DESC_RESPONSE(18, 1, 0x05, 0x80, 1, ACCESS_RW),
    {END, 0, 0, 0, nullptr, {0}}
};

// DPT_Version (U5U5U6) of SBLIB_VERSION: magic number 0, version number = high byte, revision number = low byte
#define SBLIB_VERSION_DPT217 ((((SBLIB_VERSION) >> 8) << 6) | ((SBLIB_VERSION) & 0xFF))

static Telegram versionTelegrams[] =
{
    TEL_CONNECT,
    TEL_VALUE_READ(0, 0, 0x19),
    {TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(0), 0xD6, 0x00, 0x19, 0x10, 0x01,
                              (SBLIB_VERSION_DPT217) >> 8, (SBLIB_VERSION_DPT217) & 0xFF}},
    TEL_ACK_RX(0),
    {END, 0, 0, 0, nullptr, {0}}
};

// the value can not be written
static Telegram versionWriteTelegrams[] =
{
    TEL_CONNECT,
    TEL_VALUE_WRITE_5(0, 0, 0x19, 0x00, 0x00, 0x00, 0x00, 0x00),
    TEL_VALUE_NEGATIVE(0, 0, 0x19),
    {END, 0, 0, 0, nullptr, {0}}
};

// PID_ROUTING_COUNT: bit 4..6 are the routing counter, the reserved bits are read as 0 and ignored on write, the
// reserved bits of the stored byte are kept
static Telegram routingCountTelegrams[] =
{
    TEL_CONNECT,
    TEL_SET_ROUTE_CNT(0x6F),
    TEL_VALUE_READ(0, 0, 0x33), TEL_VALUE_RESPONSE_1(0, 0, 0x33, 0x60),
    TEL_VALUE_WRITE_1(1, 0, 0x33, 0x25), TEL_VALUE_RESPONSE_1(1, 0, 0x33, 0x20),
    TEL_CHECK_ROUTE_CNT(0x2F),
    TEL_VALUE_WRITE_1(2, 0, 0x33, 0xFF), TEL_VALUE_RESPONSE_1(2, 0, 0x33, 0x70),
    TEL_CHECK_ROUTE_CNT(0x7F),
    TEL_VALUE_WRITE_1(3, 0, 0x33, 0x00), TEL_VALUE_RESPONSE_1(3, 0, 0x33, 0x00),
    TEL_CHECK_ROUTE_CNT(0x0F),
    TEL_VALUE_READ(4, 0, 0x33), TEL_VALUE_RESPONSE_1(4, 0, 0x33, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// PID_MAX_RETRY_COUNT: busy_retry in bit 4..6 and nak_retry in bit 0..2 of the property, in bit 7..5 and 2..0 of the
// stored byte, the default 33h of the property is 63h stored
static Telegram maxRetryCountTelegrams[] =
{
    TEL_CONNECT,
    TEL_SET_MAX_RETRANSMIT(0x63),
    TEL_VALUE_READ(0, 0, 0x34), TEL_VALUE_RESPONSE_1(0, 0, 0x34, 0x33),
    TEL_VALUE_WRITE_1(1, 0, 0x34, 0x52), TEL_VALUE_RESPONSE_1(1, 0, 0x34, 0x52),
    TEL_CHECK_MAX_RETRANSMIT(0xA2),
    TEL_VALUE_READ(2, 0, 0x34), TEL_VALUE_RESPONSE_1(2, 0, 0x34, 0x52),
    // reserved bits 3 and 7 are ignored
    TEL_VALUE_WRITE_1(3, 0, 0x34, 0xFF), TEL_VALUE_RESPONSE_1(3, 0, 0x34, 0x77),
    TEL_CHECK_MAX_RETRANSMIT(0xE7),
    // the reserved bits 3 and 4 of the stored byte are kept
    TEL_SET_MAX_RETRANSMIT(0x1A),
    TEL_VALUE_READ(4, 0, 0x34), TEL_VALUE_RESPONSE_1(4, 0, 0x34, 0x02),
    TEL_VALUE_WRITE_1(5, 0, 0x34, 0x31), TEL_VALUE_RESPONSE_1(5, 0, 0x34, 0x31),
    TEL_CHECK_MAX_RETRANSMIT(0x79),
    {END, 0, 0, 0, nullptr, {0}}
};

// PID_PROGMODE: bit 0 is the programming mode, the default is 0 and the reserved bits are ignored on write
static Telegram progModeTelegrams[] =
{
    TEL_CONNECT,
    TEL_CHECK_PROGRAMMING_MODE(0),
    TEL_VALUE_READ(0, 0, 0x36), TEL_VALUE_RESPONSE_1(0, 0, 0x36, 0x00),
    TEL_VALUE_WRITE_1(1, 0, 0x36, 0x01), TEL_VALUE_RESPONSE_1(1, 0, 0x36, 0x01),
    TEL_CHECK_PROGRAMMING_MODE(1),
    TEL_VALUE_READ(2, 0, 0x36), TEL_VALUE_RESPONSE_1(2, 0, 0x36, 0x01),
    TEL_VALUE_WRITE_1(3, 0, 0x36, 0xFE), TEL_VALUE_RESPONSE_1(3, 0, 0x36, 0x00),
    TEL_CHECK_PROGRAMMING_MODE(0),
    TEL_VALUE_WRITE_1(4, 0, 0x36, 0xFF), TEL_VALUE_RESPONSE_1(4, 0, 0x36, 0x01),
    TEL_CHECK_PROGRAMMING_MODE(1),
    TEL_VALUE_WRITE_1(5, 0, 0x36, 0x00), TEL_VALUE_RESPONSE_1(5, 0, 0x36, 0x00),
    TEL_CHECK_PROGRAMMING_MODE(0),
    {END, 0, 0, 0, nullptr, {0}}
};

// writes without exactly one element are answered negatively, the routing count, the retries and the programming mode
// stay as they are
static Telegram writeCountTelegrams[] =
{
    TEL_CONNECT,
    TEL_SET_ROUTE_CNT(0x6F),
    TEL_SET_MAX_RETRANSMIT(0x63),
    TEL_WRITE_COUNT_0(0, 0, 0x33), TEL_VALUE_NEGATIVE(0, 0, 0x33),
    TEL_WRITE_COUNT_2(1, 0, 0x33), TEL_VALUE_NEGATIVE(1, 0, 0x33),
    TEL_WRITE_START_0(2, 0, 0x33), TEL_VALUE_NEGATIVE_START(2, 0, 0x33, 0x00),
    TEL_WRITE_COUNT_0(3, 0, 0x34), TEL_VALUE_NEGATIVE(3, 0, 0x34),
    TEL_WRITE_COUNT_2(4, 0, 0x34), TEL_VALUE_NEGATIVE(4, 0, 0x34),
    TEL_WRITE_START_0(5, 0, 0x34), TEL_VALUE_NEGATIVE_START(5, 0, 0x34, 0x00),
    TEL_CHECK_ROUTE_CNT(0x6F),
    TEL_CHECK_MAX_RETRANSMIT(0x63),
    TEL_VALUE_WRITE_1(6, 0, 0x36, 0x01), TEL_VALUE_RESPONSE_1(6, 0, 0x36, 0x01),
    TEL_WRITE_COUNT_0(7, 0, 0x36), TEL_VALUE_NEGATIVE(7, 0, 0x36),
    TEL_WRITE_COUNT_2(8, 0, 0x36), TEL_VALUE_NEGATIVE(8, 0, 0x36),
    TEL_WRITE_START_0(9, 0, 0x36), TEL_VALUE_NEGATIVE_START(9, 0, 0x36, 0x00),
    TEL_CHECK_PROGRAMMING_MODE(1),
    TEL_VALUE_READ(10, 0, 0x36), TEL_VALUE_RESPONSE_1(10, 0, 0x36, 0x01),
    {END, 0, 0, 0, nullptr, {0}}
};

// without a programming pin the mode can not be set, the write is answered negatively and the mode stays 0
static Telegram progModeNoPinTelegrams[] =
{
    TEL_CONNECT,
    TEL_VALUE_WRITE_1(0, 0, 0x36, 0x01),
    TEL_VALUE_NEGATIVE(0, 0, 0x36),
    TEL_CHECK_PROGRAMMING_MODE(0),
    TEL_VALUE_READ(1, 0, 0x36), TEL_VALUE_RESPONSE_1(1, 0, 0x36, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

#define DEVICE_OBJECT_TEST_CASE(NAME, TITLE, SETUP, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, SETUP, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
DEVICE_OBJECT_TEST_CASE(testCaseDescription, "SYSTEM B device object property descriptions", tc_setup,
                        descriptionTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseVersion, "SYSTEM B device object PID_VERSION", tc_setup, versionTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseVersionWrite, "SYSTEM B device object PID_VERSION write", tc_setup,
                        versionWriteTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseRoutingCount, "SYSTEM B device object PID_ROUTING_COUNT", tc_setup,
                        routingCountTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseMaxRetryCount, "SYSTEM B device object PID_MAX_RETRY_COUNT", tc_setup,
                        maxRetryCountTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseWriteCount, "SYSTEM B device object write without one element", tc_setup,
                        writeCountTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseProgMode, "SYSTEM B device object PID_PROGMODE", tc_setup, progModeTelegrams);
DEVICE_OBJECT_TEST_CASE(testCaseProgModeNoPin, "SYSTEM B device object PID_PROGMODE without programming pin",
                        tc_setupNoProgPin, progModeNoPinTelegrams);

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
