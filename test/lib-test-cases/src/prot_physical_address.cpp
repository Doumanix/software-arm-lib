/*
 *  prot_parameter.cpp - Test case for programming the parameters
 *
 *  Copyright (c) 2014 Martin Glueck <martin@mangari.org>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <protocol.h>

#include <catch.hpp> // If possible, include catch.hpp as last header


#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

typedef struct
{
    unsigned char  state;
    bool           connected;
    unsigned short ownAddress;
} ProtocolTestState;

static ProtocolTestState protoState[2];

#define VaS(s) ((ProtocolTestState *) (s))

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(0x11C9); // set own address to 1.1.102
    bcuUnderTest->userRam->status() ^= BCU_STATUS_PARITY | BCU_STATUS_PROGRAMMING_MODE; // set the programming mode
    telegramPreparation(bcuUnderTest, tel, telCount);
}

static void tc_setupWithSerialNumber(Telegram* tel, uint16_t telCount)
{
   tc_setup(tel, telCount);
   UserEepromBCU2* eeprom = (UserEepromBCU2*)(bcuUnderTest->userEeprom);
   const uint8_t serialNumber[] = {0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98};
   eeprom->setSerial(serialNumber, sizeof(serialNumber));
}

/** Counts the flushes of the user memory, BcuDefault::flushUserMemory notifies each of them */
class FlushCounter final : public UsrCallback
{
public:
    void Notify(const UsrCallbackType type) override
    {
        if (type == UsrCallbackType::flash)
        {
            flashes++;
        }
    }

    int flashes = 0;
};

static FlushCounter flushCounter;
static int flashesAfterAddressChange = -1;   //!< flushes until the step of the last address change
static bool modifiedAfterAddressChange = true; //!< user EEPROM modified in the step of the last address change

static void tc_setupWithSerialNumberAndCounter(Telegram* tel, uint16_t telCount)
{
    tc_setupWithSerialNumber(tel, telCount);
    flushCounter.flashes = 0;
    bcuUnderTest->setUsrCallback(&flushCounter); // the counter outlives the BCU
}

static void connect(void * state, [[maybe_unused]] unsigned int param)
{
    VaS(state)->connected = true;
}

static void disconnect(void * state, [[maybe_unused]] unsigned int param)
{
    VaS(state)->connected = false;
}

static void phy_addr_changed(void * state, [[maybe_unused]] unsigned int param)
{
    VaS(state)->ownAddress = bcuUnderTest->userEeprom->physicalAddress();
    flashesAfterAddressChange = flushCounter.flashes;
    modifiedAfterAddressChange = bcuUnderTest->userEeprom->isModified();
}

static void clearProgMode(void * state, [[maybe_unused]] unsigned int param)
{
    if (bcuUnderTest->userRam->status() & BCU_STATUS_PROGRAMMING_MODE)
    {
        bcuUnderTest->userRam->status()   ^= BCU_STATUS_PARITY | BCU_STATUS_PROGRAMMING_MODE; // clear the programming mode
        VaS(state)->state = bcuUnderTest->userRam->status();
    }
}

