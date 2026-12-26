/*
 *  protocol.cpp - protocol tests
 *
 *  Copyright (C) 2014-2015 Martin Glueck <martin@mangari.org>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "protocol.h"
#include <bus_irq_probe.h>
#include <sblib/main.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/internal/iap.h>
#include <sblib/eib/bus_const.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/bits.h>

///\todo Check why catch.hpp must stay in protocol.h. More details in protocol.h
//#include <catch.hpp>

extern unsigned int wfiSystemTimeInc;

// A line of the failure messages holds up to three characters for each telegram octet, the octet numbers four
constexpr size_t TextBufferSize = TelegramBufferSize * 4 + 1;
constexpr size_t MessageBufferSize = TelegramBufferSize * 16 + 256;

const uint8_t dummyMaskVersionHigh = 0xDE;
const uint8_t dummyMaskVersionLow = 0xAD;
uint16_t bcuEepromStartAddress;

BcuDefault* bcuUnderTest = nullptr;

uint16_t getTotalStepCount(Test_Case* tc)
{
    unsigned int totalStepCount = 0;
    Telegram* tel = tc->telegram;
    while (tel->type != END)
    {
        totalStepCount++;
        tel++;
    }
    totalStepCount++;
    return totalStepCount;
}

void telegramPreparation(BcuDefault* testBcu, Telegram* tel, uint16_t telCount)
{
    const uint16_t bcu1MemoryOffset = 0x100;

    uint8_t maskVersionHigh = testBcu->getMaskVersion() >> 8;
    uint8_t maskVersionLow = testBcu->getMaskVersion() & 0xff;

    ///\todo very dirty hack to modify test telegrams
    // dirty hack to set expected mask version and memory addresses in telegrams
    for (uint16_t i = 0; i < telCount; i++, tel++)
    {
        if (tel->length < 10)
        {
            continue;
        }

        if ((tel->bytes[0] & 0x80) == 0)
        {
            // extended frame, octet 6 is the length and the TPCI and APCI start at octet 7
            continue;
        }

        if ((tel->type == TEL_TX) &&
            ((tel->bytes[6] & 0x03) == 0x03) &&
            (tel->bytes[7] == 0x40))
        {
            // mask version APCI_DEVICEDESCRIPTOR_RESPONSE_PDU
            // {0xB0, 0x11, 0x7E, 0x00, 0x01, 0x63, 0x43, 0x40, bcuMaskVersionHigh, bcuMaskVersionLow}
            tel->bytes[8] = maskVersionHigh;
            tel->bytes[9] = maskVersionLow;
            continue;
        }

        // check for APCI_MEMORY_READ_PDU, APCI_MEMORY_RESPONSE_PDU, APCI_MEMORY_WRITE_PDU
        uint16_t shortApci = makeWord(tel->bytes[6], tel->bytes[7]);
        shortApci &= 0x3c0;  // only bits 0 and 1 of bytes[6] and bits 6 and 7 of bytes[7], the rest is the 6 bit number

        bool isMemoryRead = (tel->type == TEL_RX) && (shortApci == 0x200);
        bool isMemoryWrite = (tel->type == TEL_RX) && (shortApci == 0x280);
        bool isMemoryRespone = (tel->type == TEL_TX) && (shortApci == 0x240);

        if ((isMemoryRead) || (isMemoryWrite) || (isMemoryRespone))  // memory operation
        {
            if (testBcu->getMaskVersion() == 0x12)
            {
                // no need to change memory addresses for BCU1
                continue;
            }

            uint16_t memAddress = makeWord(tel->bytes[8], tel->bytes[9]);
            if (memAddress < bcu1MemoryOffset)
            {
                // is in userRam
                continue;
            }

            memAddress -= bcu1MemoryOffset; // all memory addresses are for BCU1 so "normalize" them
            memAddress += testBcu->userEeprom->startAddr(); // move by current Eeprom start

            tel->bytes[8] = memAddress >> 8;
            tel->bytes[9] = memAddress & 0xff;
        }
    }
}

static void _handleBusSendingInterrupt(BcuDefault* currentBcu)
{
     if (currentBcu->bus->state == Bus::SEND_START_BIT)
     {
        _LPC_TMR16B1.TC += 10;
        currentBcu->bus->state = Bus::SEND_END_OF_TX;
        busTimerInterrupt(*currentBcu->bus);
        if (currentBcu->bus->state == Bus::SEND_WAIT_FOR_RX_ACK_WINDOW)  // device request an ACK -> so inject one
        {
            currentBcu->bus->telegram[0]  = currentBcu->bus->currentByte = SB_BUS_ACK;
            currentBcu->bus->telegramLen  = 1; // why tel->length? we just simulate the 0xCC?
            currentBcu->bus->state        = Bus::RECV_WAIT_FOR_STARTBIT_OR_TELEND;
            currentBcu->bus->nextByteIndex = 1;
            currentBcu->bus->parity        = 1;
            _LPC_TMR16B1.IR  = 0;
            busTimerInterrupt(*currentBcu->bus);
            currentBcu->bus->telegramLen = 0;
            LPC_TMR16B1->IR = 0x00;
        }
    }

    REQUIRE(((currentBcu->bus->state == Bus::IDLE) || (currentBcu->bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)));
}

static void addChecksum(unsigned char * telegram, unsigned int telLength)
{
    unsigned char checksum = 0xff;
    for (unsigned short i = 0; i < (telLength-1); i++)
    {
        checksum ^= telegram[i];
    }
    telegram[telLength-1] = checksum;
}

static void _handleRx(BcuDefault* currentBcu, [[maybe_unused]] Test_Case * tc, Telegram * tel, [[maybe_unused]] unsigned int testStep)
{
    REQUIRE(tel->length < TelegramBufferSize); // one more byte for the checksum

    // Frame plus checksum in a buffer of its own, the test data stay unchanged
    unsigned char frame[TelegramBufferSize];
    unsigned int frameLength = tel->length + 1; // add one byte for checksum
    memcpy(frame, tel->bytes, tel->length);
    addChecksum(frame, frameLength);
    memcpy(currentBcu->bus->telegram, frame, frameLength);
    currentBcu->bus->telegramLen = frameLength;
    currentBcu->processTelegram(currentBcu->bus->telegram, currentBcu->bus->telegramLen);
    REQUIRE(currentBcu->bus->telegramLen == 0);
}

static void _checkSendTelegram(BcuDefault* currentBcu, Test_Case * tc, Telegram * tel, unsigned int testStep)
{
    REQUIRE(currentBcu->bus->sendCurTelegram != nullptr);

    int i;
    int mismatches = 0;
    int sendTelegramLen = telegramSize(currentBcu->bus->sendCurTelegram);
    char msg[MessageBufferSize];
    char numbers[TextBufferSize] = { 0 };
    char received[TextBufferSize] = { 0 };
    char expected[TextBufferSize] = { 0 };
    char temp[MessageBufferSize];

    snprintf(msg, sizeof(msg), "%s: Number of bytes in send telegram %d expected %d, sent %d", tc->name, testStep,
        tel->length, sendTelegramLen);
    INFO(msg);
    REQUIRE(tel->length == sendTelegramLen);
    REQUIRE(tel->length <= TelegramBufferSize);

    snprintf(msg, sizeof(msg), "%s: Send telegram %d mismatch at byte(s) ", tc->name, testStep);
    for (i = 0; i < tel->length; i++)
    {
        snprintf(temp, sizeof(temp), " %2d", i + 1);
        strcat(numbers, temp);
        snprintf(temp, sizeof(temp), " %02x", currentBcu->bus->sendCurTelegram[i]);
        strcat(received, temp);
        snprintf(temp, sizeof(temp), " %02x", tel->bytes[i]);
        strcat(expected, temp);
        if (tel->bytes[i] != currentBcu->bus->sendCurTelegram[i])
        {
            mismatches++;
            snprintf(temp, sizeof(temp), "%d, ", i + 1);
            strcat(msg, temp);
        }
    }
    msg[strlen(msg) - 2] = '\n'; // remove the last ', ' sequence
    snprintf(temp, sizeof(temp), "          %s\n expected: %s\n sent:     %s", numbers, expected, received);
    strcat(msg, temp);
    INFO(msg);
    REQUIRE(mismatches == 0);
}

static void _handleTx(BcuDefault* currentBcu, Test_Case * tc, Telegram * tel, unsigned int testStep)
{
    if (currentBcu->bus->state == Bus::WAIT_50BT_FOR_NEXT_RX_OR_PENDING_TX_OR_IDLE)
    {
        busTimerInterrupt(*currentBcu->bus);
    }

    /*
    ///\todo special handling of DeviceDescriptorResponse, we change expected maskVersion to maskVersion of current bcu
    // check for a APCI_DEVICEDESCRIPTOR_RESPONSE_PDU
    if ((tel->length == 10) && (tel->bytes[0] == 0xB0) && ((tel->bytes[6] & 0x03) == 0x03) && (tel->bytes[7] == 0x40))
    {
        // telegram seems to look like this
        // {0xB0, 0x11, 0x7E, 0x00, 0x01, 0x63, 0x43, 0x40, bcuMaskVersionHigh, bcuMaskVersionLow}}
        tel->bytes[8] = bcuMaskVersionHigh;
        tel->bytes[9] = bcuMaskVersionLow;
    }
    */
    _checkSendTelegram(currentBcu, tc, tel, testStep);

    _handleBusSendingInterrupt(currentBcu);

    REQUIRE(currentBcu->bus->sendCurTelegram == nullptr);
}

