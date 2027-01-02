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
#include <sblib/bits.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <algorithm>

// the length of a received telegram includes the TPCI octet in front of the APDU length and the checksum behind it
static constexpr int TPCI_AND_CHECKSUM_OCTETS = 2;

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
    services.begin(); // the stored repetitions, the bus started and sends nothing yet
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
    applyMaxRetry();
    MASK0701::loop();
}

void SYSTEMB::applyMaxRetry()
{
    if (!maxRetryPending || bus->sendingFrame())
    {
        return;
    }
    bus->maxSendRetries(pendingNakRetries);
    bus->maxSendBusyRetries(pendingBusyRetries);
    maxRetryPending = false;
}

bool SYSTEMB::processApci(const ApciCommand apciCmd, unsigned char* telegram, const TelegramLength telLength,
                          uint8_t* sendBuffer)
{
    // the APDU starts with the TPCI octet, the response is written relative to the TPCI octet of the send buffer and
    // moves with it if its length needs an extended frame (telegramSetApduLength())
    const uint8_t tpciIndex = telegramTpciIndex(telegram);
    const auto apduLength = static_cast<uint8_t>(telLength - tpciIndex - TPCI_AND_CHECKSUM_OCTETS);
    uint8_t responseLength = 0;
    const SystemBServiceResult result = services.processApci(apciCmd, telegram + tpciIndex, apduLength,
                                                             sendBuffer + telegramTpciIndex(sendBuffer),
                                                             responseLength);
    if (result == SystemBServiceResult::NotHandled)
    {
        return MASK0701::processApci(apciCmd, telegram, telLength, sendBuffer);
    }
    if (result == SystemBServiceResult::NoResponse)
    {
        return false;
    }
    telegramSetApduLength(sendBuffer, responseLength);
    return true;
}

bool SYSTEMB::processApciMemoryReadPDU(const int addressStart, uint8_t* payLoad, const int lengthPayLoad)
{
    if ((memMapper != nullptr) && (lengthPayLoad > 0))
    {
        return memoryOperation(addressStart, payLoad, lengthPayLoad, true);
    }
    return BCU2::processApciMemoryReadPDU(addressStart, payLoad, lengthPayLoad); // not MASK0701, see the header
}

bool SYSTEMB::processApciMemoryWritePDU(const int addressStart, uint8_t* payLoad, const int lengthPayLoad)
{
    if ((memMapper != nullptr) && (lengthPayLoad > 0))
    {
        return memoryOperation(addressStart, payLoad, lengthPayLoad, false);
    }
    return BCU2::processApciMemoryWritePDU(addressStart, payLoad, lengthPayLoad); // not MASK0701, see the header
}

Memory* SYSTEMB::coreMemoryPiece(const uint32_t address, const uint32_t count, uint32_t& piece) const
{
    Memory* const memories[] = {userEeprom, BcuBase::userRam};
    Memory* core = nullptr;
    piece = count;
    for (Memory* const memory : memories)
    {
        if (memory->inRange(address))
        {
            core = memory;
            piece = std::min(count, memory->endAddr() - address + 1);
        }
        else if ((core == nullptr) && (memory->startAddr() > address))
        {
            piece = std::min(piece, memory->startAddr() - address); // stops in front of the memory
        }
    }
    return core;
}

bool SYSTEMB::coreMemoryOperation(Memory& core, const uint32_t address, uint8_t* data, const uint32_t count,
                                  const bool readMem)
{
    if (readMem)
    {
        return core.read(address, data, count);
    }
    if (!core.write(address, data, count))
    {
        if (&core == userEeprom)
        {
            userMemoryWriteFailed(); // in range: the backend failed
            failHardInDebug();
        }
        return false;
    }
    if (&core == userEeprom)
    {
        userEeprom->modified(true);
    }
    return true;
}

bool SYSTEMB::memoryOperation(uint32_t address, uint8_t* data, uint32_t count, const bool readMem)
{
    // The user EEPROM and the user RAM come first, as in BCU2::readUserMemory(): a range of the MemMapper that
    // overlaps them is ignored there. The pieces in between go to BCU2 and never reach into the two memories.
    while (count > 0)
    {
        uint32_t piece;
        Memory* const core = coreMemoryPiece(address, count, piece);
        bool done;
        if (core != nullptr)
        {
            done = coreMemoryOperation(*core, address, data, piece, readMem);
        }
        else if (readMem)
        {
            done = BCU2::processApciMemoryReadPDU(static_cast<int>(address), data, static_cast<int>(piece));
        }
        else
        {
            done = BCU2::processApciMemoryWritePDU(static_cast<int>(address), data, static_cast<int>(piece));
        }
        if (!done)
        {
            return false;
        }
        address += piece;
        data += piece;
        count -= piece;
    }
    return true;
}

