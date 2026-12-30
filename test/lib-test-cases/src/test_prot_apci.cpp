/**************************************************************************//**
 * @addtogroup SBLIB_MAIN_GROUP Selfbus library
 * @defgroup SBLIB_UNIT_TEST Unit tests
 * @ingroup SBLIB_MAIN_GROUP
 * @brief   Catch unit test for APCI processing
 * @details
 *
 *
 * @{
 *
 * @file   test_prot_apci.cpp
 * @author Darthyson <darth@maptrack.de> Copyright (c) 2022
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#include <sblib/eib/apci.h>
#include <sblib/utils.h>
#include <sblib/internal/bootloader_commands.h>
#include <protocol.h>
#include "prot_systemb_telegrams.h"
#include <array>

#include <catch.hpp> // If possible, include catch.hpp as last header


#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    // bcuUnderTest->setTL4State(TLayer4::CLOSED); // to "reset" connection for next test
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

static Telegram apciAdcReadPduTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_ADC_READ_PDU
    {TEL_RX, 9, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x62, 0x41, 0x80, 0x89}},
    // 3. Check T_ACK, loop() once so APCI_ADC_RESPONSE_PDU will be send
    {TEL_TX, 7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_ADC_RESPONSE_PDU
    {TEL_TX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x41, 0xC0, 0x89, 0x00, 0x00}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryReadTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_MEMORY_READ_PDU count = 2, address = (BCU1: 0x105, BIM112: 0x3F05) (UserEeprom.deviceTypeH and UserEeprom.deviceTypeL)
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x42, 0x02, 0x01, 0x05}},
    // 3. Check T_ACK, loop() once so APCI_MEMORY_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_MEMORY_RESPONSE_PDU count = 2, address = (BCU1: 0x105, BIM112: 0x3F05), value = DEVICE = 0x2060
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x42, 0x42, 0x01, 0x05, 0x20, 0x60}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryWriteTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_MEMORY_WRITE_PDU count = 2, address = (BCU1: 0x105, BIM112: 0x3F05), value = 0xCDEF
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, 0x42, 0x82, 0x01, 0x05, 0xCD, 0xEF}},
    // 3. Check T_ACK, loop() once
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_MEMORY_READ_PDU count = 2, address = (BCU1: 0x105, BIM112: 0x3F05) (UserEeprom.deviceTypeH and UserEeprom.deviceTypeL)
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x46, 0x02, 0x01, 0x05}},
    // 5. Check T_ACK, loop() once so APCI_MEMORY_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    // 6. APCI_MEMORY_RESPONSE_PDU count = 2, address = (BCU1: 0x105, BIM112: 0x3F05), value = 0xCDEF
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x42, 0x42, 0x01, 0x05, 0xCD, 0xEF}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciDeviceDescriptorReadTelegrams[] =
{
    // 1. APCI_DEVICEDESCRIPTOR_READ_PDU
    {TEL_RX,  8, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x03, 0x00}},
    // 2. DeviceDescriptorResponse
    {TEL_TX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x63, 0x03, 0x40, dummyMaskVersionHigh, dummyMaskVersionLow}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciDeviceDescriptorReadConnectedTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_DEVICEDESCRIPTOR_READ_PDU
    {TEL_RX,  8, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0x00}},
    // 3. Check T_ACK, loop() once so APCI_DEVICEDESCRIPTOR_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. DeviceDescriptorResponse
    {TEL_TX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x63, 0x43, 0x40, dummyMaskVersionHigh, dummyMaskVersionLow}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciBasicRestartTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_BASIC_RESTART_PDU
    {TEL_RX,  8, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0x80}},
    // 3. Check T_ACK
    {TEL_TX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. T_DISCONNECT_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x81}},
    {END, 0, 0, 0, nullptr, {0}}
};

// step function to check the restart scheduled by the Master Reset (variable = expected RestartType)
static void checkScheduledRestart([[maybe_unused]] void* state, unsigned int expectedType)
{
    CHECK(static_cast<unsigned int>(bcuUnderTest->restartType) == expectedType);
}

/** Step that checks the restart scheduled by the Master Reset, see checkScheduledRestart() */
static constexpr Telegram checkRestart(const RestartType type)
{
    return {LOOP, 0, 0, static_cast<unsigned int>(type), checkScheduledRestart, {0}};
}

static Telegram apciMasterResetTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_MASTER_RESET_PDU eraseCode = BOOTLOADER_MAGIC_ERASE == T_MASTERRESET_FACTORY_WO_IA,
    //                          channelNumber = BOOTLOADER_MAGIC_CHANNEL = 255
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0x81,  T_MASTERRESET_FACTORY_WO_IA, 255}},
    // 3. Check T_ACK, loop() once so APCI_MASTER_RESET_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_MASTER_RESET_RESPONSE_PDU => T_RESTART_NO_ERROR with 1 second, loop() once so T_DISCONNECT_PDU will be sent
    {TEL_TX, 11, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x43, 0xA1, 0x00, 0x00, 0x01}},
    checkRestart(RestartType::MasterIntoBootloader),
    // 5. T_DISCONNECT_PDU
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x81}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMasterResetConfirmedRestartTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // APCI_MASTER_RESET_PDU eraseCode = T_MASTERRESET_CONFIRMED_RESTART, channelNumber = 0
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0x81, T_MASTERRESET_CONFIRMED_RESTART, 0x00}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // T_RESTART_NO_ERROR with a Process Time of 1 second, the restart is scheduled
    {TEL_TX, 11, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x43, 0xA1, 0x00, 0x00, 0x01}},
    checkRestart(RestartType::Master),
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x81}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMasterResetUnsupportedEraseCodeTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // APCI_MASTER_RESET_PDU eraseCode = T_MASTERRESET_FACTORY_RESET, channelNumber = 0
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0x81, T_MASTERRESET_FACTORY_RESET, 0x00}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // T_RESTART_UNSUPPORTED_ERASE_CODE with a Process Time of 0, no restart is scheduled
    {TEL_TX, 11, 1, 0, NULL,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x43, 0xA1, T_RESTART_UNSUPPORTED_ERASE_CODE, 0x00, 0x00}},
    checkRestart(RestartType::None),
    // the device does not disconnect on its own, so let the restart timeout run out and check again
    {TIMER_TICK, 300, 4, 0, NULL, {}},
    checkRestart(RestartType::None),
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x81}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMasterResetInvalidChannelTelegrams[] =
{
    {TEL_RX,  7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // eraseCode = T_MASTERRESET_CONFIRMED_RESTART, channelNumber = 1
    {TEL_RX, 10, 0, 0, nullptr,
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0x81, T_MASTERRESET_CONFIRMED_RESTART, 0x01}},
    {TEL_TX,  7, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // T_RESTART_INVALID_CHANNEL_NUMBER with a Process Time of 0, no restart is scheduled
    {TEL_TX, 11, 1, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x43, 0xA1, T_RESTART_INVALID_CHANNEL_NUMBER, 0x00, 0x00}},
    checkRestart(RestartType::None),
    {TEL_RX,  7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}}, // T_ACK of the response
    // an Erase Code that is not supported is answered as such, whatever the Channel Number is
    {TEL_RX, 10, 0, 0, nullptr,
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0x81, T_MASTERRESET_RESET_IA, 0x01}},
    {TEL_TX,  7, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    {TEL_TX, 11, 1, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x47, 0xA1, T_RESTART_UNSUPPORTED_ERASE_CODE, 0x00, 0x00}},
    checkRestart(RestartType::None),
    {TEL_RX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x81}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciAuthorizeRequestTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX, 7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_AUTHORIZE_REQUEST_PDU
    {TEL_RX, 8, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD1}},
    // 3. Check T_ACK, loop() once so APCI_AUTHORIZE_RESPONSE_PDU will be send
    {TEL_TX, 7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_AUTHORIZE_RESPONSE_PDU
    {TEL_TX, 9, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x62, 0x43, 0xD2, 0x00}},
    {END, 0, 0, 0, nullptr, {0}}
};