static void _handleCheckTx(BcuDefault* currentBcu, [[maybe_unused]] Test_Case * tc, Telegram * tel, [[maybe_unused]] unsigned int tn)
{
    unsigned int s = 0;
    if (currentBcu->bus->sendCurTelegram != nullptr) s++;
    INFO("Check if additional telegrams should be sent");
    REQUIRE(s == tel->variable);
}

static void _handleTime(BcuDefault* currentBcu, [[maybe_unused]] Test_Case * tc, Telegram * tel, [[maybe_unused]] unsigned int testStep)
{
	unsigned int s = 0;
    if (currentBcu->bus->sendCurTelegram != nullptr) s++;
    //INFO("Ensure that no outgoing telegram is in the queue");
    if (s)
    {
        int i;
        char msg[MessageBufferSize];
        char numbers[TextBufferSize] = { 0 };
        char received[TextBufferSize] = { 0 };
        char temp[MessageBufferSize];

        busTimerInterrupt(*currentBcu->bus);
        snprintf(msg, sizeof(msg), "Unexpected telegram\n");
        for (i = 0; i < currentBcu->bus->sendTelegramLen - 1; i++)
        {
            snprintf(temp, sizeof(temp), " %2d", i + 1);
            strcat(numbers, temp);
            snprintf(temp, sizeof(temp), " %02x", currentBcu->bus->sendCurTelegram[i]);
            strcat(received, temp);
        }
        snprintf(temp, sizeof(temp), "          %s\n sent:     %s", numbers, received);
        strcat(msg, temp);
        FAIL(msg);
    }
    setMillis(millis() + tel->length);
}

