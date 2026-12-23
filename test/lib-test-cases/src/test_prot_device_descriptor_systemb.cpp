/*
 * Protocol tests of A_DeviceDescriptor_Read (KNX 03_03_07 3.4.2.1 Figures 36 and 38) at SYSTEM B (mask version 07B0h).
 * 06 Profiles 4.3 (p. 42) makes the Device Descriptor Service mandatory for System B connection-oriented (row 1) and
 * connectionless (row 2), with the Device Descriptor Type 0 (row 3), the mask version (03_05_01 4.1).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // KNX 03_03_07 Table 1 (p. 9): the APCI of A_DeviceDescriptor_Read is 1100b and of the response 1101b, the 6 bit
    // type follows. The TPCI octet holds the upper 2 bits of the APCI (03_03_04 Figure 2), the next octet the lower
    // 2 bits and the type 0.
    constexpr uint8_t DEVICE_DESCRIPTOR_APCI_HIGH = 0x03;
    constexpr uint8_t DEVICE_DESCRIPTOR_READ_TYPE_0 = 0x00;
    constexpr uint8_t DEVICE_DESCRIPTOR_RESPONSE_TYPE_0 = 0x40;
    constexpr uint8_t MASK_VERSION_HIGH = 0x07; //!< 07B0h, System B (03_05_01 4.1)
    constexpr uint8_t MASK_VERSION_LOW = 0xB0;

    /// TPCI of T_Data_Individual (KNX 03_03_04 Figure 3): the connectionless data of a point-to-point exchange
    constexpr uint8_t TPCI_DATA_INDIVIDUAL = 0x00;

    /** A_DeviceDescriptor_Read of the type 0 from 10.0.1 with the TPCI octet @p tpci (and the APCI bits) */
    Telegram descriptorRead(const int tpci)
    {
        return tel(TEL_RX, 8, 0, 0, nullptr,
                   {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpci, DEVICE_DESCRIPTOR_READ_TYPE_0});
    }

    /** A_DeviceDescriptor_Response of the type 0 with the mask version to 10.0.1 */
    Telegram descriptorResponse(const int tpci)
    {
        return tel(TEL_TX, 10, 0, 0, nullptr,
                   {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x63, tpci, DEVICE_DESCRIPTOR_RESPONSE_TYPE_0, MASK_VERSION_HIGH,
                    MASK_VERSION_LOW});
    }
} // namespace

// Row 2: without a connection the request is a T_Data_Individual, the response goes back the same way
static Telegrams connectionlessTelegrams = telegrams(
    descriptorRead(TPCI_DATA_INDIVIDUAL | DEVICE_DESCRIPTOR_APCI_HIGH),
    descriptorResponse(TPCI_DATA_INDIVIDUAL | DEVICE_DESCRIPTOR_APCI_HIGH),
    tel(END, 0, 0, 0, nullptr, {0}));

// Row 1: in a connection the request is a T_Data_Connected, acknowledged with T_ACK, the response too
static Telegrams connectedTelegrams = telegrams(
    telConnect(),
    descriptorRead(tpciData(0)), telAckTx(0), descriptorResponse(tpciData(0)), telAckRx(0),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseConnectionless = makeSystemBTestCase("SYSTEM B A_DeviceDescriptor_Read connectionless",
                                                              connectionlessTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseConnected = makeSystemBTestCase("SYSTEM B A_DeviceDescriptor_Read connection-oriented",
                                                         connectedTelegrams.data(), systemBSetup, nullptr);

// KNX 06 Profiles 4.3 row 2 (p. 42), 03_03_07 3.4.2.1
TEST_CASE("SYSTEM B A_DeviceDescriptor_Read connectionless", "[protocol][device-descriptor][systemB]")
{
    executeTest(BCU_07B0, &testCaseConnectionless);
}

// KNX 06 Profiles 4.3 row 1 (p. 42), 03_03_07 3.4.2.1
TEST_CASE("SYSTEM B A_DeviceDescriptor_Read connection-oriented", "[protocol][device-descriptor][systemB]")
{
    executeTest(BCU_07B0, &testCaseConnected);
}