// SYSTEM B ignores an A_Authorize_Request without the key (KNX 03_03_07 v02.01.01 3.5.7 Figure 86: a reserved octet and
// the key of 4 octets behind the APCI)
static Telegram apciAuthorizeRequestTelegrams_SystemB[] =
{
    {TEL_RX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    {TEL_RX, 13, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, 0x43, 0xD1, 0x00, 0x11, 0x22, 0x33, 0x44}},
    {TEL_TX, 7, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {TEL_TX, 9, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x62, 0x43, 0xD2, 0x00}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyDescriptionReadTelegrams_BCU1[] =
{
    // special BCU 1 version, which should not respond
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_DESCRIPTION_READ_PDU, objIdx = 0x00 (deviceObjectProps) , propId = 0x0C (PID_MANUFACTURER_ID), index = 0x00
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD8, 0x00, 0x0C, 0x00}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 5.
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyDescriptionReadTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_DESCRIPTION_READ_PDU, objIdx = 0x00 (deviceObjectProps) , propId = 0x0C (PID_MANUFACTURER_ID), index = 0x00
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD8, 0x00, 0x0C, 0x00}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_TX, 15, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, 0x43, 0xD9, 0x00, 0x0C, 0x00, 0x12, 0x00, 0x01, 0x50}},
    // 5. T_ACK for APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},
    // 6. APCI_PROPERTY_DESCRIPTION_READ_PDU, objIdx = 0x03 (appObjectProps) , propId = 0x0D (PID_PROG_VERSION), index = 0x00
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0xD8, 0x03, 0x0D, 0x00}},
    // 7. Check T_ACK, loop() once so APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    // 8. APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_TX, 15, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, 0x47, 0xD9, 0x03, 0x0D, 0x00, 0x15, 0x00, 0x01, 0x50}},
    // 9. T_ACK for APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC6}},
    // 10.
    {END, 0, 0, 0, nullptr, {0}}
};

// SYSTEM B has fixed interface object indices, index 3 is the group object table without PID_PROGRAM_VERSION,
// the application program 1 object is at index 4
static Telegram apciPropertyDescriptionReadTelegrams_SystemB[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_DESCRIPTION_READ_PDU, objIdx = 0x00 (device) , propId = 0x0C (PID_MANUFACTURER_ID), index = 0x00
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD8, 0x00, 0x0C, 0x00}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU with the property_index 6 of PID_MANUFACTURER_ID (KNX 03_03_07
    // v02.01.01 3.4.3.1 p. 56; DEVICE_OBJECT_PROPS in sblib/eib/systemb/properties.h)
    {TEL_TX, 15, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, 0x43, 0xD9, 0x00, 0x0C, 0x06, 0x12, 0x00, 0x01, 0x30}},
    // 5. T_ACK for APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},
    // 6. APCI_PROPERTY_DESCRIPTION_READ_PDU, objIdx = 0x04 (application program 1) , propId = 0x0D (PID_PROG_VERSION), index = 0x00
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0xD8, 0x04, 0x0D, 0x00}},
    // 7. Check T_ACK, loop() once so APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    // 8. APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU, writable, one element, the property_index 4 of PID_PROGRAM_VERSION
    // (APP_PROGRAM1_PROPS in sblib/eib/systemb/properties.h)
    {TEL_TX, 15, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, 0x47, 0xD9, 0x04, 0x0D, 0x04, 0x95, 0x00, 0x01, 0x33}},
    // 9. T_ACK for APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC6}},
    // 10.
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyValueReadTelegrams_BCU1[] =
{   // special BCU 1 version, which should not respond
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_VALUE_READ_PDU, objIdx = 0x00 (deviceObjectProps) , propId = 0x0C (PID_MANUFACTURER_ID), count = 1, start = 1
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD5, 0x00, 0x0C, 0x10, 0x01}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 5.
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyValueReadTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_VALUE_READ_PDU, objIdx = 0x00 (deviceObjectProps) , propId = 0x0C (PID_MANUFACTURER_ID), count = 1, start = 1
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD5, 0x00, 0x0C, 0x10, 0x01}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_PROPERTY_VALUE_RESPONSE_PDU (Manufacturer)
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, 0x43, 0xD6, 0x00, 0x0C, 0x10, 0x01, (MANUFACTURER >> 8), (MANUFACTURER & 0xFF)}},
    // 5. T_ACK for APCI_PROPERTY_VALUE_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},

    // 6. APCI_PROPERTY_VALUE_READ_PDU, objIdx = 0x03 (appObjectProps) , propId = 0x0D (PID_PROG_VERSION), count = 1, start = 1
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0xD5, 0x03, 0x0D, 0x10, 0x01}},
    // 7. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    // 8. APCI_PROPERTY_VALUE_RESPONSE_PDU (Manufacturer, Device, Version)
    {TEL_TX, 17, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6A, 0x47, 0xD6, 0x03, 0x0D, 0x10, 0x01, (MANUFACTURER >> 8), (MANUFACTURER & 0xFF), (DEVICE >> 8), (DEVICE & 0xFF), VERSION}},
    // 9. T_ACK for APCI_PROPERTY_VALUE_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC6}},
    // 10.
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyValueReadTelegrams_SystemB[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_VALUE_READ_PDU, objIdx = 0x00 (device) , propId = 0x0C (PID_MANUFACTURER_ID), count = 1, start = 1
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD5, 0x00, 0x0C, 0x10, 0x01}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_PROPERTY_VALUE_RESPONSE_PDU (Manufacturer)
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, 0x43, 0xD6, 0x00, 0x0C, 0x10, 0x01, (MANUFACTURER >> 8), (MANUFACTURER & 0xFF)}},
    // 5. T_ACK for APCI_PROPERTY_VALUE_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},
    // 6.
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyValueWriteTelegrams_BCU1[] =
{   // special BCU 1 version, which should not respond
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_VALUE_WRITE_PDU, objIdx = 0x00 (deviceObjectProps) , propId = 0x4E (PID_HARDWARE_TYPE), count = 1, start = 1, length 6
    {TEL_RX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD7, 0x00, 0x4E, 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 5.
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciPropertyValueWriteTelegrams[] =
{
    // 1. T_CONNECT_PDU (0x80) from sourceAddr=10.0.1 to destAddr=10.0.0
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // 2. APCI_PROPERTY_VALUE_WRITE_PDU, objIdx = 0x00 (deviceObjectProps) , propId = 0x4E (PID_HARDWARE_TYPE), count = 1, start = 1, length 6
    {TEL_RX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD7, 0x00, 0x4E, 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    // 3. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // 4. APCI_PROPERTY_VALUE_RESPONSE_PDU objIdx = 0x00 (deviceObjectProps) , propId = 0x4E (PID_HARDWARE_TYPE)
    {TEL_TX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, 0x43, 0xD6, 0x00, 0x4E, 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    // 5. T_ACK for APCI_PROPERTY_VALUE_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},
    // 6. APCI_PROPERTY_VALUE_WRITE_PDU, objIdx = 0x03 (appObjectProps) , propId = 0x1B (PID_MCB_TABLE), count = 1, start = 1, length 8
    {TEL_RX, 20, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0xD7, 0x03, 0x1B, 0x10, 0x01, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80}},
    // 7. Check T_ACK, loop() once so APCI_PROPERTY_VALUE_RESPONSE_PDU will be send
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    // 8. APCI_PROPERTY_VALUE_RESPONSE_PDU objIdx = 0x03 (appObjectProps) , propId = 0x1B (PID_MCB_TABLE)
    {TEL_TX, 20, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, 0x47, 0xD6, 0x03, 0x1B, 0x10, 0x01, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80}},
    // 9. T_ACK for APCI_PROPERTY_VALUE_RESPONSE_PDU
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC6}},
    // 10.
    {END, 0, 0, 0, nullptr, {0}}
};

// SYSTEM B: like apciPropertyValueWriteTelegrams, but PID_MCB_TABLE of the object 3 (group object table) is written in
// the load state Loading only (KNX 03_05_01 4.2.27), so the write is rejected: number of elements 0, start index 1
static Telegram apciPropertyValueWriteTelegrams_SystemB[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    {TEL_RX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD7, 0x00, 0x4E,
                              0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {TEL_TX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, 0x43, 0xD6, 0x00, 0x4E,
                              0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},
    {TEL_RX, 20, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0xD7, 0x03, 0x1B,
                              0x10, 0x01, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x47, 0xD6, 0x03, 0x1B, 0x00, 0x01}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC6}},
    {END, 0, 0, 0, nullptr, {0}}
};


// load events: 00h No Operation, 01h Start Loading, 02h Load Completed, 03h Additional Load Controls, 04h Unload
// load states: 0 Unloaded, 1 Loaded, 2 Loading, 3 Error
// ways to reach a state, seq is the next sequence number, Error is reached by a data relative allocation of size 0 in
// Loading (KNX 03_05_03 3.5.1.2 ignores it in Loaded)
enum class StartState : uint8_t
{
    Unloaded,
    Loaded,
    Loading,
    Error
};