static unsigned int _handleBreak ([[maybe_unused]] Test_Case * tc, Telegram * tel, unsigned int testStep)
{
    if (tel->variable)
        return testStep;
    return testStep - 1;
}

static void _loop(BcuDefault* currentBcu, const int loopCount)
{
    for (int i = 0; i < loopCount; i++)
    {
        currentBcu->loop();
    }
}

static void _handleLoop (BcuDefault* currentBcu, [[maybe_unused]] Test_Case * tc, Telegram * tel, [[maybe_unused]] unsigned int testStep)
{
    _loop(currentBcu, tel->loopCount);
}

static void checkBcuInitialisation(BcuDefault* currentBcu, Test_Case* tc)
{
    REQUIRE(currentBcu->state == TLayer4::CLOSED);
    REQUIRE(currentBcu->bus->state == Bus::INIT);
    REQUIRE(tc->manufacturer == makeWord(currentBcu->userEeprom->manufacturerH(), currentBcu->userEeprom->manufacturerL()));
    REQUIRE(tc->deviceType == makeWord(currentBcu->userEeprom->deviceTypeH(), currentBcu->userEeprom->deviceTypeL()));
    REQUIRE(tc->version == currentBcu->userEeprom->version());
}

static void checkBcuEepromSettings(BcuDefault* currentBcu, [[maybe_unused]] Test_Case * tc)
{
    switch (currentBcu->getMaskVersion())
    {
        case 0x12:
            REQUIRE(currentBcu->userEeprom->startAddr() == 0x100);
            REQUIRE(currentBcu->userEeprom->endAddr() == 0x1ff);
            REQUIRE(currentBcu->userEeprom->size() == 256);
            break;

        case 0x20:
            REQUIRE(currentBcu->userEeprom->startAddr() == 0x100);
            REQUIRE(currentBcu->userEeprom->endAddr() == 0x4ff);
            REQUIRE(currentBcu->userEeprom->size() == 1024);
            break;

        case 0x701:
        case 0x705:
            REQUIRE(currentBcu->userEeprom->startAddr() == 0x3f00);
            REQUIRE(currentBcu->userEeprom->endAddr() == 0x4aff);
            REQUIRE(currentBcu->userEeprom->size() == 3072);
            break;

        case 0x7B0:
            REQUIRE(currentBcu->userEeprom->startAddr() == 0x3300);
            REQUIRE(currentBcu->userEeprom->endAddr() ==
                    UserEepromSYSTEMB::USER_EEPROM_START + UserEepromSYSTEMB::USER_EEPROM_SIZE - 1);
            REQUIRE(currentBcu->userEeprom->size() == UserEepromSYSTEMB::USER_EEPROM_SIZE);
            break;

        default:
            FAIL("Can't test unknown BCU type.");
    }
}