static Telegram testCaseTelegrams[] =
{
        //Step     type   len var. StepFunction        bytes[23];
        //  1.  0.0.1 -> 0.0.0 APCI_INDIVIDUAL_ADDRESS_READ_PDU broadcast
        {TEL_RX,  8, 0, 1, NULL, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x01, 0x00}},
        //  2.  own 1.1.102 -> 0.0.0 APCI_INDIVIDUAL_ADDRESS_RESPONSE_PDU
        {TEL_TX,  8, 0, 0, NULL, {0xB0, 0x11, 0xC9, 0x00, 0x00, 0xE1, 0x01, 0x40}},
        //  3.  other responding
        {TEL_RX,  7, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x60, 0x80}},
        //  4.
        {TEL_RX,  8, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x61, 0x43, 0x00}},
        //  5.
        {TEL_RX,  7, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x60, 0x81}},
        //  6.  0.0.1 -> 0.0.0 APCI_INDIVIDUAL_ADDRESS_WRITE_PDU  1.1.12
        {TEL_RX, 10, 0, 0, phy_addr_changed, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE3, 0x00, 0xC0, 0x11, 0x12}},
        //  7.
        {TEL_RX,  8, 0, 1, NULL, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x01, 0x00}},
        //  8.
        {TEL_TX,  8, 0, 0, NULL, {0xB0, 0x11, 0x12, 0x00, 0x00, 0xE1, 0x01, 0x40}},
        //  9.  T_CONNECT 0.0.1 -> 1.1.12
        {TEL_RX,  7, 0, 0, connect, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x60, 0x80}},
        // 10.
        {TEL_RX,  8, 0, 2, NULL, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x61, 0x43, 0x00}},
        // 11.  1.1.12 -> 0.0.1 T_ACK
        {TEL_TX,  7, 1, 0, NULL, {0xB0, 0x11, 0x12, 0x00, 0x01, 0x60, 0xC2}},
        // 12.
        {TEL_TX, 10, 0, 0, NULL, {0xB0, 0x11, 0x12, 0x00, 0x01, 0x63, 0x43, 0x40, dummyMaskVersionHigh, dummyMaskVersionLow}},
        // 13.
        {TEL_RX,  7, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x60, 0xC2}},
        // 14.
        {TEL_RX,  8, 0, 0, clearProgMode, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x61, 0x47, 0x80}},
        // 15.
        {TEL_RX,  7, 0, 0, disconnect, {0xB0, 0x00, 0x01, 0x11, 0x12, 0x60, 0x81}},
        // 16.
        {TEL_RX,  8, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x01, 0x00}},
        // 17.
        {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciIndividualAddressSerialNumberWriteTelegrams[] =
{
    // 1. APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU
    //      from sourceAddr=10.0.1 to destAddr=0.0.0
    //      SerialNumber C8 AC 02 4C 4F 98
    //      new phys. address 15.15.255
    {TEL_RX, 20 , 0, 0, phy_addr_changed, {0xB0, 0xA0, 0x01, 0x00, 0x00, 0xED, 0x03, 0xDE, 0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}},
    // 2. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    {END, 0, 0, 0, nullptr, {0}}

    //{TEL_RX, 20 , 0, 0, NULL, {0xB0, 0x31, 0xE7, 0x00, 0x00, 0xED, 0x03, 0xDE, 0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}},
};

static int flashesAfterForeignSerialNumber = -1; //!< flushes until the step of the telegram with a foreign serial number

static void foreignSerialNumberReceived([[maybe_unused]] void * state, [[maybe_unused]] unsigned int param)
{
    flashesAfterForeignSerialNumber = flushCounter.flashes;
}

static Telegram apciIndividualAddressForeignSerialNumberWriteTelegrams[] =
{
    // 1. APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU
    //      from sourceAddr=10.0.1 to destAddr=0.0.0
    //      SerialNumber C8 AC 02 4C 4F 99, not the own serial number C8 AC 02 4C 4F 98
    //      new phys. address 15.15.255
    //      Only the device with this serial number takes the address (KNX 03_05_02 2.5, KNX 03_03_07 3.2.5),
    //      the own address stays 1.1.102
    {TEL_RX, 20 , 0, 0, foreignSerialNumberReceived, {0xB0, 0xA0, 0x01, 0x00, 0x00, 0xED, 0x03, 0xDE, 0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x99, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}},
    // 2. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

/** Sets the own address back to 1.1.102, so a change by octets left over in the receive buffer shows */
static void restoreAddress(void * state, [[maybe_unused]] unsigned int param)
{
    bcuUnderTest->setOwnAddress(0x11C9);
    VaS(state)->ownAddress = bcuUnderTest->userEeprom->physicalAddress();
}

/** Sets the expected own address to param, the next state check compares it with the address of the device */
static void expectAddress(void * state, unsigned int param)
{
    VaS(state)->ownAddress = static_cast<unsigned short>(param);
}

static Telegram apciIndividualAddressWriteTooShortTelegrams[] =
{
    // 1. APCI_INDIVIDUAL_ADDRESS_WRITE_PDU with the minimum length (KNX 03_03_07 3.2.2 Figure 9 p. 18), 1.1.12
    {TEL_RX, 10, 0, 0, phy_addr_changed, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE3, 0x00, 0xC0, 0x11, 0x12}},
    // 2. no response, the own address is set back to 1.1.102
    {CHECK_TX_BUFFER, 0, 0, 0, restoreAddress, {}},
    // 3. the frame ends after the APCI, octet 9 is left over from step 1: ignored, the address stays 1.1.102
    {TEL_RX,  8, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x00, 0xC0}},
    // 4. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 5. the frame is one octet short, its checksum 7Dh is in place of the low byte of the address: ignored,
    //    the address stays 1.1.102
    {TEL_RX,  9, 0, 0, NULL, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE2, 0x00, 0xC0, 0x11}},
    // 6. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciIndividualAddressSerialNumberWriteTooShortTelegrams[] =
{
    // 1. APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU with all 14 octets (KNX 03_03_07 3.2.5 Figure 14 p. 23),
    //    own serial number C8 AC 02 4C 4F 98, new phys. address 15.15.255, both stay in the receive buffer
    {TEL_RX, 20 , 0, 0, phy_addr_changed, {0xB0, 0xA0, 0x01, 0x00, 0x00, 0xED, 0x03, 0xDE,
                                           0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}},
    // 2. no response, the own address is set back to 1.1.102
    {CHECK_TX_BUFFER, 0, 0, 0, restoreAddress, {}},
    // 3. the frame ends after the APCI, from source 10.0.27 its checksum is C8h, the first octet of the serial
    //    number, the octets 9 to 15 are left over from step 1: ignored, the address stays 1.1.102
    {TEL_RX, 8 , 0, 0, NULL, {0xB0, 0xA0, 0x1B, 0x00, 0x00, 0xE1, 0x03, 0xDE}},
    // 4. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 5. the frame is one octet short, its checksum D9h is in place of the low byte of the new address: ignored,
    //    the address stays 1.1.102
    {TEL_RX, 15 , 0, 0, NULL, {0xB0, 0xA0, 0x01, 0x00, 0x00, 0xE8, 0x03, 0xDE,
                               0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0xFF}},
    // 6. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 7. the frame without the 4 reserved octets ends with the new address 15.15.254: accepted
    {TEL_RX, 16 , 0, 0xFFFE, expectAddress, {0xB0, 0xA0, 0x01, 0x00, 0x00, 0xE9, 0x03, 0xDE,
                                             0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0xFF, 0xFE}},
    // 8. Check for empty TX-Response
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciIndividualAddressSerialNumberReadTooShortTelegrams[] =
{
    // 1. APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU with the minimum length (KNX 03_03_07 3.2.4 Figure 12 p. 21),
    //    own serial number C8 AC 02 4C 4F 98, it stays in the receive buffer
    {TEL_RX, 14 , 0, 0, NULL, {0xB0, 0x31, 0xE7, 0x00, 0x00, 0xE7, 0x03, 0xDC, 0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98}},
    // 2. APCI_INDIVIDUALADDRESS_SERIALNUMBER_RESPONSE_PDU
    {TEL_TX, 18, 0, 0, NULL, {0xB0, 0x11, 0xC9, 0x00, 0x00, 0xEB, 0x03, 0xDD,
                              0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0x00, 0x00, 0x00, 0x00}},
    // 3. the frame ends after the APCI, from source 10.0.25 its checksum is C8h, the first octet of the serial
    //    number, the octets 9 to 13 are left over from step 1: no response
    {TEL_RX,  8, 0, 0, NULL, {0xB0, 0xA0, 0x19, 0x00, 0x00, 0xE1, 0x03, 0xDC}},
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    // 4. the frame is one octet short, from source 10.0.43 its checksum is 98h, the last octet of the serial
    //    number: no response
    {TEL_RX, 13, 0, 0, NULL, {0xB0, 0xA0, 0x2B, 0x00, 0x00, 0xE6, 0x03, 0xDC, 0xC8, 0xAC, 0x02, 0x4C, 0x4F}},
    {CHECK_TX_BUFFER, 0, 0, 0, NULL, {}},
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram apciIndividualAddressSerialNumberReadTelegrams[] =
{
    // 1. APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU
    //      from sourceAddr=10.0.1 to destAddr=0.0.0
    //      SerialNumber C8 AC 02 4C 4F 98
    {TEL_RX, 14 , 0, 0, NULL, {0xB0, 0x31, 0xE7, 0x00, 0x00, 0xE7, 0x03, 0xDC, 0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98}},
    // 2. APCI_INDIVIDUALADDRESS_SERIALNUMBER_RESPONSE_PDU
    //      from sourceAddr 1.1.102 to destAddr = 0.0.0
    //      SerialNumber C8 AC 02 4C 4F 98
    //      domain address 00 00
    //      last 2 reserved 00 00
    {TEL_TX, 18, 0, 0, NULL, {0xB0, 0x11, 0xC9, 0x00, 0x00, 0xEB, 0x03, 0xDD, 0xC8, 0xAC, 0x02, 0x4C, 0x4F, 0x98, 0x00, 0x00, 0x00, 0x00}},
    {END, 0, 0, 0, nullptr, {0}}
};

// Only a T_Data_Broadcast-PDU carries A_IndividualAddress_Write and _Read: destination 0000h, address type group, the
// transport control bits 7..2 of octet 6 000000b (KNX 03_03_04 v01.02.03 Figure 3 p. 6; KNX 03_03_07 v02.01.01 3.2.2
// and 3.2.3). Every other frame to 0000h is ignored: the own address stays, there is no response and no connection.
static Telegram apciIndividualAddressNoBroadcastTelegrams[] =
{
    // 1. A_IndividualAddress_Write 1.1.12 in a T_Data_Connected-PDU (bit 6 numbered, sequence number 0)
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE3, 0x40, 0xC0, 0x11, 0x12}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 2. A_IndividualAddress_Write 1.1.12 in a T_Data_Tag_Group-PDU (octet 6 04h, transport control bits 000001b,
    //    KNX 03_03_04 v01.02.03 Figure 3 p. 6)
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE3, 0x04, 0xC0, 0x11, 0x12}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 3. A_IndividualAddress_Write 1.1.12 with the control flag (bit 7), octet 6 80h is a T_Connect-PDU
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE3, 0x80, 0xC0, 0x11, 0x12}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 4. A_IndividualAddress_Read in a T_Data_Connected-PDU (bit 6 numbered, sequence number 0)
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x41, 0x00}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 5. A_IndividualAddress_Read with the control flag (bit 7), octet 6 81h is a T_Disconnect-PDU
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x81, 0x00}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 6. A_IndividualAddress_Write 1.1.12 with the address type individual (octet 5 bit 7), a T_Data_Individual-PDU
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0x63, 0x00, 0xC0, 0x11, 0x12}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 7. A_IndividualAddress_Read with the address type individual (octet 5 bit 7), a T_Data_Individual-PDU
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0x61, 0x01, 0x00}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 8. A_IndividualAddress_Read as T_Data_Broadcast-PDU is answered with the unchanged own address
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x01, 0x00}},
    {TEL_TX,  8, 0, 0, nullptr, {0xB0, 0x11, 0xC9, 0x00, 0x00, 0xE1, 0x01, 0x40}},
    {END, 0, 0, 0, nullptr, {0}}
};