/** The load events that take the object @p obj to @p state, the first one with the sequence number @p seq */
static Telegrams telReach(const StartState state, const int seq, const int obj)
{
    switch (state)
    {
        case StartState::Unloaded:
            return telLoadEvent(seq, obj, 0x04, 0x00);

        case StartState::Loading:
            return telegrams(telReach(StartState::Unloaded, seq, obj), telLoadEvent(seq + 1, obj, 0x01, 0x02));

        case StartState::Loaded:
            return telegrams(telReach(StartState::Loading, seq, obj), telLoadEvent(seq + 2, obj, 0x02, 0x01));

        default:
            return telegrams(telReach(StartState::Loading, seq, obj),
                             telAlloc(seq + 2, obj, 0x00, 0x00, 0x00, 0x00, 0x03));
    }
}

/** The number of sequence numbers telReach() uses for @p state */
static int reachCount(const StartState state)
{
    switch (state)
    {
        case StartState::Unloaded:
            return 1;

        case StartState::Loading:
            return 2;

        default:
            return 3;
    }
}

// one transition: connect, reach the state, send the event, the response and the read back value hold the new state
static Telegrams telLoadTransition(const int obj, const StartState state, const int event, const int expected)
{
    const int seq = reachCount(state);
    return telegrams(telConnect(), telReach(state, 0, obj), telLoadEvent(seq, obj, event, expected),
                     telValueRead(seq + 1, obj, 0x05), telValueResponse1(seq + 1, obj, 0x05, expected),
                     telDisconnect());
}

// Additional Load Controls with a segment (data relative allocation) instead of a plain event
static Telegrams telLoadTransitionSegment(const int obj, const StartState state, const int expected)
{
    const int seq = reachCount(state);
    return telegrams(telConnect(), telReach(state, 0, obj), telLoadAdditional(seq, obj, expected),
                     telValueRead(seq + 1, obj, 0x05), telValueResponse1(seq + 1, obj, 0x05, expected),
                     telDisconnect());
}

// too short data (5 octets instead of 10) leave the state unchanged
static Telegrams telLoadShort(const int obj, const StartState state, const int event, const int expected)
{
    const int seq = reachCount(state);
    return telegrams(telConnect(), telReach(state, 0, obj),
                     telValueWrite5(seq, obj, 0x05, event, 0x00, 0x00, 0x00, 0x00),
                     telValueResponse1(seq, obj, 0x05, expected), telDisconnect());
}

// Table 94: all events from all states, an unknown event (09h) and too short data. The data relative allocation in
// Loaded is ignored (KNX 03_05_03 3.5.1.2).
static Telegrams telLoadStateSequence(const int obj)
{
    constexpr StartState FROM_UNLOADED = StartState::Unloaded;
    constexpr StartState FROM_LOADED = StartState::Loaded;
    constexpr StartState FROM_LOADING = StartState::Loading;
    constexpr StartState FROM_ERROR = StartState::Error;
    return telegrams(
        telLoadTransition(obj, FROM_UNLOADED, 0x00, 0x00), telLoadTransition(obj, FROM_UNLOADED, 0x01, 0x02),
        telLoadTransition(obj, FROM_UNLOADED, 0x02, 0x00), telLoadTransitionSegment(obj, FROM_UNLOADED, 0x00),
        telLoadTransition(obj, FROM_UNLOADED, 0x04, 0x00), telLoadTransition(obj, FROM_UNLOADED, 0x09, 0x00),
        telLoadTransition(obj, FROM_LOADED, 0x00, 0x01), telLoadTransition(obj, FROM_LOADED, 0x01, 0x02),
        telLoadTransition(obj, FROM_LOADED, 0x02, 0x01), telLoadTransitionSegment(obj, FROM_LOADED, 0x01),
        telLoadTransition(obj, FROM_LOADED, 0x04, 0x00), telLoadTransition(obj, FROM_LOADED, 0x09, 0x01),
        telLoadTransition(obj, FROM_LOADING, 0x00, 0x02), telLoadTransition(obj, FROM_LOADING, 0x01, 0x02),
        telLoadTransition(obj, FROM_LOADING, 0x02, 0x01), telLoadTransitionSegment(obj, FROM_LOADING, 0x02),
        telLoadTransition(obj, FROM_LOADING, 0x04, 0x00), telLoadTransition(obj, FROM_LOADING, 0x09, 0x02),
        telLoadTransition(obj, FROM_ERROR, 0x00, 0x03), telLoadTransition(obj, FROM_ERROR, 0x01, 0x03),
        telLoadTransition(obj, FROM_ERROR, 0x02, 0x03), telLoadTransitionSegment(obj, FROM_ERROR, 0x03),
        telLoadTransition(obj, FROM_ERROR, 0x04, 0x00), telLoadTransition(obj, FROM_ERROR, 0x09, 0x03),
        telLoadShort(obj, FROM_LOADING, 0x04, 0x02), telLoadShort(obj, FROM_UNLOADED, 0x01, 0x00),
        telLoadShort(obj, FROM_ERROR, 0x04, 0x03));
}

static void setSystemBTableAddresses([[maybe_unused]] void* state, [[maybe_unused]] unsigned int var)
{
    UserEepromBCU2* eeprom = static_cast<UserEepromBCU2*>(bcuUnderTest->userEeprom);
    REQUIRE(eeprom->setAddrTabAddr(0x3456));
    REQUIRE(eeprom->setAssocTabAddr(0x3458));
    eeprom->setCommsTabAddr(0x3500);
    eeprom->setEibObjAddr(0x3600);
    eeprom->setCommsSeg0Addr(0x3700);
}