void executeTestOnBcu(BcuDefault* currentBcu, Test_Case * tc)
{
    bcuUnderTest = currentBcu;
    char msg[1025];
    snprintf(msg, sizeof(msg)-1, "Running test on BCU mask 0x%04x", currentBcu->getMaskVersion());
    INFO(msg);

    Telegram * tel;
    unsigned int testStep = 1;
    void * refState  = tc->refState;
    void * stepState = tc->stepState;

    uint16_t totalStepCount = getTotalStepCount(tc);

    IAP_Init_Flash(0xFF);
    if(tc->eepromSetup) tc->eepromSetup();

    checkBcuEepromSettings(currentBcu, tc);
    memcpy(FLASH_BASE_ADDRESS + iapFlashSize() - FLASH_SECTOR_SIZE, currentBcu->userEeprom->mirror(), 0x100);
    currentBcu->begin(tc->manufacturer, tc->deviceType, tc->version);
    checkBcuInitialisation(currentBcu, tc);

    // move the ISR out of INIT state
    _LPC_TMR16B1.IR = 4;
    busTimerInterrupt(*currentBcu->bus);
    _LPC_TMR16B1.IR = 4;
    busTimerInterrupt(*currentBcu->bus);
    REQUIRE(currentBcu->bus->state == Bus::IDLE);

    setMillis(0);
    wfiSystemTimeInc = 1;
    setup();
    wfiSystemTimeInc = 0;
    if (tc->powerOnDelay)
    {
        REQUIRE(tc->powerOnDelay == millis());
    }

    if (tc->setup) tc->setup(tc->telegram, totalStepCount);
    if (tc->gatherState) tc->gatherState(refState, nullptr);
    tel = tc->telegram;
    while (tel->type != END)
    {
        // clear the "interrupts" to allow sending of a new telegram
        LPC_TMR16B1->IR = 0x00;
        currentBcu->userEeprom->userEepromModified = false;
        INFO("Step " << testStep << "/" << totalStepCount << " of test case " << tc->name);
        if (BREAK == tel->type)
                testStep = _handleBreak (tc, tel, testStep);
        else if (TEL_RX == tel->type)
                _handleRx(currentBcu, tc, tel, testStep);
        else if (TEL_TX == tel->type)
                _handleTx(currentBcu, tc, tel, testStep);
        else if (CHECK_TX_BUFFER == tel->type)
                _handleCheckTx(currentBcu, tc, tel, testStep);
        else if (TIMER_TICK == tel->type)
                _handleTime(currentBcu, tc, tel, testStep);
        else if (LOOP == tel->type)
                _handleLoop(currentBcu, tc, tel, testStep);

        if (tel->stepFunction) tel->stepFunction(refState, tel->variable);
        if (tc->gatherState) tc->gatherState(stepState, refState);

        // loopCount > 0 specifies to loop the bcu x times
        if ((tel->loopCount > 0) && (tel->type != LOOP) && (tel->type != BREAK))
        {
            _loop(currentBcu, tel->loopCount);
        }

        testStep++;
        tel++;
    }
}