// A_IndividualAddress_Write has 3 octets behind the TPCI octet, A_IndividualAddress_Read 1 (KNX 03_03_07 v02.01.01
// 3.2.2 Figure 9 p. 18, 3.2.3 Figure 10 p. 19); the length field counts the octets from octet 7 on (KNX 03_02_02
// v01.03.03 2.2.4.5).
// A shorter length field or a frame shorter than its length field is ignored: the own address stays, no response.
static Telegram apciIndividualAddressWrongLengthTelegrams[] =
{
    // 1. A_IndividualAddress_Write 1.1.12 with all octets, but the length field says 2
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE2, 0x00, 0xC0, 0x11, 0x12}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 2. A_IndividualAddress_Read with both APCI octets, but the length field says 0
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE0, 0x01, 0x00}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 3. A_IndividualAddress_Read with the length field 2, the frame ends one octet early
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE2, 0x01, 0x00}},
    {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
    // 4. A_IndividualAddress_Read with the length field 1 is answered with the unchanged own address
    {TEL_RX,  8, 0, 0, nullptr, {0xB0, 0x00, 0x01, 0x00, 0x00, 0xE1, 0x01, 0x00}},
    {TEL_TX,  8, 0, 0, nullptr, {0xB0, 0x11, 0xC9, 0x00, 0x00, 0xE1, 0x01, 0x40}},
    {END, 0, 0, 0, nullptr, {0}}
};