// objects 0..5 report their object type, object 6 does not exist
static Telegrams apciSystemBObjectTypeTelegrams = telegrams(
    telConnect(),
    telValueRead(0, 0, 0x01), telValueResponse2(0, 0, 0x01, 0x00, 0x00),
    telValueRead(1, 1, 0x01), telValueResponse2(1, 1, 0x01, 0x00, 0x01),
    telValueRead(2, 2, 0x01), telValueResponse2(2, 2, 0x01, 0x00, 0x02),
    telValueRead(3, 3, 0x01), telValueResponse2(3, 3, 0x01, 0x00, 0x09),
    telValueRead(4, 4, 0x01), telValueResponse2(4, 4, 0x01, 0x00, 0x03),
    telValueRead(5, 5, 0x01), telValueResponse2(5, 5, 0x01, 0x00, 0x04),
    // object 6 does not exist: description with 0 elements
    telDescRead(6, 6, 0x01), telDescResponse(6, 6, 0x01, 0x00, 0x00, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// PID_TABLE_REFERENCE is a 4 byte value, the upper two bytes are 0
static Telegrams apciSystemBTableReferenceTelegrams = telegrams(
    tel(TEL_RX, 7, 0, 0, setSystemBTableAddresses, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}),
    // the property_index 2 of PID_TABLE_REFERENCE (ADDR_TAB_PROPS in sblib/eib/systemb/properties.h)
    telDescRead(0, 1, 0x07), telDescResponse(0, 1, 0x07, 2, 0x09, 0x01, 0x30),
    telValueRead(1, 1, 0x07), telValueResponse4(1, 1, 0x07, 0x00, 0x00, 0x34, 0x56),
    telValueRead(2, 2, 0x07), telValueResponse4(2, 2, 0x07, 0x00, 0x00, 0x34, 0x58),
    telValueRead(3, 3, 0x07), telValueResponse4(3, 3, 0x07, 0x00, 0x00, 0x35, 0x00),
    telValueRead(4, 4, 0x07), telValueResponse4(4, 4, 0x07, 0x00, 0x00, 0x36, 0x00),
    telValueRead(5, 5, 0x07), telValueResponse4(5, 5, 0x07, 0x00, 0x00, 0x37, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// PID_PROGRAM_VERSION and PID_PEI_TYPE of the application programs 1 and 2 can be written and read back,
// the load state of object 5 is "unloaded" after a reset
static Telegrams apciSystemBApplicationTelegrams = telegrams(
    telConnect(),
    telValueRead(0, 5, 0x05), telValueResponse1(0, 5, 0x05, 0x00),
    telValueWrite5(1, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
    telValueResponse5(1, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
    telValueWrite5(2, 5, 0x0D, 0x00, 0x04, 0x20, 0x61, 0x02),
    telValueResponse5(2, 5, 0x0D, 0x00, 0x04, 0x20, 0x61, 0x02),
    telValueRead(3, 4, 0x0D), telValueResponse5(3, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
    telValueRead(4, 5, 0x0D), telValueResponse5(4, 5, 0x0D, 0x00, 0x04, 0x20, 0x61, 0x02),
    telValueWrite1(5, 4, 0x10, 0x01), telValueResponse1(5, 4, 0x10, 0x01),
    telValueWrite1(6, 5, 0x10, 0x02), telValueResponse1(6, 5, 0x10, 0x02),
    telValueRead(7, 4, 0x10), telValueResponse1(7, 4, 0x10, 0x01),
    telValueRead(8, 5, 0x10), telValueResponse1(8, 5, 0x10, 0x02),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseApciAdcReadPdu =
{
    "APCI_ADC_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciAdcReadPduTelegrams
};

static Test_Case testCaseApciMemoryReadPdu =
{
    "APCI_MEMORY_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciMemoryReadTelegrams
};

static Test_Case testCaseApciMemoryWritePdu =
{
    "APCI_MEMORY_WRITE_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciMemoryWriteTelegrams
};

static Test_Case testCaseApciDeviceDescriptorReadPdu =
{
    "APCI_DEVICEDESCRIPTOR_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciDeviceDescriptorReadTelegrams
};

static Test_Case testCaseApciDeviceDescriptorReadConnectedPdu =
{
    "APCI_DEVICEDESCRIPTOR_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciDeviceDescriptorReadConnectedTelegrams
};

static Test_Case testCaseApciBasicRestartPdu =
{
    "APCI_BASIC_RESTART_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciBasicRestartTelegrams
};

static Test_Case testCaseApciMasterResetPdu =
{
    "APCI_MASTER_RESET_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciMasterResetTelegrams
};

static Test_Case testCaseApciMasterResetConfirmedRestartPdu =
{
    "APCI_MASTER_RESET_PDU confirmed restart",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciMasterResetConfirmedRestartTelegrams
};

static Test_Case testCaseApciMasterResetUnsupportedEraseCodePdu =
{
    "APCI_MASTER_RESET_PDU unsupported erase code",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciMasterResetUnsupportedEraseCodeTelegrams
};

static Test_Case testCaseApciMasterResetInvalidChannelPdu =
{
    "APCI_MASTER_RESET_PDU invalid channel number",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    nullptr, // eePromSetup
    tc_setup,
    nullptr,
    nullptr,
    nullptr,
    apciMasterResetInvalidChannelTelegrams
};

static Test_Case testCaseApciAuthorizeRequestPdu =
{
    "APCI_AUTHORIZE_REQUEST_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciAuthorizeRequestTelegrams
};

static Test_Case testCaseApciPropertyDescriptionReadPdu =
{
    "APCI_PROPERTY_DESCRIPTION_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciPropertyDescriptionReadTelegrams
};

static Test_Case testCaseApciPropertyValueReadPdu =
{
    "APCI_PROPERTY_VALUE_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciPropertyValueReadTelegrams
};

static Test_Case testCaseApciPropertyValueWritePdu =
{
    "APCI_PROPERTY_VALUE_WRITE_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciPropertyValueWriteTelegrams
};

static void tc_setupVerifyMode(Telegram* tel, uint16_t telCount)
{
    tc_setup(tel, telCount);
    bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
}

// APCI_MEMORY_READ_PDU with number > 12 does not fit into an APDU: response with number 0 and the requested address
static Telegrams memoryReadTooMany(const int number)
{
    return telegrams(
        tel(TEL_RX,  7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}),
        tel(TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x42, number, 0x01, 0x05}),
        tel(TEL_TX,  7, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}),
        tel(TEL_TX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x63, 0x42, 0x40, 0x01, 0x05}),
        tel(END, 0, 0, 0, nullptr, {0}));
}

#if SBLIB_MAX_APDU_LENGTH == 15
static Telegrams apciMemoryReadNumber0x0DTelegrams = memoryReadTooMany(0x0D);
static Telegrams apciMemoryReadNumber0x0ETelegrams = memoryReadTooMany(0x0E);
static Telegrams apciMemoryReadNumber0x0FTelegrams = memoryReadTooMany(0x0F);
// the number field is 6 bit wide, 16..63 must not be masked to 0..15
static Telegrams apciMemoryReadNumber0x10Telegrams = memoryReadTooMany(0x10);
static Telegrams apciMemoryReadNumber0x11Telegrams = memoryReadTooMany(0x11);
static Telegrams apciMemoryReadNumber0x3FTelegrams = memoryReadTooMany(0x3F);
#endif

static Telegram apciMemoryWriteTooShortTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // number = 2, but only one data octet: ignored, no response
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x42, 0x82, 0x01, 0x05, 0xCD}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}}, // no response
    // the memory is unchanged
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x46, 0x02, 0x01, 0x05}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x42, 0x42, 0x01, 0x05, 0x20, 0x60}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryWriteTooLongTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // number = 1, but two data octets: ignored, no response
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, 0x42, 0x81, 0x01, 0x05, 0xCD, 0xEF}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}}, // no response
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x46, 0x02, 0x01, 0x05}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x42, 0x42, 0x01, 0x05, 0x20, 0x60}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryWriteNumber18Telegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // number = 18 with two data octets: ignored, no response (a 4 bit mask would read 2 and write)
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, 0x42, 0x92, 0x01, 0x05, 0xCD, 0xEF}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}}, // no response
    // the memory is unchanged
    {TEL_RX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x46, 0x02, 0x01, 0x05}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x42, 0x42, 0x01, 0x05, 0x20, 0x60}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryWriteVerifyModeOkTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, 0x42, 0x82, 0x01, 0x05, 0xCD, 0xEF}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // successful write: response with the written data
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x42, 0x42, 0x01, 0x05, 0xCD, 0xEF}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryWriteVerifyModeFailedTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // address 0xFFF0 is not reachable
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x42, 0x81, 0xFF, 0xF0, 0xAA}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    // failed write: response with number 0
    {TEL_TX, 10, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x63, 0x42, 0x40, 0xFF, 0xF0}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciMemoryWriteVerifyModeInactiveFailedTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    {TEL_RX, 11, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x42, 0x81, 0xFF, 0xF0, 0xAA}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case memoryTestCase(const char* name, TestCaseSetup* setup, Telegram* sequence)
{
    return {name, MANUFACTURER, DEVICE, VERSION, 0, nullptr, setup, nullptr, nullptr, nullptr, sequence};
}

#if SBLIB_MAX_APDU_LENGTH == 15
static Test_Case testCaseMemoryReadNumber13 =
    memoryTestCase("testCaseMemoryReadNumber13", tc_setup, apciMemoryReadNumber0x0DTelegrams.data());
static Test_Case testCaseMemoryReadNumber14 =
    memoryTestCase("testCaseMemoryReadNumber14", tc_setup, apciMemoryReadNumber0x0ETelegrams.data());
static Test_Case testCaseMemoryReadNumber15 =
    memoryTestCase("testCaseMemoryReadNumber15", tc_setup, apciMemoryReadNumber0x0FTelegrams.data());
static Test_Case testCaseMemoryReadNumber16 =
    memoryTestCase("testCaseMemoryReadNumber16", tc_setup, apciMemoryReadNumber0x10Telegrams.data());
static Test_Case testCaseMemoryReadNumber17 =
    memoryTestCase("testCaseMemoryReadNumber17", tc_setup, apciMemoryReadNumber0x11Telegrams.data());
static Test_Case testCaseMemoryReadNumber63 =
    memoryTestCase("testCaseMemoryReadNumber63", tc_setup, apciMemoryReadNumber0x3FTelegrams.data());
#endif
static Test_Case testCaseMemoryWriteTooShort =
    memoryTestCase("testCaseMemoryWriteTooShort", tc_setup, apciMemoryWriteTooShortTelegrams);
static Test_Case testCaseMemoryWriteTooLong =
    memoryTestCase("testCaseMemoryWriteTooLong", tc_setup, apciMemoryWriteTooLongTelegrams);
static Test_Case testCaseMemoryWriteNumber18 =
    memoryTestCase("testCaseMemoryWriteNumber18", tc_setup, apciMemoryWriteNumber18Telegrams);
// A number that does not match the data octets is ignored also with Verify Mode (KNX 03_03_07 3.5.4, p. 113)
static Test_Case testCaseMemoryWriteTooShortVerifyMode =
    memoryTestCase("testCaseMemoryWriteTooShortVerifyMode", tc_setupVerifyMode, apciMemoryWriteTooShortTelegrams);
static Test_Case testCaseMemoryWriteTooLongVerifyMode =
    memoryTestCase("testCaseMemoryWriteTooLongVerifyMode", tc_setupVerifyMode, apciMemoryWriteTooLongTelegrams);
static Test_Case testCaseMemoryWriteNumber18VerifyMode =
    memoryTestCase("testCaseMemoryWriteNumber18VerifyMode", tc_setupVerifyMode, apciMemoryWriteNumber18Telegrams);
static Test_Case testCaseMemoryWriteVerifyModeOk =
    memoryTestCase("testCaseMemoryWriteVerifyModeOk", tc_setupVerifyMode, apciMemoryWriteVerifyModeOkTelegrams);
static Test_Case testCaseMemoryWriteVerifyModeFailed =
    memoryTestCase("testCaseMemoryWriteVerifyModeFailed", tc_setupVerifyMode, apciMemoryWriteVerifyModeFailedTelegrams);