void copyTelegram(Telegram* telCopy, const Telegram* telOriginal)
{
    telCopy->type = telOriginal->type;
    telCopy->length = telOriginal->length;
    telCopy->loopCount = telOriginal->loopCount;
    telCopy->variable = telOriginal->variable;
    telCopy->stepFunction = telOriginal->stepFunction;
    uint16_t byteCount = sizeof(telOriginal->bytes)/sizeof(telOriginal->bytes[0]);
    memcpy(&telCopy->bytes, &telOriginal->bytes, byteCount);
}

void copyAllTelegrams(Telegram* telCopy, const Telegram* telOriginal, uint16_t length)
{
    for (uint16_t i = 0; i < length; i++, telCopy++, telOriginal++)
    {
        copyTelegram(telCopy, telOriginal);
    }
}

// Runs a test case on a copy of its telegrams and restores the original telegrams when the run ends
struct TelegramCopyGuard
{
    explicit TelegramCopyGuard(Test_Case* testCase)
        : tc(testCase), telOriginal(testCase->telegram)
    {
        uint16_t totalStepCount = getTotalStepCount(tc);
        telCopy = new Telegram[totalStepCount];
        copyAllTelegrams(telCopy, telOriginal, totalStepCount);
        tc->telegram = telCopy;
    }

    ~TelegramCopyGuard()
    {
        tc->telegram = telOriginal;
        delete [] telCopy;
    }

    TelegramCopyGuard(const TelegramCopyGuard&) = delete;
    TelegramCopyGuard& operator=(const TelegramCopyGuard&) = delete;

    Test_Case* tc;
    Telegram* telOriginal;
    Telegram* telCopy;
};

void executeTest(BcuType testBcuType, Test_Case * tc)
{
    // The constructor of a BCU can read the flash, so it must not see the flash of the previous test case
    IAP_Init_Flash(0xFF);

    BcuDefault* bcuToTest = nullptr;
    switch (testBcuType)
    {
        case BCU_1:
            bcuToTest = new BCU1();
            break;

        case BCU_2:
            bcuToTest = new BCU2();
            break;

        case BCU_0701:
            bcuToTest = new MASK0701();
            break;

        case BCU_0705:
            bcuToTest = new MASK0705();
            break;

        case BCU_07B0:
            bcuToTest = new SYSTEMB();
            break;

        default:
            FAIL("unknown BCU type");
    }

    // A failed REQUIRE leaves by an exception, the guard still restores the original telegrams of the test case.
    // Without it the next run would copy the prepared copy of this run.
    {
        TelegramCopyGuard guard(tc);
        executeTestOnBcu(bcuToTest, tc);
    }
    delete bcuToTest;
}