static void gatherProtocolState(ProtocolTestState * state, ProtocolTestState * refState)
{
    state->state      = bcuUnderTest->userRam->status();
    state->connected  = bcuUnderTest->directConnection();
    state->ownAddress = bcuUnderTest->userEeprom->physicalAddress();

    if(refState)
    {
        REQUIRE(state->state      == refState->state);
        REQUIRE(state->ownAddress == refState->ownAddress);
        REQUIRE(state->connected  == refState->connected);
    }
}

static Test_Case testCase =
{
    "APCI_INDIVIDUAL_ADDRESS_WRITE_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,
    NULL,
    tc_setup,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    testCaseTelegrams,
};

static Test_Case testCaseApciIndividualAddressSerialNumberWritePdu =
{
    "APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setupWithSerialNumberAndCounter,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressSerialNumberWriteTelegrams
};

static Test_Case testCaseApciIndividualAddressForeignSerialNumberWritePdu =
{
    "APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU with a foreign serial number",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setupWithSerialNumberAndCounter,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressForeignSerialNumberWriteTelegrams
};

static Test_Case testCaseApciIndividualAddressWriteTooShortPdu =
{
    "APCI_INDIVIDUAL_ADDRESS_WRITE_PDU too short",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setup,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressWriteTooShortTelegrams
};