static Test_Case testCaseMemoryWriteVerifyModeInactiveFailed =
    memoryTestCase("testCaseMemoryWriteVerifyModeInactiveFailed", tc_setup,
                   apciMemoryWriteVerifyModeInactiveFailedTelegrams);

// load state machine of the objects 1 to 5 (Table 94 of KNX 03_05_01 4.23.2.3.3), each transition on its own connection
static Telegrams apciSystemBLoadStateTelegrams = telegrams(
    telLoadStateSequence(1),
    telLoadStateSequence(2),
    telLoadStateSequence(3),
    telLoadStateSequence(4),
    telLoadStateSequence(5),
    tel(END, 0, 0, 0, nullptr, {0}));

// element count checks (PID_MCB_TABLE of the object 4 has 3 elements of 8 octets, PID_PROGRAM_VERSION 1 of 5):
// element 0 holds the number of elements, requests beyond the last element and writing element 0 are rejected with a
// response without data
static Telegrams apciSystemBElementCountTelegrams = telegrams(
    telConnect(),
    tel(TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(0), 0xD5, 0x04, 0x1B, 0x30, 0x02}),
    telAckTx(0),
    tel(TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, tpciData(0), 0xD6, 0x04, 0x1B, 0x00, 0x02}),
    telAckRx(0),
    tel(TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(1), 0xD5, 0x04, 0x1B, 0x10, 0x00}),
    telAckTx(1),
    tel(TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(1), 0xD6, 0x04, 0x1B, 0x10, 0x00,
                              0x00, 0x03}),
    telAckRx(1),
    tel(TEL_RX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(2), 0xD7, 0x04, 0x1B, 0x10, 0x00,
        0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18}),
    telAckTx(2),
    tel(TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, tpciData(2), 0xD6, 0x04, 0x1B, 0x00, 0x00}),
    telAckRx(2),
    tel(TEL_RX, 22, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(3), 0xD7, 0x04, 0x0D, 0x20, 0x01,
        0x11, 0x12, 0x13, 0x14, 0x15, 0x21, 0x22, 0x23, 0x24, 0x25}),
    telAckTx(3),
    tel(TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, tpciData(3), 0xD6, 0x04, 0x0D, 0x00, 0x01}),
    telAckRx(3),
    tel(END, 0, 0, 0, nullptr, {0}));

// Unload clears the table reference of the object
static Telegrams telUnloadClearsReference(const int seq, const int obj, const int a0, const int a1)
{
    return telegrams(
        telValueRead(seq, obj, 0x07), telValueResponse4(seq, obj, 0x07, 0x00, 0x00, a0, a1),     telLoadEvent(seq + 1,
            obj, 0x04, 0x00),     telValueRead(seq + 2, obj, 0x07), telValueResponse4(seq + 2, obj, 0x07, 0x00, 0x00,
                0x00, 0x00));
}

static Telegrams apciSystemBUnloadTelegrams = telegrams(
    tel(TEL_RX, 7, 0, 0, setSystemBTableAddresses, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}),
    telUnloadClearsReference(0, 1, 0x34, 0x56),
    telUnloadClearsReference(3, 2, 0x34, 0x58),
    telUnloadClearsReference(6, 3, 0x35, 0x00),
    telUnloadClearsReference(9, 4, 0x36, 0x00),
    telUnloadClearsReference(12, 5, 0x37, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// allocation ascending from 0x3700, reallocation of object 4 keeps its base, an allocation that does not fit fails
static Telegrams apciSystemBAllocationTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x40, 0x00, 0x00, 0x02),
    telTableReference(2, 4, 0x37, 0x00), telMcbSize(3, 4, 0x00, 0x40),
    telStartLoading(4, 3), telAlloc(5, 3, 0x00, 0x20, 0x00, 0x00, 0x02),
    telTableReference(6, 3, 0x37, 0x40),
    telAlloc(7, 4, 0x00, 0x40, 0x00, 0x00, 0x02), telTableReference(8, 4, 0x37, 0x00),
    telStartLoading(9, 1),
    telAlloc(10, 1, ALLOCATION_TOO_LARGE_HIGH, ALLOCATION_TOO_LARGE_LOW, 0x00, 0x00, 0x03),
    telTableReference(11, 1, 0x00, 0x00), telLoadState(12, 1, 0x03), telTableMcbSize(13, 1, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// Reallocation of a segment that no longer fits at its base: KNX 03_05_03 3.5.1.2 allocates again at the original
// base or sets the base to 0, the segment is not moved behind the other segments. Object 4 (0x3700, 0x40 octets) is
// followed by object 3 (0x3740), so 0x50 octets fail: Error, reference 0, MCB size 0. Object 3 stays untouched.
static Telegrams apciSystemBReallocationTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x40, 0x00, 0x00, 0x02),
    telStartLoading(2, 3), telAlloc(3, 3, 0x00, 0x20, 0x00, 0x00, 0x02),
    telAlloc(4, 4, 0x00, 0x50, 0x00, 0x00, 0x03), telTableReference(5, 4, 0x00, 0x00),
    telLoadState(6, 4, 0x03), telMcbSize(7, 4, 0x00, 0x00),
    telTableReference(8, 3, 0x37, 0x40), telTableMcbSize(9, 3, 0x00, 0x20), telLoadState(10, 3, 0x02),
    tel(END, 0, 0, 0, nullptr, {0}));

// mode 1 fills the new segment with the fill byte from its base on (memory addresses 0x0510 and 0x051E are 0x3710 and 0x371E)
static Telegrams apciSystemBAllocationFillTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 2), telAlloc(1, 2, 0x00, 0x10, 0x00, 0x00, 0x02),
    telStartLoading(2, 3), telAlloc(3, 3, 0x00, 0x10, 0x01, 0xA5, 0x02),
    telTableReference(4, 3, 0x37, 0x10),
    telMemoryRead2(5, 0x05, 0x10, 0xA5, 0xA5), telMemoryRead2(6, 0x05, 0x1E, 0xA5, 0xA5),
    tel(END, 0, 0, 0, nullptr, {0}));

