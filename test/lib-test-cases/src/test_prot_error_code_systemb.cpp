/*
 * Protocol tests of PID_ERROR_CODE (28) of the interface objects 1 to 5 of SYSTEM B (mask version 07B0h): the error
 * code 6 (insufficient non volatile memory, DPT_ErrorClass_System, KNX Spec 03_07_02 20.011) is set when the data
 * relative allocation does not fit (03_05_03 3.5.1.3) and reset to 0 when the object leaves the load state Error
 * (03_05_01 4.2.28).
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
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

#define PID_ERROR_CODE_TEST (0x1C)
#define LOAD_STATE_ERROR (0x03)
#define ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY (0x06)

// the property is read only (3/x in Vol 6 A.2.4 to A.2.8) and a PDT_UNSIGNED_CHAR (alt. of PDT_ENUM8, 03_05_01 4.2.28),
// the interface objects 1 to 5 keep the access byte of the base class (50h for a read only property)
#define PDT_UNSIGNED_CHAR_RO (0x02)
#define ACCESS_OTHER_RO (0x50)

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

#define TEL_ERROR_CODE(seq, obj, code) TEL_VALUE_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_VALUE_RESPONSE_1(seq, obj, PID_ERROR_CODE_TEST, code)
#define TEL_ERROR_CODE_DESC(seq, obj) TEL_DESC_READ(seq, obj, PID_ERROR_CODE_TEST), \
    TEL_DESC_RESPONSE(seq, obj, PID_ERROR_CODE_TEST, PDT_UNSIGNED_CHAR_RO, 1, ACCESS_OTHER_RO)
// negative response of a property value service: no elements, start index 1
#define TEL_VALUE_NEGATIVE(seq, obj, pid) \
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, TPCI_DATA(seq), 0xD6, obj, pid, 0x00, 0x01}}, \
    TEL_ACK_RX(seq)

// description and the default after start: no error in all five objects
static Telegram descriptionTelegrams[] =
{
    TEL_CONNECT,
    TEL_ERROR_CODE_DESC(0, 1), TEL_ERROR_CODE_DESC(1, 2), TEL_ERROR_CODE_DESC(2, 3), TEL_ERROR_CODE_DESC(3, 4),
    TEL_ERROR_CODE_DESC(4, 5),
    TEL_ERROR_CODE(5, 1, 0x00), TEL_ERROR_CODE(6, 2, 0x00), TEL_ERROR_CODE(7, 3, 0x00), TEL_ERROR_CODE(8, 4, 0x00),
    TEL_ERROR_CODE(9, 5, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// The allocation of the group object table (object 3) does not fit into the 2048 octets: load state Error, table
// address 0 and the error code only in this object. The write of the property is rejected, Start Loading does not
// leave Error, Unload does and resets the error code, a following allocation that fits keeps it at 0.
static Telegram overflowTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC(1, 1, 0x00, 0x08, 0x00, 0x00, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC(3, 3, 0x09, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_LOAD_STATE(4, 3, LOAD_STATE_ERROR),
    TEL_TABLE_REFERENCE(5, 3, 0x00, 0x00),
    TEL_ERROR_CODE(6, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(7, 1, 0x00), TEL_ERROR_CODE(8, 2, 0x00), TEL_ERROR_CODE(9, 4, 0x00), TEL_ERROR_CODE(10, 5, 0x00),
    TEL_TABLE_REFERENCE(11, 1, 0x37, 0x00),
    TEL_VALUE_WRITE_1(12, 3, PID_ERROR_CODE_TEST, 0x00), TEL_VALUE_NEGATIVE(12, 3, PID_ERROR_CODE_TEST),
    TEL_ERROR_CODE(13, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(14, 3, 0x01, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(15, 3, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(16, 3, 0x04, 0x00),
    TEL_ERROR_CODE(17, 3, 0x00),
    TEL_START_LOADING(18, 3), TEL_ALLOC(19, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_ERROR_CODE(20, 3, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// every object gets its own code: the overflow of the object 5 does not touch the object 4 and vice versa
static Telegram overflowOtherObjectsTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 5), TEL_ALLOC(1, 5, 0x09, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(2, 5, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_ERROR_CODE(3, 4, 0x00), TEL_ERROR_CODE(4, 1, 0x00),
    TEL_START_LOADING(5, 1), TEL_ALLOC(6, 1, 0x09, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    TEL_ERROR_CODE(7, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    TEL_LOAD_EVENT(8, 5, 0x04, 0x00),
    TEL_ERROR_CODE(9, 5, 0x00), TEL_ERROR_CODE(10, 1, ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY),
    {END, 0, 0, 0, nullptr, {0}}
};

#define ERROR_CODE_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, NULL, tc_setup, NULL, NULL, NULL, TELEGRAMS}
ERROR_CODE_TEST_CASE(testCaseDescription, "SYSTEM B PID_ERROR_CODE description and default", descriptionTelegrams);
ERROR_CODE_TEST_CASE(testCaseOverflow, "SYSTEM B PID_ERROR_CODE allocation overflow and reset", overflowTelegrams);
ERROR_CODE_TEST_CASE(testCaseOverflowOtherObjects, "SYSTEM B PID_ERROR_CODE per object",
                     overflowOtherObjectsTelegrams);

TEST_CASE("SYSTEM B PID_ERROR_CODE", "[protocol][error-code]")
{
    executeTest(BCU_07B0, &testCaseDescription);
    executeTest(BCU_07B0, &testCaseOverflow);
    executeTest(BCU_07B0, &testCaseOverflowOtherObjects);
}