static Test_Case testCaseApciIndividualAddressSerialNumberWriteTooShortPdu =
{
    "APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU too short",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setupWithSerialNumber,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressSerialNumberWriteTooShortTelegrams
};

static Test_Case testCaseApciIndividualAddressSerialNumberReadTooShortPdu =
{
    "APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU too short",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setupWithSerialNumber,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressSerialNumberReadTooShortTelegrams
};

static Test_Case testCaseApciIndividualAddressNoBroadcast =
{
    "APCI_INDIVIDUAL_ADDRESS_WRITE_PDU and _READ_PDU without T_Data_Broadcast",
    MANUFACTURER, DEVICE, VERSION,
    0,       // powerOnDelay
    nullptr, // eePromSetup
    tc_setup,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressNoBroadcastTelegrams
};

static Test_Case testCaseApciIndividualAddressWrongLength =
{
    "APCI_INDIVIDUAL_ADDRESS_WRITE_PDU and _READ_PDU with a wrong length",
    MANUFACTURER, DEVICE, VERSION,
    0,       // powerOnDelay
    nullptr, // eePromSetup
    tc_setup,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressWrongLengthTelegrams
};

static Test_Case testCaseApciIndividualAddressSerialNumberReadPdu =
{
    "APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU",
    MANUFACTURER, DEVICE, VERSION,
    0,    //powerOnDelay
    NULL, // eePromSetup
    tc_setupWithSerialNumber,
    (StateFunction *) gatherProtocolState,
    (TestCaseState *) &protoState[0],
    (TestCaseState *) &protoState[1],
    apciIndividualAddressSerialNumberReadTelegrams
};

TEST_CASE("Programming of the physical address", "[protocol][address]")
{
    SECTION("BCU 1") {
        executeTest(BCU_1, &testCase);
    }

    SECTION("BCU 2") {
        executeTest(BCU_2, &testCase);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        executeTest(BCU_0701, &testCase);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        executeTest(BCU_0705, &testCase);
    }

    SECTION("BCU 0x07B0") {
        executeTest(BCU_07B0, &testCase);
    }
}

TEST_CASE("Programming of the physical address with serial number", "[protocol][address]")
{
    // BCU 1 doesn't support programming via serial number

    Test_Case* tcWrite = &testCaseApciIndividualAddressSerialNumberWritePdu;
    Test_Case* tcRead = &testCaseApciIndividualAddressSerialNumberReadPdu;
    // The new address is persisted in the step of the telegram, by BcuDefault::flushUserMemory (bus paused, callback)
    const auto write = [tcWrite](const BcuType bcuType)
    {
        flashesAfterAddressChange = -1;
        executeTest(bcuType, tcWrite);
        CHECK(flashesAfterAddressChange == 1);
        CHECK_FALSE(modifiedAfterAddressChange);
    };
    SECTION("BCU 2") {
        write(BCU_2);
        executeTest(BCU_2, tcRead);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        write(BCU_0701);
        executeTest(BCU_0701, tcRead);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        write(BCU_0705);
        executeTest(BCU_0705, tcRead);
    }

    SECTION("BCU 0x07B0") {
        write(BCU_07B0);
        executeTest(BCU_07B0, tcRead);
    }
}