RestartPDUErrorcode SYSTEMB::masterResetErase(const uint8_t eraseCode, const uint8_t channelNumber)
{
    return services.masterResetErase(eraseCode, channelNumber);
}

void SYSTEMB::userMemoryWriteFailed() const
{
    // before BCU2 sets the load states from Loading to Error; only the objects 1 to 5 have an error code
    for (uint8_t objectIdx = 0; objectIdx < UserEepromBCU2::LOAD_STATE_COUNT; objectIdx++)
    {
        if (userEeprom->loadState(objectIdx) == LS_LOADING)
        {
            coreProperties.setWriteFailedErrorCode(objectIdx);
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

bool SYSTEMB::Host::readMemory(const uint32_t address, uint8_t* dst, const uint32_t count)
{
    return owner.processApciMemoryReadPDU(static_cast<int>(address), dst, static_cast<int>(count));
}

bool SYSTEMB::Host::writeMemory(const uint32_t address, const uint8_t* src, const uint32_t count)
{
    // the BCU takes the octets of the request without const, a write only reads them
    return owner.processApciMemoryWritePDU(static_cast<int>(address), const_cast<uint8_t*>(src),
                                           static_cast<int>(count));
}

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
bool SYSTEMB::Host::memoryPiece(const uint32_t start, const uint32_t last, uint32_t& pieceLast)
{
    // the mapper maps by pages that the walk asks for octet by octet
    if ((owner.memMapper != nullptr) && owner.memMapper->isMapped(start))
    {
        pieceLast = start;
        return true;
    }

    const Memory* memory = owner.userEeprom;
    if (!memory->inRange(start))
    {
        memory = owner.userRam;
    }
    if (!memory->inRange(start))
    {
        memory = owner.userMemoryExtension();
    }
    if ((memory != nullptr) && memory->inRange(start))
    {
        pieceLast = std::min(last, memory->endAddr());
        return true;
    }

    // the status address of the user RAM is no part of a longer range outside of the RAM
    pieceLast = start;
    return (start == last) && owner.userRam->isStatusAddress(start);
}

SystemBReturnCode SYSTEMB::Host::memoryAccess(const uint32_t address, const uint32_t count,
                                              const SystemBMemoryAccess access)
{
    const SystemBReturnCode legacyCode = SystemBHost::memoryAccess(address, count, access);
    if ((legacyCode != SystemBReturnCode::Success) || (count == 0))
    {
        return legacyCode;
    }

    // the range ends at FFFFh at the latest
    const uint32_t last = address + count - 1;
    uint32_t start = address;
    uint32_t pieceLast = 0;
    while (start <= last)
    {
        if (!memoryPiece(start, last, pieceLast))
        {
            return SystemBReturnCode::AddressVoid;
        }
        start = pieceLast + 1;
    }
    return SystemBReturnCode::Success;
}
#endif

void SYSTEMB::Host::setOwnAddress(const uint16_t address)
{
    owner.setOwnAddress(address);
}

uint16_t SYSTEMB::Host::manufacturerSpecificInfo() const
{
    return makeWord(owner.userEeprom->manuDataH(), owner.userEeprom->manuDataL());
}

void SYSTEMB::Host::setMaxRetry(const uint8_t busy, const uint8_t nak)
{
    owner.pendingBusyRetries = std::min(busy, MAX_BUS_RETRIES);
    owner.pendingNakRetries = std::min(nak, MAX_BUS_RETRIES);
    owner.maxRetryPending = true;
    owner.applyMaxRetry();
}

void SYSTEMB::loadStateWriteFailed(const uint8_t objectIdx) const
{
    coreProperties.setWriteFailedErrorCode(objectIdx);
}

void SYSTEMB::softSystemReset()
{
    // the Master Reset is executed after the response was sent, before the user EEPROM is written to the flash
    services.afterResponseSent();
    BcuDefault::softSystemReset();
}
