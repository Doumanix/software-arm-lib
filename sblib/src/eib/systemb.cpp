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
// the A_Key_Write-PDU holds the level in front of the key
static constexpr uint32_t KEY_WRITE_LEVEL_INDEX = 0;
static constexpr uint32_t KEY_WRITE_LEVEL_LENGTH = 1;
static constexpr uint32_t BITS_PER_OCTET = 8;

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
    if (apciCmd == APCI_PROPERTY_VALUE_WRITE_PDU)
    {
        PropertiesSYSTEMB* const systemBProperties = static_cast<PropertiesSYSTEMB*>(properties);
        systemBProperties->setWriteRequest(telegram, telLength);
        const bool processed = MASK0701::processApci(apciCmd, telegram, telLength, sendBuffer);
        systemBProperties->setWriteRequest(nullptr, 0);
        return processed;
    }

    if (apciCmd != APCI_KEY_WRITE_PDU)
    {
        return MASK0701::processApci(apciCmd, telegram, telLength, sendBuffer);
    }

    // telLength includes the checksum
    const int payloadLength = telLength - apciDataIndex(telegram) - 1;
    if (payloadLength != KEY_WRITE_PAYLOAD_LENGTH)
    {
        return false;
    }

    const uint8_t* const payload = telegram + apciDataIndex(telegram);
    uint32_t key = 0;
    for (uint32_t octet = 0; octet < UserEepromSYSTEMB::KEY_SIZE; octet++)
    {
        key = (key << BITS_PER_OCTET) | payload[KEY_WRITE_LEVEL_LENGTH + octet]; // big endian
    }
    telegramSetApduLength(sendBuffer, APCI_KEY_RESPONSE_APDU_LENGTH);
    setApciCommand(sendBuffer, APCI_KEY_RESPONSE, 0);
    sendBuffer[apciDataIndex(sendBuffer)] = keyWrite(payload[KEY_WRITE_LEVEL_INDEX], key);
    return true;
}

uint8_t SYSTEMB::keyWrite(const uint8_t level, const uint32_t key) const
{
    // the level 3 is the free access without a key (03_03_07 3.5.8 Figure 88), a level beyond the 4 levels of System B
    // does not exist (06 Profiles 4.2 row 12): there is no entry for the key (interpretation, 3.5.8 names FFh for a
    // current level above the requested one only). The current level is always 0, A_Authorize grants the level 0 for
    // every key (06 Profiles 4.2 note 10), so it is never above the requested one.
    if (level >= UserEepromSYSTEMB::KEY_LEVELS)
    {
        return KEY_RESPONSE_LEVEL_FAILED;
    }

    // FFFFFFFFh sets the entry invalid, any other key is stored (3.5.8); a write that fails stores nothing
    if (!static_cast<UserEepromSYSTEMB*>(userEeprom)->setAccessKey(level, key))
    {
        failHardInDebug();
        return KEY_RESPONSE_LEVEL_FAILED;
    }
    return level;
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

    // The Authorisation Keys of the level of the Management Client and of the higher levels get their default
    // (03_05_02 3.7.1.2.3.2.3, Erase Codes 02h and 07h). The client always has the level 0 (06 Profiles 4.2 note 10),
    // so all keys are set to FFFFFFFFh, the ex-factory value (note 15).
    for (uint32_t level = 0; level < UserEepromSYSTEMB::KEY_LEVELS; level++)
    {
        eeprom->setAccessKey(level, UserEepromSYSTEMB::KEY_INVALID);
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

uint8_t SYSTEMB::Host::loadState(const uint8_t objectIdx) const
{
    return owner.userEeprom->loadState(objectIdx); // with the Error kept in RAM (UserEepromBCU2::setLoadState())
}

uint8_t SYSTEMB::Host::storeLoadState(const uint8_t objectIdx, const uint8_t state)
{
    return owner.storeLoadState(objectIdx, state);
}

bool SYSTEMB::Host::applicationLoaded() const
{
    return owner.applicationLoaded();
}

void SYSTEMB::Host::userMemoryWriteFailed() const
{
    owner.userMemoryWriteFailed();
}

bool SYSTEMB::Host::programmingMode()
{
    return owner.programmingMode();
}

bool SYSTEMB::Host::setProgrammingMode(const bool newMode)
{
    return owner.setProgrammingMode(newMode);
}

void SYSTEMB::Host::requestRestart(const RestartType type)
{
    owner.scheduleRestart(type);
}

uint8_t SYSTEMB::Host::ramValue(const SystemBRamValue value) const
{
    switch (value)
    {
        case SystemBRamValue::RunState:
            return owner.userRam->runState();

        case SystemBRamValue::DeviceControl:
            return owner.userRam->deviceControl();

        case SystemBRamValue::PeiType:
            return owner.userRam->peiType();
    }
    return 0;
}

void SYSTEMB::Host::setRamValue(const SystemBRamValue value, const uint8_t octet)
{
    switch (value)
    {
        case SystemBRamValue::RunState:
            owner.userRam->runState() = octet;
            break;

        case SystemBRamValue::DeviceControl:
            owner.userRam->deviceControl() = octet;
            break;

        case SystemBRamValue::PeiType:
            owner.userRam->peiType() = octet;
            break;
    }
}

bool SYSTEMB::Host::readTable(const uint8_t objectIdx, const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    switch (objectIdx)
    {
        case OBJECT_IDX_ADDRESS_TABLE:
            return owner.addrTables->readAddrTable(offset, buffer, length);

        case OBJECT_IDX_ASSOCIATION_TABLE:
            return owner.addrTables->readAssocTable(offset, buffer, length);

        case OBJECT_IDX_GROUP_OBJECT_TABLE:
            return owner.comObjects->readObjectConfigTable(offset, buffer, length);

        default:
            return false;
    }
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
