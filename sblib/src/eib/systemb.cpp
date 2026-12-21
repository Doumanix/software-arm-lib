/*
 *  systemb.cpp - EIB bus coupling unit.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>

// A_Key_Write-PDU: level (1 octet) and key (4 octets) behind the APCI (A_Key_Write service, KNX 03_03_07 3.5.8)
static constexpr int KEY_WRITE_PAYLOAD_LENGTH = 5;
// level FFh of the A_Key_Response-PDU: the key is not written (KNX 03_03_07 3.5.8)
static constexpr uint8_t KEY_RESPONSE_LEVEL_FAILED = 0xFF;

SYSTEMB::SYSTEMB() : SYSTEMB(new UserRamSYSTEMB(), new UserEepromSYSTEMB(), new ComObjectsSYSTEMB(this), new AddrTablesSYSTEMB(this), new PropertiesSYSTEMB(this))
{}

SYSTEMB::SYSTEMB(UserRamSYSTEMB* userRam, UserEepromSYSTEMB* userEeprom, ComObjectsSYSTEMB* comObjects, AddrTablesSYSTEMB* addrTables, PropertiesSYSTEMB* properties) :
    MASK0701(userRam, userEeprom, comObjects, addrTables, properties)
{}

bool SYSTEMB::applicationRunning() const
{
    if (!enabled)
    {
        return false;
    }

    // the load states are indexed by the interface object index, the application program 2 (object 5) is not part of
    // the load procedure "Load ap1"
    return (userRam->runState() == RUN_STATE_RUNNING) &&
           (userEeprom->loadState(OBJECT_IDX_ADDRESS_TABLE) == LS_LOADED) &&
           (userEeprom->loadState(OBJECT_IDX_ASSOCIATION_TABLE) == LS_LOADED) &&
           (userEeprom->loadState(OBJECT_IDX_GROUP_OBJECT_TABLE) == LS_LOADED) &&
           (userEeprom->loadState(OBJECT_IDX_APPLICATION_PROGRAM1) == LS_LOADED);
}

bool SYSTEMB::applicationLoaded() const
{
    return userEeprom->loadState(OBJECT_IDX_APPLICATION_PROGRAM1) == LS_LOADED;
}

void SYSTEMB::begin(const int manufacturer, const int deviceType, const int version,
                    const uint16_t readOnlyCommObjectTableAddress)
{
    MASK0701::begin(manufacturer, deviceType, version, readOnlyCommObjectTableAddress);
    valueReadInitPending = true;
}

void SYSTEMB::loop()
{
    if (valueReadInitPending && enabled)
    {
        // The start is the reset of the application. A group object table that is not loaded or not running is
        // not read, a later change to loaded does not trigger the reads without a reset.
        valueReadInitPending = false;
        if (applicationRunning())
        {
            static_cast<ComObjectsSYSTEMB*>(comObjects)->requestValueReadOnInit();
        }
    }
    MASK0701::loop();
}

bool SYSTEMB::processApci(const ApciCommand apciCmd, unsigned char* telegram, const TelegramLength telLength,
                          uint8_t* sendBuffer)
{
    if (apciCmd != APCI_KEY_WRITE_PDU)
    {
        return MASK0701::processApci(apciCmd, telegram, telLength, sendBuffer);
    }

    // telLength includes the checksum
    const int payloadLength = telLength - (telegramTpciIndex(telegram) + 2) - 1;
    if (payloadLength != KEY_WRITE_PAYLOAD_LENGTH)
    {
        return false;
    }

    const uint8_t level = telegram[telegramTpciIndex(telegram) + 2];
    telegramSetApduLength(sendBuffer, 2);
    setApciCommand(sendBuffer, APCI_KEY_RESPONSE, 0);
    if (level < ACCESS_LEVEL_COUNT)
    {
        sendBuffer[telegramTpciIndex(sendBuffer) + 2] = level;
    }
    else
    {
        sendBuffer[telegramTpciIndex(sendBuffer) + 2] = KEY_RESPONSE_LEVEL_FAILED;
    }
    return true;
}

RestartPDUErrorcode SYSTEMB::masterResetErase(const uint8_t eraseCode, const uint8_t channelNumber)
{
    switch (eraseCode)
    {
        case T_MASTERRESET_CONFIRMED_RESTART:
            pendingEraseCode = 0; // the last request counts
            return T_RESTART_NO_ERROR;

        case T_MASTERRESET_FACTORY_RESET:
        case T_MASTERRESET_FACTORY_WO_IA:
            if (channelNumber != 0)
            {
                return T_RESTART_INVALID_CHANNEL_NUMBER; // no application channels
            }
            pendingEraseCode = eraseCode;
            return T_RESTART_NO_ERROR;

        default:
            break;
    }
    return T_RESTART_UNSUPPORTED_ERASE_CODE;
}

void SYSTEMB::resetToDefaultState()
{
    UserEepromSYSTEMB* eeprom = static_cast<UserEepromSYSTEMB*>(userEeprom);

    // No memory is allocated after the reset, so all memory of the allocation is unused and set to 00h: what the
    // tables 1 to 5 hold now, and what an Unload left (03_05_02 3.7.1.2.3.2.2). A write error is handled like the
    // errors of the writes below: the result is not evaluated, a failed user EEPROM is found when it is flushed
    // (BcuDefault::flushUserMemoryBeforeStop()).
    constexpr uint32_t ALLOCATION_SIZE = UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START;
    eeprom->fill(UserEepromSYSTEMB::ALLOCATION_START, ALLOCATION_SIZE, 0);

    // the load states are indexed by the interface object index, the table index is one less
    for (uint32_t objectIdx = OBJECT_IDX_ADDRESS_TABLE; objectIdx <= OBJECT_IDX_APPLICATION_PROGRAM2; objectIdx++)
    {
        eeprom->setTableAddr(objectIdx - 1, 0); // like an Unload, no memory is allocated
        eeprom->setAllocationSize(objectIdx - 1, 0);
        eeprom->clearMcb(objectIdx - 1); // all elements, also those the ETS wrote
        eeprom->setDefaultMcbAccess(objectIdx - 1); // the lowest access level for the tables 0 to 2
        eeprom->setLoadState(objectIdx, LS_UNLOADED);
        eeprom->setErrorCode(objectIdx - 1, 0);
    }
}

void SYSTEMB::userMemoryWriteFailed() const
{
    const PropertiesSYSTEMB* const systemBProperties = static_cast<PropertiesSYSTEMB*>(properties);
    // before BCU2 sets the load states from Loading to Error; only the objects 1 to 5 have an error code
    for (uint8_t objectIdx = 0; objectIdx < UserEepromBCU2::LOAD_STATE_COUNT; objectIdx++)
    {
        if (userEeprom->loadState(objectIdx) == LS_LOADING)
        {
            systemBProperties->setWriteFailedErrorCode(objectIdx);
        }
    }
    MASK0701::userMemoryWriteFailed();
}

void SYSTEMB::loadStateWriteFailed(const uint8_t objectIdx) const
{
    static_cast<PropertiesSYSTEMB*>(properties)->setWriteFailedErrorCode(objectIdx);
}

void SYSTEMB::softSystemReset()
{
    // the Master Reset is executed after the response was sent, before the user EEPROM is written to the flash
    if (pendingEraseCode != 0)
    {
        resetToDefaultState();
        if (pendingEraseCode == T_MASTERRESET_FACTORY_RESET)
        {
            setOwnAddress(PHY_ADDR_DEFAULT);
        }
    }
    pendingEraseCode = 0;
    BcuDefault::softSystemReset();
}