// unload clears the table reference and the MCB size, the next allocation uses the freed range
static Telegrams apciSystemBAllocationUnloadTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x40, 0x00, 0x00, 0x02),
    telLoadEvent(2, 4, 0x04, 0x00), telTableReference(3, 4, 0x00, 0x00), telMcbSize(4, 4, 0x00, 0x00),
    telStartLoading(5, 5), telAlloc(6, 5, 0x00, 0x20, 0x00, 0x00, 0x02),
    telTableReference(7, 5, 0x37, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// Load Completed stores the CRC16 of the segment in the MCB. The 8 octets 01 02 .. 08 at 0x3700 (memory address 0x0500)
// give 9795h: CRC-16/CCITT (polynomial 1021h, start value 1D0Fh, no reflection, no final XOR), see KNX 03_05_01 4.2.27.
// The CRC is 0 for a table without a segment.
static Telegrams apciSystemBCrcTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAlloc(1, 1, 0x00, 0x08, 0x00, 0x00, 0x02), telTableReference(2, 1, 0x37, 0x00),
    telMemoryWrite8(3, 0x05, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telMemoryRead8(4, 0x05, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08),
    telLoadEvent(5, 1, 0x02, 0x01), telTableMcbSizeCrc(6, 1, 0x00, 0x08, 0x97, 0x95),
    telStartLoading(7, 2), telLoadEvent(8, 2, 0x02, 0x01), telMcbSizeCrc(9, 2, 0x00, 0x00, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// the application runs if the objects 1 to 4 are loaded, the object 5 is not needed
static Telegrams apciSystemBApplicationRunningTelegrams = telegrams(
    telConnect(),
    telCheckApplicationRunning(0),
    telStartLoading(0, 1), telLoadEvent(1, 1, 0x02, 0x01),
    telStartLoading(2, 2), telLoadEvent(3, 2, 0x02, 0x01),
    telStartLoading(4, 4), telLoadEvent(5, 4, 0x02, 0x01),
    telCheckApplicationRunning(0),
    telStartLoading(6, 3), telLoadEvent(7, 3, 0x02, 0x01),
    telCheckApplicationRunning(1),
    telLoadEvent(8, 4, 0x04, 0x00),
    telCheckApplicationRunning(0),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseApciSystemBAllocation =
    makeSystemBTestCase("APCI_PROPERTY SYSTEM B allocation", apciSystemBAllocationTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseApciSystemBReallocation =
    makeSystemBTestCase("APCI_PROPERTY SYSTEM B reallocation does not move the segment",
                        apciSystemBReallocationTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseApciSystemBAllocationFill =
    makeSystemBTestCase("APCI_PROPERTY SYSTEM B allocation fill",
                        apciSystemBAllocationFillTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseApciSystemBAllocationUnload =
    makeSystemBTestCase("APCI_PROPERTY SYSTEM B allocation unload",
                        apciSystemBAllocationUnloadTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseApciSystemBApplicationRunning =
    makeSystemBTestCase("APCI_PROPERTY SYSTEM B application running",
                        apciSystemBApplicationRunningTelegrams.data(), tc_setup, nullptr);
static Test_Case testCaseApciSystemBCrc = {"APCI_PROPERTY SYSTEM B MCB CRC", MANUFACTURER, DEVICE, VERSION, 0, nullptr,
                                           tc_setupVerifyMode, nullptr, nullptr, nullptr,
                                           apciSystemBCrcTelegrams.data()};

static Test_Case testCaseApciSystemBObjectType =
{
    "APCI_PROPERTY SYSTEM B object types",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciSystemBObjectTypeTelegrams.data()
};

static Test_Case testCaseApciSystemBLoadState =
{
    "APCI_PROPERTY SYSTEM B load state machine",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciSystemBLoadStateTelegrams.data()
};

static Test_Case testCaseApciSystemBElementCount =
{
    "APCI_PROPERTY SYSTEM B element count",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciSystemBElementCountTelegrams.data()
};

static Test_Case testCaseApciSystemBUnload =
{
    "APCI_PROPERTY SYSTEM B unload",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciSystemBUnloadTelegrams.data()
};

static Test_Case testCaseApciSystemBTableReference =
{
    "APCI_PROPERTY SYSTEM B table reference",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciSystemBTableReferenceTelegrams.data()
};

static Test_Case testCaseApciSystemBApplication =
{
    "APCI_PROPERTY SYSTEM B application programs",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    NULL,
    NULL,
    NULL,
    apciSystemBApplicationTelegrams.data()
};

TEST_CASE("APCI processing", "[protocol][APCI]")
{
    BcuType bcuTypeToTest;
    // BCU 1 doesn't have properties so use special telegram sets
    testCaseApciPropertyDescriptionReadPdu.telegram = apciPropertyDescriptionReadTelegrams_BCU1;
    testCaseApciPropertyValueReadPdu.telegram = apciPropertyValueReadTelegrams_BCU1;
    testCaseApciPropertyValueWritePdu.telegram = apciPropertyValueWriteTelegrams_BCU1;
    testCaseApciAuthorizeRequestPdu.telegram = apciAuthorizeRequestTelegrams;
    SECTION("BCU 1") {
        bcuTypeToTest = BCU_1;
        executeTest(bcuTypeToTest, &testCaseApciAdcReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryWritePdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadConnectedPdu);
        executeTest(bcuTypeToTest, &testCaseApciBasicRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetConfirmedRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetUnsupportedEraseCodePdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetInvalidChannelPdu);
        executeTest(bcuTypeToTest, &testCaseApciAuthorizeRequestPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyDescriptionReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueWritePdu);
    }

    // all other BCUs have properties so use default telegram sets
    testCaseApciPropertyDescriptionReadPdu.telegram = apciPropertyDescriptionReadTelegrams;
    testCaseApciPropertyValueReadPdu.telegram = apciPropertyValueReadTelegrams;
    testCaseApciPropertyValueWritePdu.telegram = apciPropertyValueWriteTelegrams;
    SECTION("BCU 2") {
        bcuTypeToTest = BCU_2;
        executeTest(bcuTypeToTest, &testCaseApciAdcReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryWritePdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadConnectedPdu);
        executeTest(bcuTypeToTest, &testCaseApciBasicRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetConfirmedRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetUnsupportedEraseCodePdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetInvalidChannelPdu);
        executeTest(bcuTypeToTest, &testCaseApciAuthorizeRequestPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyDescriptionReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueWritePdu);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        bcuTypeToTest = BCU_0701;
        executeTest(bcuTypeToTest, &testCaseApciAdcReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryWritePdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadConnectedPdu);
        executeTest(bcuTypeToTest, &testCaseApciBasicRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetPdu);
        executeTest(bcuTypeToTest, &testCaseApciAuthorizeRequestPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyDescriptionReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueWritePdu);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        bcuTypeToTest = BCU_0705;
        executeTest(bcuTypeToTest, &testCaseApciAdcReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryWritePdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadConnectedPdu);
        executeTest(bcuTypeToTest, &testCaseApciBasicRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetPdu);
        executeTest(bcuTypeToTest, &testCaseApciAuthorizeRequestPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyDescriptionReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueWritePdu);
    }

    SECTION("BCU 0x07B0") {
        bcuTypeToTest = BCU_07B0;
        testCaseApciPropertyDescriptionReadPdu.telegram = apciPropertyDescriptionReadTelegrams_SystemB;
        testCaseApciPropertyValueReadPdu.telegram = apciPropertyValueReadTelegrams_SystemB;
        testCaseApciPropertyValueWritePdu.telegram = apciPropertyValueWriteTelegrams_SystemB;
        testCaseApciAuthorizeRequestPdu.telegram = apciAuthorizeRequestTelegrams_SystemB;
        executeTest(bcuTypeToTest, &testCaseApciAdcReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciMemoryWritePdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciDeviceDescriptorReadConnectedPdu);
        executeTest(bcuTypeToTest, &testCaseApciBasicRestartPdu);
        executeTest(bcuTypeToTest, &testCaseApciMasterResetPdu);
        executeTest(bcuTypeToTest, &testCaseApciAuthorizeRequestPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyDescriptionReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueReadPdu);
        executeTest(bcuTypeToTest, &testCaseApciPropertyValueWritePdu);
        executeTest(bcuTypeToTest, &testCaseApciSystemBObjectType);
        executeTest(bcuTypeToTest, &testCaseApciSystemBTableReference);
        executeTest(bcuTypeToTest, &testCaseApciSystemBApplication);
        executeTest(bcuTypeToTest, &testCaseApciSystemBLoadState);
        executeTest(bcuTypeToTest, &testCaseApciSystemBElementCount);
        executeTest(bcuTypeToTest, &testCaseApciSystemBUnload);
        executeTest(bcuTypeToTest, &testCaseApciSystemBAllocation);
        executeTest(bcuTypeToTest, &testCaseApciSystemBReallocation);
        executeTest(bcuTypeToTest, &testCaseApciSystemBAllocationFill);
        executeTest(bcuTypeToTest, &testCaseApciSystemBAllocationUnload);
        executeTest(bcuTypeToTest, &testCaseApciSystemBCrc);
        executeTest(bcuTypeToTest, &testCaseApciSystemBApplicationRunning);
    }
}


TEST_CASE("SYSTEM B CRC16 matches the KNX example", "[protocol][APCI]")
{
    // KNX 03_05_01 4.2.27: the ASCII string "123456789" has the CRC E5CCh
    const uint8_t example[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};

    CHECK(SystemBProperties::crc16(example, sizeof(example)) == 0xE5CC);
    CHECK(SystemBProperties::crc16(example, 0) == 0x1D0F);
}

TEST_CASE("APCI memory services handle invalid parameters", "[protocol][APCI][apci-memory]")
{
    BcuType bcuTypeToTest = BCU_1;
    SECTION("BCU 1") {
        bcuTypeToTest = BCU_1;
    }
    SECTION("BCU 2") {
        bcuTypeToTest = BCU_2;
    }
    SECTION("BCU 0x0701 (BIM112)") {
        bcuTypeToTest = BCU_0701;
    }
    SECTION("BCU 0x0705 (BIM112)") {
        bcuTypeToTest = BCU_0705;
    }

#if SBLIB_MAX_APDU_LENGTH == 15
    // with longer APDUs these numbers are valid, see test_prot_memory_lf.cpp
    executeTest(bcuTypeToTest, &testCaseMemoryReadNumber13);
    executeTest(bcuTypeToTest, &testCaseMemoryReadNumber14);
    executeTest(bcuTypeToTest, &testCaseMemoryReadNumber15);
    executeTest(bcuTypeToTest, &testCaseMemoryReadNumber16);
    executeTest(bcuTypeToTest, &testCaseMemoryReadNumber17);
    executeTest(bcuTypeToTest, &testCaseMemoryReadNumber63);
#endif
    executeTest(bcuTypeToTest, &testCaseMemoryWriteTooShort);
    executeTest(bcuTypeToTest, &testCaseMemoryWriteTooLong);
    executeTest(bcuTypeToTest, &testCaseMemoryWriteNumber18);
    if (bcuTypeToTest != BCU_1)
    {
        // Verify Mode is not available for BCU 1
        executeTest(bcuTypeToTest, &testCaseMemoryWriteVerifyModeOk);
        executeTest(bcuTypeToTest, &testCaseMemoryWriteVerifyModeFailed);
        executeTest(bcuTypeToTest, &testCaseMemoryWriteTooShortVerifyMode);
        executeTest(bcuTypeToTest, &testCaseMemoryWriteTooLongVerifyMode);
        executeTest(bcuTypeToTest, &testCaseMemoryWriteNumber18VerifyMode);
    }
    executeTest(bcuTypeToTest, &testCaseMemoryWriteVerifyModeInactiveFailed);
}



static Telegram apciPropertyValueInvalidParametersTelegrams[] =
{
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}},
    // PID_HARDWARE_TYPE (6 octets), valid write
    {TEL_RX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x43, 0xD7, 0x00, 0x4E, 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC2}},
    {TEL_TX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, 0x43, 0xD6, 0x00, 0x4E, 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC2}},
    // write start index 0: rejected, response without data
    {TEL_RX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x47, 0xD7, 0x00, 0x4E, 0x10, 0x00, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xC6}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x47, 0xD6, 0x00, 0x4E, 0x00, 0x00}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xC6}},
    // write start index 2 (only element 1 exists): rejected
    {TEL_RX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x4B, 0xD7, 0x00, 0x4E, 0x10, 0x02, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xCA}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x4B, 0xD6, 0x00, 0x4E, 0x00, 0x02}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xCA}},
    // write with only 3 data octets instead of 6: rejected
    {TEL_RX, 15, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x4F, 0xD7, 0x00, 0x4E, 0x10, 0x01, 0x11, 0x12, 0x13}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xCE}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x4F, 0xD6, 0x00, 0x4E, 0x00, 0x01}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xCE}},
    // the value is unchanged, PDT_GENERIC_06 is written and read without reversing the bytes
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x53, 0xD5, 0x00, 0x4E, 0x10, 0x01}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xD2}},
    {TEL_TX, 18, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, 0x53, 0xD6, 0x00, 0x4E, 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xD2}},
    // read start index 0: current number of elements
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x57, 0xD5, 0x00, 0x4E, 0x10, 0x00}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xD6}},
    {TEL_TX, 14, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, 0x57, 0xD6, 0x00, 0x4E, 0x10, 0x00, 0x00, 0x01}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xD6}},
    // read start index 2: response without data
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x5B, 0xD5, 0x00, 0x4E, 0x10, 0x02}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xDA}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x5B, 0xD6, 0x00, 0x4E, 0x00, 0x02}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xDA}},
    // read two elements starting at 1: response without data
    {TEL_RX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x5F, 0xD5, 0x00, 0x4E, 0x20, 0x01}},
    {TEL_TX,  7, 1, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, 0xDE}},
    {TEL_TX, 12, 0, 0, NULL, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x5F, 0xD6, 0x00, 0x4E, 0x00, 0x01}},
    {TEL_RX,  7, 0, 0, NULL, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0xDE}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCasePropertyValueInvalidParameters =
    memoryTestCase("testCasePropertyValueInvalidParameters", tc_setup, apciPropertyValueInvalidParametersTelegrams);

