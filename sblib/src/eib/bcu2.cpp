/*
 *  bcu.cpp - EIB bus coupling unit.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/bcu2.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/eib/knx_npdu.h"
#include "sblib/eib/serial_number.h"
#include "sblib/internal/iap.h"
#include "sblib/bits.h"
#include <atomic>
#include <cstring>

static_assert(UserEepromBCU2::LoadStateError == LS_ERROR, "the user EEPROM keeps LS_ERROR in RAM");

void BCU2::setOwnAddress(const uint16_t addr)
{
    BcuDefault::setOwnAddress(addr);
    if (ownAddressInAddrTable() && (userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADING))
    {
        // the own address is the first entry of the address table, behind the number of entries
        const uint8_t address[] = {static_cast<uint8_t>(HIGH_BYTE(ownAddress())),
                                   static_cast<uint8_t>(lowByte(ownAddress()))};
        (void) static_cast<AddrTablesBCU2*>(addrTables)->writeAddrTable(1, address, sizeof(address));
        userEeprom->modified(true);
    }
}

inline void BCU2::begin(const int manufacturer, const int deviceType, const int version, const uint16_t readOnlyCommObjectTableAddress)
{
    UserEepromBackend* const backend = userEeprom->backend();
    if (backend != nullptr)
    {
        backend->begin(); // before the first access to the user EEPROM; the bus starts later in _begin()
    }
    if (memoryExtension != nullptr)
    {
        memoryExtension->backend()->begin(); // set before begin(), see setUserMemoryExtension()
    }

    BcuDefault::begin(manufacturer, deviceType, version);

    userRam->peiType() = 0;    // PEI type: 0=no adapter connected to PEI.
    userEeprom->setAppType(0); // Set to BCU2 application. ETS reads this when programming.

    if (ownAddressInAddrTable() && (userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADING))
    {
        uint8_t address[2];
        if (addrTables->readAddrTable(1, address, sizeof(address)))
        {
            setOwnAddress(makeWord(address[0], address[1]));
        }
    }

    commObjectTableAddressStatic = readOnlyCommObjectTableAddress;
    if ((commObjectTableAddressStatic != 0) && (userEeprom->commsTabAddr() != commObjectTableAddressStatic))
    {
        userEeprom->setCommsTabAddr(commObjectTableAddressStatic);
        userEeprom->modified(true);
    }

    unsigned int partID;
    uint8_t uniqueID[IAP_UID_LENGTH];

    bool useOldSerialStyle = true;
    if (iapReadUID(&uniqueID[0]) == IAP_SUCCESS)
    {
        /// https://community.nxp.com/t5/LPC-Microcontrollers/IAP-C-code-example-query/m-p/596139/highlight/true#M22963
        /// Unfortunately the details of what go into the 128-bit GUID cannot be disclosed.
        /// It can be said, however, that the 128-bit GUIDs are not random, nor are they sequential.
        /// Thus, to ensure there are no collisions with other devices, the full 128 bits should be used.
        ///
        /// https://community.nxp.com/t5/LPC-Microcontrollers/IAP-C-code-example-query/m-p/596142/highlight/true#M22966
        /// Quote:
        /// In the thread that Zero provided, it shows that the first and third values (result[1] and result[3])
        /// vary much more than the second and fourth values (result[2] and result[4])
        /// -- so it was suggested that only these be used to create some kind of hash.
        /// Even so-- the message from NXP is: "If you don't use all 128-bits, we cannot guarantee collisions".

        // create a 48bit serial/hash from the 128bit Guid
        //useOldSerialStyle = !hashUID(&uniqueID[0], sizeof(uniqueID), &userEeprom->serial()[0], userEeprom->serialSize()); ///\todo delete on release
        uint8_t knxSerial[KNX_SERIAL_NUMBER_LENGTH];
        useOldSerialStyle = !createKNXSerial(&uniqueID[0], sizeof(uniqueID), &knxSerial[0], sizeof(knxSerial));
        if (!useOldSerialStyle)
        {
            userEeprom->setSerial(&knxSerial[0], sizeof(knxSerial));
        }
    }

    if (useOldSerialStyle)
    {
        iapReadPartID(&partID);
        const uint8_t oldSerial[KNX_SERIAL_NUMBER_LENGTH] = {
            static_cast<uint8_t>(partID), static_cast<uint8_t>(partID >> 8), static_cast<uint8_t>(partID >> 16),
            static_cast<uint8_t>(partID >> 24), HIGH_BYTE(SBLIB_VERSION), lowByte(SBLIB_VERSION)};
        userEeprom->setSerial(&oldSerial[0], sizeof(oldSerial));
    }

    userEeprom->setOrderInfo(userEeprom->orderInfoSize() - 2, HIGH_BYTE(SBLIB_VERSION));
    userEeprom->setOrderInfo(userEeprom->orderInfoSize() - 1, lowByte(SBLIB_VERSION));

    // Before the bus starts: its interrupt looks up group addresses. The mirror (no backend) is always readable.
    if ((backend != nullptr) && !backend->readableInInterrupt())
    {
        static_cast<AddrTablesBCU2*>(addrTables)->enableGroupAddressCache();
    }
    if ((memoryExtension != nullptr) && !memoryExtension->backend()->readableInInterrupt())
    {
        static_cast<AddrTablesBCU2*>(addrTables)->extensionUnreadableInInterrupt(); // see setUserMemoryExtension()
    }
    if (memMapper != nullptr)
    {
        static_cast<AddrTablesBCU2*>(addrTables)->memMapperUnreadableInInterrupt(); // see setMemMapper()
    }

    BcuDefault::_begin();
    if (backend != nullptr)
    {
        backend->setFlashGuard(&flashGuard); // only now the bus can be paused, begin() needs no pause
    }
    if (memoryExtension != nullptr)
    {
        memoryExtension->backend()->setFlashGuard(&flashGuard);
    }
    static_cast<ComObjectsBCU2*>(this->comObjects)->printObjectConfigTable();
}

uint8_t BCU2::storeLoadState(const uint8_t objectIdx, uint8_t state)
{
    bool flushed = true;
    const bool dataModified = ((memMapper != nullptr) && memMapper->isModified()) ||
                              ((memoryExtension != nullptr) && memoryExtension->isModified());
    if (dataModified)
    {
        flushed = storeLeftLoaded(); // Loading before the data, like in flushUserMemory()
    }
    if (flushed && (memMapper != nullptr) && memMapper->isModified())
    {
        flashGuard.pauseForFlash();
        static_cast<void>(memMapper->doFlash()); // a failed write ends in fatalError()
        flashGuard.resumeAfterFlash();
    }
    if (flushed && (memoryExtension != nullptr) && memoryExtension->isModified())
    {
        flashGuard.pauseForFlash();
        flushed = memoryExtension->flush();
        flashGuard.resumeAfterFlash();
    }
    // marks the user EEPROM as modified only on a change; no state before the data of the extension
    const bool failed = !flushed || !userEeprom->setLoadState(objectIdx, state);
    if (failed)
    {
        userMemoryWriteFailed();
        if (state != LS_ERROR)
        {
            loadStateWriteFailed(objectIdx); // Error comes from the failed write, not from the load event
        }
        state = LS_ERROR;
        static_cast<void>(userEeprom->setLoadState(objectIdx, state)); // in RAM if it can't be written
    }
    if (objectIdx == OT_ADDR_TABLE)
    {
        static_cast<AddrTablesBCU2*>(addrTables)->refreshGroupAddresses();
    }
    if (failed)
    {
        failHardInDebug();
    }
    return state;
}

void BCU2::userMemoryWriteFailed() const
{
    for (uint8_t objectIdx = 0; objectIdx < UserEepromBCU2::LOAD_STATE_COUNT; objectIdx++)
    {
        if (userEeprom->loadState(objectIdx) == LS_LOADING)
        {
            static_cast<void>(userEeprom->setLoadState(objectIdx, LS_ERROR)); // in RAM if it can't be written
        }
    }
}

void BCU2::begin(const int manufacturer, const int deviceType, const int version)
{
    begin(manufacturer, deviceType, version, 0);
}

void BCU2::loop()
{
    if (enabled && refreshGroupAddressesInLoop)
    {
        refreshGroupAddressesInLoop = false;
        static_cast<AddrTablesBCU2*>(addrTables)->refreshGroupAddresses(); // see setMemMapper()
    }
    BcuDefault::loop();

    // A changed extension that BcuDefault::loop() didn't flush: the user EEPROM is unchanged, or it waits for a change
    // after a failed flush. A change of the extension tries again, also with an unwritten user EEPROM.
    if (enabled && (memoryExtension != nullptr) && memoryExtension->isModified() &&
        (!userEeprom->isModified() || userEeprom->flushHeld()) && !directConnection() && !bus->sendingFrame() &&
        memoryExtension->writeDelayElapsed())
    {
        flushUserMemoryFromLoop(memoryExtension->flushHeld());
    }

    UserEepromBackend* const backend = userEeprom->backend();
    if (enabled && (backend != nullptr) && !bus->sendingFrame())
    {
        backend->loop();
    }
    if (enabled && (memoryExtension != nullptr) && !bus->sendingFrame())
    {
        memoryExtension->backend()->loop();
    }
}

void BCU2::BusFlashGuard::pauseForFlash()
{
///\todo workaround for lib test cases running into an infinitive loop, like in flushUserMemory()
#ifndef IAP_EMULATION
    bcu->bus->pause();
#else
    extern bool testFlushPauseEnabled; // false by default, a host test sets it to get the real pause
    if (testFlushPauseEnabled)
    {
        bcu->bus->pause();
    }
#endif
}

void BCU2::BusFlashGuard::resumeAfterFlash()
{
// Same condition as pauseForFlash(): resume() restarts the bus state machine, also while a frame is sent
#ifndef IAP_EMULATION
    bcu->bus->resume();
#else
    extern bool testFlushPauseEnabled;
    if (testFlushPauseEnabled)
    {
        bcu->bus->resume();
    }
#endif
}

void BCU2::setUserMemoryExtension(UserMemoryExtension* extension)
{
    if ((extension == nullptr) || !enabled)
    {
        memoryExtension = extension; // before begin() nothing is ready to be read yet, begin() starts the extension
        return;
    }

    // The bus runs: its interrupt reads the address table through readUserMemory(). The extension becomes visible
    // only after its begin() and, if the interrupt can't read it, after the copy of the group addresses is on.
    extension->backend()->begin();
    extension->backend()->setFlashGuard(&flashGuard);
    const bool unreadable = !extension->backend()->readableInInterrupt();
    if (unreadable)
    {
        // A defective address table could run into the extension, the bus interrupt mustn't read it then
        static_cast<AddrTablesBCU2*>(addrTables)->extensionUnreadableInInterrupt();
    }
    std::atomic_signal_fence(std::memory_order_seq_cst); // the interrupt sees the extension only after all of this
    memoryExtension = extension;
    if (unreadable)
    {
        // The copy was read without the extension, now with a table in it
        static_cast<AddrTablesBCU2*>(addrTables)->refreshGroupAddresses();
    }
}

void BCU2::setMemMapper(MemMapper* mapper)
{
    BcuDefault::setMemMapper(mapper);
    if (mapper == nullptr)
    {
        return;
    }
    refreshGroupAddressesInLoop = true; // the application may add the ranges of the MemMapper after this call
    if (enabled)
    {
        // The bus runs already. Before begin() the user EEPROM isn't ready yet, _begin() does it then.
        static_cast<AddrTablesBCU2*>(addrTables)->memMapperUnreadableInInterrupt();
    }
}

bool BCU2::readUserMemory(const uint32_t virtAddress, uint8_t* buffer, const uint32_t length) const
{
    // user EEPROM and user RAM first, the bus interrupt reads the address table through here
    if (BcuDefault::readUserMemory(virtAddress, buffer, length))
    {
        return true;
    }
    if ((memoryExtension != nullptr) && memoryExtension->inRange(virtAddress))
    {
        return memoryExtension->read(virtAddress, buffer, length);
    }
    if ((memMapper != nullptr) && (length > 0) && memMapper->isMappedRange(virtAddress, virtAddress + length - 1))
    {
        return memMapper->readMemPtr(virtAddress, buffer, length, false) == MemMapper::Error::Success;
    }
    return false;
}

bool BCU2::writeUserMemory(const uint32_t virtAddress, const uint8_t* buffer, const uint32_t length)
{
    if (BcuDefault::writeUserMemory(virtAddress, buffer, length))
    {
        return true;
    }
    if ((memoryExtension != nullptr) && memoryExtension->inRange(virtAddress))
    {
        return memoryExtension->write(virtAddress, buffer, length);
    }
    return false;
}

bool BCU2::extensionMemoryOperation(uint32_t addressStart, uint8_t* payLoad, const uint32_t lengthPayLoad,
                                    const bool readMem)
{
    const uint32_t extensionStart = memoryExtension->startAddr();
    const uint32_t extensionEnd = memoryExtension->endAddr();
    uint32_t remaining = lengthPayLoad;
    // In pieces: the extension, and the memories of BcuDefault in front of and behind it
    while (remaining > 0)
    {
        uint32_t count = remaining;
        bool done;
        if (memoryExtension->inRange(addressStart))
        {
            if (count > extensionEnd - addressStart + 1)
            {
                count = extensionEnd - addressStart + 1;
            }
            if (readMem)
            {
                done = memoryExtension->read(addressStart, payLoad, count);
            }
            else
            {
                done = memoryExtension->write(addressStart, payLoad, count);
                if (!done)
                {
                    userMemoryWriteFailed(); // in range: the backend failed
                    failHardInDebug();
                }
            }
        }
        else
        {
            if ((addressStart < extensionStart) && (count > extensionStart - addressStart))
            {
                count = extensionStart - addressStart;
            }
            if (readMem)
            {
                done = BcuDefault::processApciMemoryReadPDU(addressStart, payLoad, count);
            }
            else
            {
                done = BcuDefault::processApciMemoryWritePDU(addressStart, payLoad, count);
            }
        }
        if (!done)
        {
            return false;
        }
        addressStart += count;
        payLoad += count;
        remaining -= count;
    }
    return true;
}

bool BCU2::processApciMemoryReadPDU(const int addressStart, uint8_t* payLoad, const int lengthPayLoad)
{
    if ((memoryExtension == nullptr) || (lengthPayLoad <= 0))
    {
        return BcuDefault::processApciMemoryReadPDU(addressStart, payLoad, lengthPayLoad);
    }
    return extensionMemoryOperation(addressStart, payLoad, lengthPayLoad, true);
}

bool BCU2::processApciMemoryWritePDU(const int addressStart, uint8_t* payLoad, const int lengthPayLoad)
{
    // KNX 03_05_01 4.23.2.4.1 (Figure 64): the load procedure starts loading before it writes the loadable data.
    if (userEeprom->leftLoaded() && (lengthPayLoad > 0) && writesMapperOrExtension(addressStart, lengthPayLoad) &&
        !storeLeftLoaded())
    {
        userMemoryWriteFailed();
        failHardInDebug();
        return false;
    }
    if ((memoryExtension == nullptr) || (lengthPayLoad <= 0))
    {
        return BcuDefault::processApciMemoryWritePDU(addressStart, payLoad, lengthPayLoad);
    }
    return extensionMemoryOperation(addressStart, payLoad, lengthPayLoad, false);
}

bool BCU2::storeLeftLoaded()
{
    if (!userEeprom->leftLoaded())
    {
        return true;
    }
    flashGuard.pauseForFlash();
    const bool written = userEeprom->writeUserEeprom();
    flashGuard.resumeAfterFlash();
    return written;
}

bool BCU2::writesMapperOrExtension(const uint32_t addressStart, const uint32_t length) const
{
    const uint32_t addressEnd = addressStart + length - 1;
    if ((memMapper != nullptr) && (memMapper->isMapped(addressStart) || memMapper->isMapped(addressEnd)))
    {
        return true;
    }
    return (memoryExtension != nullptr) && (addressStart <= memoryExtension->endAddr()) &&
           (addressEnd >= memoryExtension->startAddr());
}

bool BCU2::flushUserMemoryExtension() const
{
    // the bus is paused by flushUserMemory()
    return (memoryExtension == nullptr) || memoryExtension->flush();
}

bool BCU2::applicationRunning() const
{
    if (!enabled)
        return false;

    return ((userRam->runState() == 1) &&
            (userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED) &&  // address table object
            (userEeprom->loadState(OT_ASSOC_TABLE) == LS_LOADED) && // association table object
            (userEeprom->loadState(OT_APPLICATION) == LS_LOADED));  // application object. All three in state "Loaded"
}

bool BCU2::applicationLoaded() const
{
    return (userEeprom->loadState(OT_APPLICATION) == LS_LOADED);
}

BCU2::BCU2() : BCU2(new UserRamBCU2(), new UserEepromBCU2(), new ComObjectsBCU2(this), new AddrTablesBCU2(this), new PropertiesBCU2(this))
{}

BCU2::BCU2(UserRamBCU2* userRam, UserEepromBCU2* userEeprom, ComObjectsBCU2* comObjects, AddrTablesBCU2* addrTables, PropertiesBCU2* properties) :
    BcuDefault(userRam, userEeprom, comObjects, addrTables),
    userRam(userRam),
    userEeprom(userEeprom),
    properties(properties),
    flashGuard(this)
{}

bool BCU2::processApci(const ApciCommand apciCmd, unsigned char* telegram, const TelegramLength telLength,
                       uint8_t* sendBuffer)
{
    uint8_t count;
    uint16_t address;
    uint8_t index;
    bool found;
    uint8_t id;

    switch (apciCmd)
    {
        case APCI_PROPERTY_VALUE_READ_PDU:
        case APCI_PROPERTY_VALUE_WRITE_PDU:
            // A_PropertyValue_Read has 6 octets (KNX 03_03_07 3.4.4.1 Figure 46 p. 63), telLength includes the
            // checksum. The octets behind a shorter frame are left over from an earlier telegram, so the frame is
            // ignored.
            if ((apciCmd == APCI_PROPERTY_VALUE_READ_PDU) && (telLength < telegramTpciIndex(telegram) + 6 + 1))
            {
                return (false);
            }

            index = telegram[telegramTpciIndex(telegram) + 2];
            id = telegram[telegramTpciIndex(telegram) + 3];
            count = telegram[telegramTpciIndex(telegram) + 4] >> 4;
            address = ((telegram[telegramTpciIndex(telegram) + 4] & 0x0f) << 4);
            address = (uint16_t)(address | (telegram[telegramTpciIndex(telegram) + 5]));

            telegramSetApduLength(sendBuffer, 5);
            setApciCommand(sendBuffer, APCI_PROPERTY_VALUE_RESPONSE_PDU, 0);
            sendBuffer[telegramTpciIndex(sendBuffer) + 2] = index;
            sendBuffer[telegramTpciIndex(sendBuffer) + 3] = id;
            sendBuffer[telegramTpciIndex(sendBuffer) + 4] = telegram[telegramTpciIndex(telegram) + 4];
            sendBuffer[telegramTpciIndex(sendBuffer) + 5] = telegram[telegramTpciIndex(telegram) + 5];

            if (apciCmd == APCI_PROPERTY_VALUE_READ_PDU)
                found = properties->propertyValueReadTelegram(index, (PropertyID)id, count, address, sendBuffer);
            else
                found = properties->propertyValueWriteTelegram(index, (PropertyID)id, count, address, sendBuffer);
            if (!found)
                sendBuffer[telegramTpciIndex(sendBuffer) + 4] &= 0x0f; // number of elements 0, start index unchanged
            return (true);

        case APCI_PROPERTY_DESCRIPTION_READ_PDU:
            // The PDU has 5 octets (KNX 03_03_07 3.4.3.1 Figure 29 p. 56), telLength includes the checksum. The octets
            // behind a shorter frame are left over from an earlier telegram, so the frame is ignored.
            if (telLength < telegramTpciIndex(telegram) + 5 + 1)
            {
                return (false);
            }

            index = telegram[telegramTpciIndex(telegram) + 2];
            id = telegram[telegramTpciIndex(telegram) + 3];
            address = telegram[telegramTpciIndex(telegram) + 4];
            telegramSetApduLength(sendBuffer, 8);
            setApciCommand(sendBuffer, APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU, 0);
            sendBuffer[telegramTpciIndex(sendBuffer) + 2] = index;
            sendBuffer[telegramTpciIndex(sendBuffer) + 3] = id;
            sendBuffer[telegramTpciIndex(sendBuffer) + 4] = (uint8_t)address;
            properties->propertyDescReadTelegram(index, (PropertyID)id, address, sendBuffer);
            return (true);

        default:
            return BcuDefault::processApci(apciCmd, telegram, telLength, sendBuffer);
    }
}

uint16_t BCU2::getCommObjectTableAddressStatic() const
{
    return commObjectTableAddressStatic;
}

void BCU2::setHardwareType(const uint8_t* hardwareType, uint8_t size)
{
    if (size > userEeprom->orderSize())
    {
        size = userEeprom->orderSize();
    }
    userEeprom->setOrder(hardwareType, size);
}

bool BCU2::serialNumberMatches(const uint8_t* serialNumber) const
{
    uint8_t own[KNX_SERIAL_NUMBER_LENGTH];
    if (!userEeprom->readSerial(&own[0]))
    {
        return false;
    }
    return memcmp(serialNumber, &own[0], sizeof(own)) == 0;
}

bool BCU2::processBroadCastTelegram(const ApciCommand apciCmd, unsigned char* telegram, const TelegramLength telLength)
{
    switch (apciCmd)
    {
        case APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU:
            // The PDU has 14 octets (KNX 03_03_07 3.2.5 Figure 14 p. 23), the new address is in octets 14 and 15, the
            // 4 reserved octets after it are not read, so the reserved octets are not required. telLength includes
            // the checksum. The length field is not checked, the octets behind a shorter frame are left over from an
            // earlier telegram, so the frame is ignored.
            if (telLength < telegramTpciIndex(telegram) + 10 + 1)
            {
                return (false);
            }

            // octets 2-7 after the TPCI contain the serial number to check, octets 8-9 the new physical address
            if (!serialNumberMatches(&telegram[telegramTpciIndex(telegram) + 2]))
            {
                return (false);
            }

            setOwnAddress(makeWord(telegram[telegramTpciIndex(telegram) + 8],
                                   telegram[telegramTpciIndex(telegram) + 9]));
            if (userEeprom->isModified())
            {
                while (bus->sendingFrame()) // ensure L2 ack is sent, before the bus is paused
                    ;
                flushUserMemory(UsrCallbackType::flash); // a failure leaves it modified, loop() tries again
            }
            break;

        case APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU:
            // The PDU has 8 octets (KNX 03_03_07 3.2.4 Figure 12 p. 21), telLength includes the checksum. The octets
            // behind a shorter frame are left over from an earlier telegram, so the frame is ignored.
            if (telLength < telegramTpciIndex(telegram) + 8 + 1)
            {
                return (false);
            }

            // octets 2-7 after the TPCI contain the serial number to check
            if (!serialNumberMatches(&telegram[telegramTpciIndex(telegram) + 2]))
            {
                return (false);
            }
            sendApciIndividualAddressSerialNumberReadResponse();
            break;

        default:
            // let base class handle the broadcast
            return (BcuDefault::processBroadCastTelegram(apciCmd, telegram, telLength));
    }
    return (true);
}

void BCU2::sendApciIndividualAddressSerialNumberReadResponse()
{
    // Read the serial number before the send buffer is acquired, without it there is no response
    uint8_t serial[KNX_SERIAL_NUMBER_LENGTH];
    if (!userEeprom->readSerial(&serial[0]))
    {
        return;
    }

    const auto sendBuffer = acquireSendBuffer();
    initLpdu(sendBuffer, PRIORITY_SYSTEM, false, FRAME_STANDARD);
    // 1+2 contain the sender address, which is set by bus.sendTelegram()
    setDestinationAddress(sendBuffer, 0x0000); // Zero target address, it's a broadcast
    telegramSetGroupApduLength(sendBuffer, 11);
    setApciCommand(sendBuffer, APCI_INDIVIDUALADDRESS_SERIALNUMBER_RESPONSE_PDU, 0);
    // octets 2-7 after the TPCI contain the serial number
    memcpy(&sendBuffer[telegramTpciIndex(sendBuffer) + 2], &serial[0], sizeof(serial));

    // octets 8-9 after the TPCI contain the domain address
    sendBuffer[telegramTpciIndex(sendBuffer) + 8] = 0x00;
    sendBuffer[telegramTpciIndex(sendBuffer) + 9] = 0x00;

    // octets 10-11 after the TPCI are reserved
    sendBuffer[telegramTpciIndex(sendBuffer) + 10] = 0x00;
    sendBuffer[telegramTpciIndex(sendBuffer) + 11] = 0x00;

    sendPreparedTelegram();
}