TEST_CASE("A foreign serial number does not change the physical address", "[protocol][address]")
{
    // BCU 1 doesn't support programming via serial number

    Test_Case* tcWrite = &testCaseApciIndividualAddressForeignSerialNumberWritePdu;
    // The address is unchanged (gatherProtocolState) and nothing is persisted
    const auto write = [tcWrite](const BcuType bcuType)
    {
        flashesAfterForeignSerialNumber = -1;
        executeTest(bcuType, tcWrite);
        CHECK(flashesAfterForeignSerialNumber == 0);
    };
    SECTION("BCU 2") {
        write(BCU_2);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        write(BCU_0701);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        write(BCU_0705);
    }

    SECTION("BCU 0x07B0") {
        write(BCU_07B0);
    }
}

TEST_CASE("A too short serial number address write is ignored", "[protocol][address]")
{
    // BCU 1 doesn't support programming via serial number

    // The address is checked in each step (gatherProtocolState)
    SECTION("BCU 2") {
        executeTest(BCU_2, &testCaseApciIndividualAddressSerialNumberWriteTooShortPdu);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        executeTest(BCU_0701, &testCaseApciIndividualAddressSerialNumberWriteTooShortPdu);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        executeTest(BCU_0705, &testCaseApciIndividualAddressSerialNumberWriteTooShortPdu);
    }

    SECTION("BCU 0x07B0") {
        executeTest(BCU_07B0, &testCaseApciIndividualAddressSerialNumberWriteTooShortPdu);
    }
}

TEST_CASE("A too short physical address write is ignored", "[protocol][address]")
{
    // The address is checked in each step (gatherProtocolState)
    SECTION("BCU 1") {
        executeTest(BCU_1, &testCaseApciIndividualAddressWriteTooShortPdu);
    }

    SECTION("BCU 2") {
        executeTest(BCU_2, &testCaseApciIndividualAddressWriteTooShortPdu);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        executeTest(BCU_0701, &testCaseApciIndividualAddressWriteTooShortPdu);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        executeTest(BCU_0705, &testCaseApciIndividualAddressWriteTooShortPdu);
    }

    SECTION("BCU 0x07B0") {
        executeTest(BCU_07B0, &testCaseApciIndividualAddressWriteTooShortPdu);
    }
}

TEST_CASE("A too short serial number address read is not answered", "[protocol][address]")
{
    // BCU 1 doesn't support the serial number

    SECTION("BCU 2") {
        executeTest(BCU_2, &testCaseApciIndividualAddressSerialNumberReadTooShortPdu);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        executeTest(BCU_0701, &testCaseApciIndividualAddressSerialNumberReadTooShortPdu);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        executeTest(BCU_0705, &testCaseApciIndividualAddressSerialNumberReadTooShortPdu);
    }

    SECTION("BCU 0x07B0") {
        executeTest(BCU_07B0, &testCaseApciIndividualAddressSerialNumberReadTooShortPdu);
    }
}

TEST_CASE("The physical address services are taken only from a T_Data_Broadcast", "[protocol][address]")
{
    // The address and the connection are checked in each step (gatherProtocolState)
    SECTION("BCU 1") {
        executeTest(BCU_1, &testCaseApciIndividualAddressNoBroadcast);
    }

    SECTION("BCU 2") {
        executeTest(BCU_2, &testCaseApciIndividualAddressNoBroadcast);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        executeTest(BCU_0701, &testCaseApciIndividualAddressNoBroadcast);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        executeTest(BCU_0705, &testCaseApciIndividualAddressNoBroadcast);
    }

    SECTION("BCU 0x07B0") {
        executeTest(BCU_07B0, &testCaseApciIndividualAddressNoBroadcast);
    }
}

TEST_CASE("The physical address services with a wrong length are ignored", "[protocol][address]")
{
    // The address is checked in each step (gatherProtocolState)
    SECTION("BCU 1") {
        executeTest(BCU_1, &testCaseApciIndividualAddressWrongLength);
    }

    SECTION("BCU 2") {
        executeTest(BCU_2, &testCaseApciIndividualAddressWrongLength);
    }

    SECTION("BCU 0x0701 (BIM112)") {
        executeTest(BCU_0701, &testCaseApciIndividualAddressWrongLength);
    }

    SECTION("BCU 0x0705 (BIM112)") {
        executeTest(BCU_0705, &testCaseApciIndividualAddressWrongLength);
    }

    SECTION("BCU 0x07B0") {
        executeTest(BCU_07B0, &testCaseApciIndividualAddressWrongLength);
    }
}