TEST_CASE("APCI property value services handle invalid parameters", "[protocol][APCI][apci-property]")
{
    BcuType bcuTypeToTest = BCU_2;
    SECTION("BCU 2") {
        bcuTypeToTest = BCU_2;
    }
    SECTION("BCU 0x0701 (BIM112)") {
        bcuTypeToTest = BCU_0701;
    }
    SECTION("BCU 0x0705 (BIM112)") {
        bcuTypeToTest = BCU_0705;
    }

    executeTest(bcuTypeToTest, &testCasePropertyValueInvalidParameters);
}

// The start_index has 12 bits, its bits 11..8 are the lower 4 bits of octet 10 (KNX 03_03_07 v02.01.01 3.4.4.1
// Figure 46 p. 63, 3.4.4.2 Figure 48). PID_HARDWARE_TYPE of the device object has one element, so the start indices
// 0x100 and 0x101 are behind it: the response has the number of elements 0, the start index of the request and no data
// (3.4.4.1 p. 63), and nothing is written.
static Telegram apciPropertyStartIndexAbove255Telegrams[] =
{
    // PID_HARDWARE_TYPE (6 octets), valid write
    {TEL_RX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x6B, 0x03, 0xD7, 0x00, 0x4E,
                                 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {TEL_TX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, 0x03, 0xD6, 0x00, 0x4E,
                                 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    // read start index 0x100 and 0x101: response without data
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, 0x03, 0xD5, 0x00, 0x4E, 0x11, 0x00}},
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x03, 0xD6, 0x00, 0x4E, 0x01, 0x00}},
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, 0x03, 0xD5, 0x00, 0x4E, 0x11, 0x01}},
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x03, 0xD6, 0x00, 0x4E, 0x01, 0x01}},
    // write start index 0x100 and 0x101: rejected, response without data
    {TEL_RX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x6B, 0x03, 0xD7, 0x00, 0x4E,
                                 0x11, 0x00, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16}},
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x03, 0xD6, 0x00, 0x4E, 0x01, 0x00}},
    {TEL_RX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x6B, 0x03, 0xD7, 0x00, 0x4E,
                                 0x11, 0x01, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26}},
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x03, 0xD6, 0x00, 0x4E, 0x01, 0x01}},
    // the value is unchanged
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, 0x03, 0xD5, 0x00, 0x4E, 0x10, 0x01}},
    {TEL_TX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, 0x03, 0xD6, 0x00, 0x4E,
                                 0x10, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCasePropertyStartIndexAbove255 =
        memoryTestCase("testCasePropertyStartIndexAbove255", tc_setup, apciPropertyStartIndexAbove255Telegrams);

TEST_CASE("APCI property value services with a start index above 255", "[protocol][APCI][apci-property]")
{
    BcuType bcuTypeToTest = BCU_2;
    SECTION("BCU 2")
    {
        bcuTypeToTest = BCU_2;
    }
    SECTION("BCU 0x0701 (BIM112)")
    {
        bcuTypeToTest = BCU_0701;
    }
    SECTION("BCU 0x0705 (BIM112)")
    {
        bcuTypeToTest = BCU_0705;
    }

    executeTest(bcuTypeToTest, &testCasePropertyStartIndexAbove255);
}

// The data link layer does not check the length field and the receive buffer is not cleared: the octets behind a
// short frame are left over from the telegram before. Each case first sends a frame of the minimum length of the
// service (answered), then the same service in a frame that ends after the APCI (ignored) and in a frame that is one
// octet short (ignored). In the latter the checksum is in place of the last octet of the PDU.

static Telegram apciMasterResetTooShortTelegrams[] =
{
    // 1. APCI_MASTER_RESET_PDU connectionless with the minimum length (KNX 03_03_07 3.4.2.2 Figure 40 p. 52),
    //    Erase Code 08h that no mask supports, Channel Number 0
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x63, 0x03, 0x81, 0x08, 0x00}},
    // 2. T_RESTART_UNSUPPORTED_ERASE_CODE with a Process Time of 0
    {TEL_TX, 11, 0, 0, nullptr,
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x03, 0xA1, T_RESTART_UNSUPPORTED_ERASE_CODE, 0x00, 0x00}},
    // 3. the frame ends after the APCI: no response, no restart
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x03, 0x81}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 4. the frame ends after the Erase Code, one octet short: no response, no restart
    {TEL_RX,  9, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x62, 0x03, 0x81, 0x08}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    checkRestart(RestartType::None),
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCaseMasterResetTooShort = {"APCI_MASTER_RESET_PDU too short", MANUFACTURER, DEVICE, VERSION, 0,
                                                NULL, tc_setup, NULL, NULL, NULL, apciMasterResetTooShortTelegrams};

static Telegram apciMemoryReadTooShortTelegrams[] =
{
    // 1. APCI_MEMORY_READ_PDU connectionless with the minimum length (KNX 03_03_07 3.5.3 Figure 74 p. 109),
    //    count = 2, address = (BCU1: 0x105, BIM112: 0x3F05)
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x63, 0x02, 0x02, 0x01, 0x05}},
    // 2. APCI_MEMORY_RESPONSE_PDU, value = DEVICE = 0x2060
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, 0x02, 0x42, 0x01, 0x05, 0x20, 0x60}},
    // 3. the frame ends after the APCI: no response
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x02, 0x02}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 4. the frame ends after the high byte of the address, one octet short: no response
    {TEL_RX,  9, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x62, 0x02, 0x02, 0x01}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCaseMemoryReadTooShort = {"APCI_MEMORY_READ_PDU too short", MANUFACTURER, DEVICE, VERSION, 0,
                                               NULL, tc_setup, NULL, NULL, NULL, apciMemoryReadTooShortTelegrams};

static Telegram apciPropertyValueReadTooShortTelegrams[] =
{
    // 1. APCI_PROPERTY_VALUE_READ_PDU connectionless with the minimum length (KNX 03_03_07 3.4.4.1 Figure 46 p. 63),
    //    objIdx = 0x00 (device), propId = 0x0C (PID_MANUFACTURER_ID), count = 1, start = 1
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x65, 0x03, 0xD5, 0x00, 0x0C, 0x10, 0x01}},
    // 2. APCI_PROPERTY_VALUE_RESPONSE_PDU (Manufacturer)
    {TEL_TX, 14, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, 0x03, 0xD6, 0x00, 0x0C, 0x10, 0x01,
                                 (MANUFACTURER >> 8), (MANUFACTURER & 0xFF)}},
    // 3. the frame ends after the APCI: no response
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x03, 0xD5}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 4. the frame ends before the low byte of the start index, one octet short: no response
    {TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x03, 0xD5, 0x00, 0x0C, 0x10}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCasePropertyValueReadTooShort = {"APCI_PROPERTY_VALUE_READ_PDU too short", MANUFACTURER, DEVICE,
                                                      VERSION, 0, NULL, tc_setup, NULL, NULL, NULL,
                                                      apciPropertyValueReadTooShortTelegrams};

static Telegram apciPropertyDescriptionReadTooShortTelegrams[] =
{
    // 1. APCI_PROPERTY_DESCRIPTION_READ_PDU connectionless with the minimum length (KNX 03_03_07 3.4.3.1 Figure 29
    //    p. 56), objIdx = 0x00 (device), propId = 0x0C (PID_MANUFACTURER_ID), index = 0x00
    {TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x03, 0xD8, 0x00, 0x0C, 0x00}},
    // 2. APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU
    {TEL_TX, 15, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, 0x03, 0xD9, 0x00, 0x0C, 0x00, 0x12, 0x00, 0x01,
                                 0x50}},
    // 3. the frame ends after the APCI: no response
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x03, 0xD8}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 4. the frame ends before the property index, one octet short: no response
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x63, 0x03, 0xD8, 0x00, 0x0C}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCasePropertyDescriptionReadTooShort = {"APCI_PROPERTY_DESCRIPTION_READ_PDU too short",
                                                            MANUFACTURER, DEVICE, VERSION, 0, NULL, tc_setup, NULL,
                                                            NULL, NULL, apciPropertyDescriptionReadTooShortTelegrams};

static Telegram apciAdcReadTooShortTelegrams[] =
{
    // 1. APCI_ADC_READ_PDU connectionless with the minimum length (KNX 03_03_07 3.5.2 Figure 72 p. 107)
    {TEL_RX,  9, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x62, 0x01, 0x80, 0x89}},
    // 2. APCI_ADC_RESPONSE_PDU
    {TEL_TX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x64, 0x01, 0xC0, 0x89, 0x00, 0x00}},
    // 3. the frame ends after the APCI, the Read_count would be its checksum: no response. With 3 octets the PDU
    //    is the shortest one, the frame of 8 octets is also the one that is one octet short.
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x01, 0x80}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCaseAdcReadTooShort = {"APCI_ADC_READ_PDU too short", MANUFACTURER, DEVICE, VERSION, 0, NULL,
                                            tc_setup, NULL, NULL, NULL, apciAdcReadTooShortTelegrams};

TEST_CASE("APCI services ignore a frame shorter than their PDU", "[protocol][APCI][apci-short]")
{
    BcuType bcuTypeToTest = BCU_1;
    SECTION("BCU 1") {
        bcuTypeToTest = BCU_1;
    }
    SECTION("BCU 2") {
        bcuTypeToTest = BCU_2;
    }
    SECTION("BCU 0x0701 (BIM112)") {
        bcuTypeToTest = BCU_0701;
    }
    SECTION("BCU 0x0705 (BIM112)") {
        bcuTypeToTest = BCU_0705;
    }
    SECTION("BCU 0x07B0") {
        bcuTypeToTest = BCU_07B0;
    }

    executeTest(bcuTypeToTest, &testCaseMasterResetTooShort);
    executeTest(bcuTypeToTest, &testCaseMemoryReadTooShort);
    if (bcuTypeToTest != BCU_1)
    {
        // BCU 1 has no properties
        executeTest(bcuTypeToTest, &testCasePropertyValueReadTooShort);
    }
    if ((bcuTypeToTest != BCU_1) && (bcuTypeToTest != BCU_07B0))
    {
        // BCU 1 has no properties, SYSTEM B has other access levels in the response
        executeTest(bcuTypeToTest, &testCasePropertyDescriptionReadTooShort);
    }
    executeTest(bcuTypeToTest, &testCaseAdcReadTooShort);
}

TEST_CASE("setApciCommand keeps the APCI when the additional data exceeds 6 bit", "[protocol][APCI][apci-additional-data]")
{
    // the additional data are the 6 lower bits of the second APCI octet, higher bits belong to the APCI
    // (KNX 03_03_07 v02.01.01: A_GroupValue_Response 3.1.2 Figure 6 p. 14 (6 bit or less), A_GroupValue_Write
    // 3.1.3 Figure 8 p. 17 (6 bit or less), A_ADC_Response 3.5.2 Figure 73 p. 107 (Channel_nr), A_Memory_Response
    // 3.5.3 Figure 75 p. 109 (number))
    uint8_t telegram[SBLIB_MAX_APDU_LENGTH + 16] = {0};
    initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
    const auto tpci = telegramTpciIndex(telegram);

    const ApciCommand command = GENERATE(APCI_GROUP_VALUE_WRITE_PDU, APCI_ADC_RESPONSE_PDU, APCI_MEMORY_RESPONSE_PDU);
    const uint8_t additionalData = GENERATE(0x00, 0x3F, 0x40, 0x80, 0xC1, 0xFF);

    setApciCommand(telegram, command, additionalData);

    // for these commands apciCommand() contains the 6 data bits, so compare the command and the data separately
    CHECK((apciCommand(telegram) & ~APCI_ADDITIONAL_DATA_Msk) == (command & ~APCI_ADDITIONAL_DATA_Msk));
    CHECK((apciCommand(telegram) & APCI_ADDITIONAL_DATA_Msk) == (additionalData & APCI_ADDITIONAL_DATA_Msk));
    CHECK((telegram[tpci + 1] & APCI_ADDITIONAL_DATA_Msk) == (additionalData & APCI_ADDITIONAL_DATA_Msk));
    CHECK((telegram[tpci + 1] & ~APCI_ADDITIONAL_DATA_Msk) ==
          (static_cast<uint8_t>(command) & ~APCI_ADDITIONAL_DATA_Msk));
    CHECK((telegram[tpci] & 0x03) == (HIGH_BYTE(command) & 0x03));
}

TEST_CASE("apciCommand reads the APCI of a const frame", "[protocol][APCI]")
{
    // A_IndividualAddress_Read as T_Data_Broadcast-PDU from 0.0.1 (KNX 03_03_07 v02.01.01 3.2.3 Figure 10 p. 19)
    const uint8_t telegram[] = {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x01, 0x00};

    CHECK(apciCommand(telegram) == APCI_INDIVIDUAL_ADDRESS_READ_PDU);
}

TEST_CASE("apduPropertyStartIndex reads the 12 bit start index", "[protocol][APCI][apci-property]")
{
    // octet 10 holds nr_of_elem in bit 7..4 and bit 11..8 of start_index in bit 3..0, octet 11 bit 7..0 of
    // start_index (KNX 03_03_07 v02.01.01 3.4.4.1 Figure 46 p. 63); counted from the TPCI octet 6
    constexpr uint8_t ONE_ELEMENT = 1;
    constexpr uint8_t START_HIGH_BITS_SHIFT = 8; // bit 11..8 of start_index go into bit 3..0 of octet 10

    // 0x0FFF is the largest start index of 12 bits
    const uint16_t startIndex = GENERATE(0x0000, 0x0001, 0x00FF, 0x0100, 0x0101, 0x0A5A, 0x0FFF);
    std::array<uint8_t, PROPERTY_VALUE_OFFSET> apdu{};
    const auto elementsAndStartHigh = (ONE_ELEMENT << PROPERTY_NR_OF_ELEM_Pos) | (startIndex >> START_HIGH_BITS_SHIFT);
    apdu[PROPERTY_NR_OF_ELEM_OFFSET] = static_cast<uint8_t>(elementsAndStartHigh);
    apdu[PROPERTY_START_INDEX_LOW_OFFSET] = static_cast<uint8_t>(startIndex);

    CHECK(apduPropertyStartIndex(apdu.data()) == startIndex);
}
