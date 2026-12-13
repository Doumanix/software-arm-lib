/*
 *  bcu_default.cpp
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/bcu_default.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/eib/knx_npdu.h"
#include "sblib/eib/bus.h"
#include "sblib/bits.h"
#include <cstring>


#if defined(INCLUDE_SERIAL)
#   include <sblib/serial.h>
#endif

/*
 * Mask of the number field of A_Memory_Read and A_Memory_Write and the largest number of octets of an
 * A_Memory_Response: the field is 6 bit wide (1..63 octets, KNX 3/3/7 3.5.3, 3.5.4), so the mask is always 0x3f.
 * A larger number than MEMORY_MAX_NUMBER does not fit into the telegram buffer: A_Memory_Read is answered with
 * number 0, A_Memory_Write is ignored because the number does not match the telegram length. The limit is at most
 * the maximum APDU length - 3, with the default 15 it is 12.
 */
#define MEMORY_NUMBER_MASK (0x3f)
#if SBLIB_MAX_APDU_LENGTH > 15
#   if SBLIB_MAX_APDU_LENGTH - 3 < 63
#      define MEMORY_MAX_NUMBER (SBLIB_MAX_APDU_LENGTH - 3)
#   else
#      define MEMORY_MAX_NUMBER (63)
#   endif
#else
#   define MEMORY_MAX_NUMBER (12)
#endif

BcuDefault::BcuDefault(UserRam* userRam, UserEeprom* userEeprom, ComObjects* comObjects, AddrTables* addrTables) :
    BcuBase(userRam, addrTables),
    userEeprom(userEeprom),
    memMapper(nullptr),
    usrCallback(nullptr),
    sendGrpTelEnabled(false),
    groupTelWaitMillis(DEFAULT_GROUP_TEL_WAIT_MILLIS),
    groupTelSent(millis())
{
    this->comObjects = comObjects;
}

void BcuDefault::_begin()
{
    BcuBase::_begin();

#ifdef DUMP_PROPERTIES ///\todo move to BCU2::begin(...)
    IF_DEBUG(serial.println("Properties dump enabled."));
#endif

#if defined(INCLUDE_SERIAL)
    IF_DEBUG(serial.println("BCU MaskVersion: 0x", getMaskVersion(), HEX, 4));
#   ifdef LOAD_CONTROL_ADDR
        IF_DEBUG(serial.println("LOAD_CONTROL_ADDR: 0x", LOAD_CONTROL_ADDR, HEX, 4));
#   endif
#   ifdef LOAD_STATE_ADDR
        IF_DEBUG(serial.println("LOAD_STATE_ADDR: 0x", LOAD_STATE_ADDR, HEX, 4));
#   endif
#   ifdef EXTRA_USER_RAM_SIZE
        IF_DEBUG(serial.println("EXTRA_USER_RAM_SIZE: 0x", EXTRA_USER_RAM_SIZE, HEX, 4));
#   endif

#   ifdef USER_RAM_SHADOW_SIZE
        IF_DEBUG(serial.println("USER_RAM_SHADOW_SIZE: 0x", USER_RAM_SHADOW_SIZE, HEX, 4));
#   endif
    if (userRam != nullptr)
    {
        IF_DEBUG(serial.print("userRam    start: 0x", userRam->startAddr(), HEX, 4); serial.print(" "););
        IF_DEBUG(serial.print("end: 0x", userRam->endAddr(), HEX, 4); serial.print(" "););
        IF_DEBUG(serial.println("size: 0x", userRam->size(), HEX, 4));
    }
    if (userEeprom != nullptr)
    {
        IF_DEBUG(serial.print("userEeprom start: 0x", userEeprom->startAddr(), HEX, 4); serial.print(" "););
        IF_DEBUG(serial.print("end: 0x", userEeprom->endAddr(), HEX, 4); serial.print(" "););
        IF_DEBUG(serial.println("size: 0x", userEeprom->size(), HEX, 4););
    }
    IF_DEBUG(serial.println());
#endif
    sendGrpTelEnabled = true;
    groupTelSent = millis();

    // set limit to max of 28 telegrams per second (wait 35ms) -  to avoid risk of thermal destruction of the sending circuit
    groupTelWaitMillis = DEFAULT_GROUP_TEL_WAIT_MILLIS;
}

void BcuDefault::begin(const int manufacturer, const int deviceType, const int version)
{
    setOwnAddress(userEeprom->physicalAddress());
    userRam->status() = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER | BCU_STATUS_APPLICATION_LAYER | BCU_STATUS_USER_MODE;
    userRam->deviceControl() = 0;
    userRam->runState() = 1;

    ///\todo why we touch runError here ? KNX spec 2.1 9/4/1 4.1.10.3.13 p.31 states "They shall be explicitly cleared by a management-tool."
    userEeprom->setRunError(0xff);
    userEeprom->setPortADDR(0);

    userEeprom->setManufacturerH(HIGH_BYTE(manufacturer));
    userEeprom->setManufacturerL(lowByte(manufacturer));

    userEeprom->setDeviceTypeH(HIGH_BYTE(deviceType));
    userEeprom->setDeviceTypeL(lowByte(deviceType));

    userEeprom->setVersion(version);

    userEeprom->modified(false);
}

void BcuDefault::setOwnAddress(const uint16_t addr)
{
    if (addr != userEeprom->physicalAddress())
    {
        userEeprom->setOwnAddressInAddrTable(addr);
        userEeprom->modified(true);
    }
    BcuBase::setOwnAddress(addr);
}

void BcuDefault::loop()
{
    if (!enabled)
        return;

    BcuBase::loop(); // check processTelegram and programming button state

    // Rest of this function is only relevant if currently able to send another telegram.
    if (bus->sendingFrame())
    {
        return;
    }

    // handle group object telegrams only if application is runnning
    // check for next telegram to be send
    if (sendGrpTelEnabled && applicationRunning())
    {
        // Send group telegram if group telegram rate limit not exceeded
        if (elapsed(groupTelSent) >= groupTelWaitMillis)
        {
            // check for possible next comobject to be send
            if (comObjects->sendNextGroupTelegram())
                groupTelSent = millis();
        }
        // To prevent overflows if no telegrams are sent for a long time
        ///\todo better reload with millis() - groupTelWaitMillis
        if (elapsed(groupTelSent) >= 2000)
        {
            groupTelSent += 1000;
        }
    }

    // A failed flush leaves the user EEPROM modified, the next change of the user memory tries again
    if (userEeprom->isModified() && !directConnection() && userEeprom->writeDelayElapsed())
    {
        flushUserMemoryFromLoop(userEeprom->flushHeld());
    }
}

void BcuDefault::flushUserMemoryFromLoop(const bool held)
{
    if (held)
    {
        return; // until a change or a restart, the changes are only in RAM
    }
    if (!flushUserMemory(UsrCallbackType::flash))
    {
        userEeprom->holdFlush(); // also if the extension failed and the user EEPROM wasn't written
        userMemoryWriteFailed(); // a load state it changes is a change: the next loop() tries to store it
        failHardInDebug();
    }
}

void BcuDefault::end()
{
    flushUserMemoryBeforeStop(UsrCallbackType::bcu_end);
    BcuBase::end();
}

uint8_t* BcuDefault::userMemoryPtr(const unsigned int addr) const
{
    if (userEeprom->inRange(addr))
    {
        return &(*userEeprom)[addr];
    }
    else if (userRam->inRange(addr))
    {
        return &(*userRam)[addr];
    }
    return nullptr;
}

bool BcuDefault::readUserMemory(const uint32_t virtAddress, uint8_t* buffer, const uint32_t length) const
{
    if (userEeprom->inRange(virtAddress))
    {
        return userEeprom->read(virtAddress, buffer, length);
    }
    else if (userRam->inRange(virtAddress))
    {
        return userRam->read(virtAddress, buffer, length);
    }
    return false;
}

bool BcuDefault::writeUserMemory(const uint32_t virtAddress, const uint8_t* buffer, const uint32_t length)
{
    if (userEeprom->inRange(virtAddress))
    {
        return userEeprom->write(virtAddress, buffer, length);
    }
    else if (userRam->inRange(virtAddress))
    {
        return userRam->write(virtAddress, buffer, length);
    }
    return false;
}

void BcuDefault::setMemMapper(MemMapper* mapper)
{
    memMapper = mapper;
}

MemMapper* BcuDefault::getMemMapper() const
{
    return memMapper;
}

void BcuDefault::setUsrCallback(UsrCallback* callback)
{
    usrCallback = callback;
}

void BcuDefault::enableGroupTelSend(const bool enable)
{
    sendGrpTelEnabled = enable;
}

void BcuDefault::setGroupTelRateLimit(const unsigned int limit)
{
    if ((limit > 0) && (limit <= MAX_GROUP_TEL_PER_SECOND))
        groupTelWaitMillis = 1000 / limit;
    else
        groupTelWaitMillis = DEFAULT_GROUP_TEL_WAIT_MILLIS;
}

bool BcuDefault::processGroupAddressTelegram(const ApciCommand apciCmd, const uint16_t groupAddress,
                                             unsigned char* telegram, const TelegramLength telLength)
{
    DB_COM_OBJ(
        serial.println();
        serial.print("BCU grp addr: 0x", groupAddress, HEX, 4);
        serial.print(" ");
    );

    // The data link layer does not check the length field (KNX 03_02_02 2.4.2 p. 38, example 1), telLength is the
    // number of received octets including the checksum. The group objects take the value by the length field: an
    // APDU longer than the received octets would read behind the frame, so the frame is discarded.
    if (telegramSize(telegram) + 1 > telLength)
    {
        return true;
    }

    ///\todo check for RX status and inform upper layer if needed
    comObjects->processGroupTelegram(groupAddress, apciCmd & APCI_GROUP_MASK, telegram);
    return (true);
}

bool BcuDefault::processBroadCastTelegram(const ApciCommand apciCmd, unsigned char* telegram,
                                          const TelegramLength telLength)
{
    if (!programmingMode())
    {
        return true;
    }
    // we are in programming mode
    return handleIndividualAddressBroadcast(apciCmd, telegram, telLength);
}

bool BcuDefault::processApciMemoryWritePDU(const int addressStart, uint8_t* payLoad, const int lengthPayLoad)
{
    DB_MEM_OPS(
        serial.print("ApciMemoryWritePDU: 0x", addressStart, HEX, 4);
        serial.print(" Data:");
        for(int i=0; i<lengthPayLoad ; i++)
        {
            serial.print(" ", payLoad[i], HEX, 2);
        }
        serial.print(" count: ", lengthPayLoad, DEC);
    );
    return processApciMemoryOperation(addressStart, payLoad, lengthPayLoad, false);
}

bool BcuDefault::processApciMemoryReadPDU(const int addressStart, uint8_t* payLoad, const int lengthPayLoad)
{
    DB_MEM_OPS(
        serial.print("ApciMemoryReadPDU : 0x", addressStart, HEX, 4);
        serial.print(" count: ", lengthPayLoad, DEC);
    );

    const bool result = processApciMemoryOperation(addressStart, payLoad, lengthPayLoad, true);

    DB_MEM_OPS(
        if (result)
        {
            serial.print("           result :", addressStart, HEX, 4);
            serial.print(" Data:");
            for(int i=0; i<lengthPayLoad ; i++)
            {
                serial.print(" ", payLoad[i], HEX, 2);
            }
            serial.println(" count: ", lengthPayLoad, DEC);
        }
    );
    return result;
}

bool BcuDefault::processApciMemoryOperation(unsigned int addressStart, uint8_t* payLoad, unsigned int lengthPayLoad, const bool& readMem) const
{
    if (lengthPayLoad == 0)
    {
        DB_MEM_OPS(serial.println(" Error processApciMemoryOperation : lengthPayLoad == 0"));
        return (false);
    }

    const unsigned int addressEnd = addressStart + lengthPayLoad - 1;

    if (addressEnd < addressStart)
    {
        DB_MEM_OPS(
            serial.print("   --> address overflow start 0x", addressStart, HEX);
            serial.print(" end 0x", addressEnd, HEX);
            serial.println(" lengthPayLoad ", lengthPayLoad, DEC);
        );
        return (false);
    }

    bool startNotFound = false; // we need this as a exit condition, in case memory range is no where found

    while ((!startNotFound) && (addressStart <= addressEnd))
    {
        startNotFound = true;
        // check if we have a memMapper and if payLoad is handled by it
        if (memMapper != nullptr)
        {
            const bool startFound = memMapper->isMapped(addressStart);
            const bool endFound = memMapper->isMapped(addressEnd);
            if (startFound && endFound)
            {
                // start & end fit into memMapper
                bool operationResult;
                if (readMem)
                {
                    operationResult = memMapper->readMemPtr(addressStart, &payLoad[0], lengthPayLoad, false) ==
                        MemMapper::Error::Success;
                }
                else
                {
                    operationResult = memMapper->writeMemPtr(addressStart, &payLoad[0], lengthPayLoad) ==
                        MemMapper::Error::Success;
                }

                if (operationResult)
                {
                    DB_MEM_OPS(serial.println(" -> memmapped ", lengthPayLoad, DEC));
                    return (true);
                }
                else
                    return (false);
            }
            else if (startFound)
            {
                // we only know that start is mapped so lets do memory operation byte by byte
                for (unsigned int i = 0; i < lengthPayLoad; i++)
                {
                    bool operationResult = memMapper->isMapped(addressStart);
                    if (operationResult)
                    {
                        if (readMem)
                        {
                            operationResult = memMapper->readMemPtr(addressStart, &payLoad[0], 1, false) ==
                                MemMapper::Error::Success;
                        }
                        else
                        {
                            operationResult = memMapper->writeMemPtr(addressStart, &payLoad[0], 1) ==
                                MemMapper::Error::Success;
                        }
                    }

                    if (operationResult)
                    {
                        // address is mapped and memory operation was successful
                        addressStart++;
                        payLoad++;
                        startNotFound = false;
                    }
                    else
                    {
                        DB_MEM_OPS(serial.println(" -> memmapped processed : ", i , DEC));
                        break;
                    }
                }
            }
        }

        // check if payLoad is in userEeprom
        if (userEeprom->inRange(addressStart, addressEnd)) // start & end in userEeprom ?
        {
            const int copyCount = addressEnd - addressStart + 1;
            if (readMem)
            {
                if (!userEeprom->read(addressStart, &payLoad[0], copyCount))
                {
                    return (false);
                }
            }
            else
            {
                if (!userEeprom->write(addressStart, &payLoad[0], copyCount))
                {
                    userMemoryWriteFailed(); // in range: the backend failed
                    failHardInDebug();
                    return (false);
                }
                userEeprom->modified(true);
            }
            DB_MEM_OPS(serial.println(" -> EEPROM ", copyCount, DEC));
            return (true);
        }
        else if (userEeprom->inRange(addressStart))
        {
            // start is in USER_EEPROM, but payLoad is too long, we need to cut it down to fit
            const int copyCount = (userEeprom->endAddr() - addressStart + 1);
            if (readMem)
            {
                if (!userEeprom->read(addressStart, &payLoad[0], copyCount))
                {
                    return (false);
                }
            }
            else
            {
                if (!userEeprom->write(addressStart, &payLoad[0], copyCount))
                {
                    userMemoryWriteFailed(); // in range: the backend failed
                    failHardInDebug();
                    return (false);
                }
                userEeprom->modified(true);
            }
            addressStart += copyCount;
            payLoad += copyCount;
            startNotFound = false;
            DB_MEM_OPS(serial.println(" -> EEPROM processed: ", copyCount, DEC));
        }

        // check if payLoad is in UserRam
        if ((userRam->inRange(addressStart, addressEnd)) ||
            ((userRam->isStatusAddress(addressStart)) && (userRam->isStatusAddress(addressEnd)))) // USER_RAM_STATUS_ADDRESS (0x60) is system state specific
        {
            // start & end are in UserRAM
            if (readMem)
            {
                if (!userRam->read(addressStart, &payLoad[0], addressEnd - addressStart + 1))
                {
                    return (false);
                }
            }
            else
            {
                if (!userRam->write(addressStart, &payLoad[0], addressEnd - addressStart + 1))
                {
                    return (false);
                }
            }
            DB_MEM_OPS(serial.println(" -> UserRAM ", addressEnd - addressStart + 1, DEC));
            return (true);
        }
        else if (userRam->inRange(addressStart))
        {
            // start is in UserRAM, but payLoad is too long, we need to cut it down to fit
            const int copyCount = userRam->endAddr() - addressStart + 1;
            if (readMem)
            {
                if (!userRam->read(addressStart, &payLoad[0], copyCount))
                {
                    return (false);
                }
            }
            else
            {
                if (!userRam->write(addressStart, &payLoad[0], copyCount))
                {
                    return (false);
                }
            }
            addressStart += copyCount;
            payLoad += copyCount;
            startNotFound = false;
            DB_MEM_OPS(serial.println(" -> UserRAM processed: ", copyCount, DEC));
        }

        // ok, lets prepare for another try, maybe we find the remaining bytes in another memory
        lengthPayLoad = addressEnd - addressStart + 1;
        if (!startNotFound)
        {
            DB_MEM_OPS(
                (readMem) ? serial.print(" -> MemoryRead :", addressStart, HEX, 4) : serial.print(" -> MemoryWrite:", addressStart, HEX, 4);
                serial.print(" Data:");
                for(unsigned int i=0; i<lengthPayLoad ; i++)
                {
                    serial.print(" ", payLoad[i], HEX, 2);
                }
                serial.print(" count: ", lengthPayLoad, DEC);
            );
        }
    }

    DB_MEM_OPS(
        if (lengthPayLoad != 0)
        {
            serial.print(" not found start: 0x", addressStart, HEX, 4);
            serial.print(" end: 0x", addressEnd, HEX, 4);
            serial.println(" lengthPayLoad:", lengthPayLoad);
        }
        else
        {
            serial.println();
        }
    );

    return (lengthPayLoad == 0);
}

bool BcuDefault::processApci(ApciCommand apciCmd, unsigned char* telegram, const TelegramLength telLength,
                             uint8_t* sendBuffer)
{
    uint8_t count;
    uint16_t address;
    uint8_t index;

    switch (apciCmd)
    {
        case APCI_ADC_READ_PDU:         ///\todo implement ADC service for bus voltage and PEI,
                            //!> Estimation of the current bus via the AD-converter channel 1 and the AdcRead-service.
                            //!  The value read can be converted to a voltage value by using the following formula: Voltage = ADC_Value * 0,15V
            // The PDU has 3 octets (KNX 03_03_07 3.5.2 Figure 72 p. 107), telLength includes the checksum. The octets
            // behind a shorter frame are not part of it, so the frame is ignored.
            if (telLength < telegramTpciIndex(telegram) + 3 + 1)
            {
                return (false);
            }

            index = telegram[telegramTpciIndex(telegram) + 1] & 0x3f; // ADC channel
            count = telegram[telegramTpciIndex(telegram) + 2];        // number of samples
            telegramSetApduLength(sendBuffer, 4);
            setApciCommand(sendBuffer, APCI_ADC_RESPONSE_PDU, index);
            sendBuffer[telegramTpciIndex(sendBuffer) + 2] = count; // read count
            sendBuffer[telegramTpciIndex(sendBuffer) + 3] = 0;     // ADC value high byte
            sendBuffer[telegramTpciIndex(sendBuffer) + 4] = 0;     // ADC value low byte
            return (true);

        case APCI_MEMORY_READ_PDU:
        case APCI_MEMORY_WRITE_PDU:
            // A_Memory_Read has 4 octets (KNX 03_03_07 3.5.3 Figure 74 p. 109), telLength includes the checksum. The
            // octets behind a shorter frame are left over from an earlier telegram, so the frame is ignored.
            if ((apciCmd == APCI_MEMORY_READ_PDU) && (telLength < telegramTpciIndex(telegram) + 4 + 1))
            {
                return (false);
            }

            count = telegram[telegramTpciIndex(telegram) + 1] & MEMORY_NUMBER_MASK; // number of data bytes
            address = makeWord(telegram[telegramTpciIndex(telegram) + 2],
                               telegram[telegramTpciIndex(telegram) + 3]); // address of the data block

            if (apciCmd == APCI_MEMORY_WRITE_PDU)
            {
                if ((telLength - (telegramTpciIndex(telegram) + 4) - 1) != count) // telLength includes the checksum
                {
                    // number does not match the telegram length, ignore the telegram
                    return (false);
                }

                ///\todo dirty workaround, should be done in subclasses BCU1, MASKVERSION701, MASKVERSION705...
                const bool autoResponse =
                        (getMaskVersion() > 0x1F) && (userRam->deviceControl() & DEVCTRL_MEM_AUTO_RESPONSE);
                if (processApciMemoryWritePDU(address, &telegram[telegramTpciIndex(telegram) + 4], count))
                {
                    if (autoResponse)
                    {
                        // autorespond on successful write
                        apciCmd = APCI_MEMORY_READ_PDU;
                    }
                }
                else if (autoResponse)
                {
                    // autorespond on failed write with number 0
                    count = 0;
                    apciCmd = APCI_MEMORY_READ_PDU;
                }
            }

            if (apciCmd == APCI_MEMORY_READ_PDU)
            {
                if (count > MEMORY_MAX_NUMBER)
                {
                    // number exceeds the maximum APDU length, respond with number 0
                    count = 0;
                }

                if (!processApciMemoryReadPDU(address, &sendBuffer[telegramTpciIndex(sendBuffer) + 4], count))
                {
                    // address space unreachable, need to respond with count 0
                    count = 0;
                }

                // send a APCI_MEMORY_RESPONSE_PDU response
                telegramSetApduLength(sendBuffer, count + 3);
                setApciCommand(sendBuffer, APCI_MEMORY_RESPONSE_PDU, count);
                sendBuffer[telegramTpciIndex(sendBuffer) + 2] = HIGH_BYTE(address);
                sendBuffer[telegramTpciIndex(sendBuffer) + 3] = lowByte(address);
                return (true);
            }
            break;

        case APCI_DEVICEDESCRIPTOR_READ_PDU:
            return (processDeviceDescriptorReadTelegram(sendBuffer, telegram[telegramTpciIndex(telegram) + 1] & 0x3f));

        case APCI_MASTER_RESET_PDU:
            // The Master Reset has 4 octets with the Erase Code and the Channel Number (KNX 03_03_07 3.4.2.2 Figure 40
            // p. 52), telLength includes the checksum. The octets behind a shorter frame are left over from an
            // earlier telegram, so the frame is ignored.
            if (telLength < telegramTpciIndex(telegram) + 4 + 1)
            {
                return (false);
            }
            return (processApciMasterResetPDU(sendBuffer, telegram[telegramTpciIndex(telegram) + 2],
                                              telegram[telegramTpciIndex(telegram) + 3]));

        case APCI_AUTHORIZE_REQUEST_PDU:
            telegramSetApduLength(sendBuffer, 2);
            setApciCommand(sendBuffer, APCI_AUTHORIZE_RESPONSE_PDU, 0);
            sendBuffer[telegramTpciIndex(sendBuffer) + 2] = 0x00;
            return (true);

        default:
            return (BcuBase::processApci(apciCmd, telegram, telLength, sendBuffer));
    }
    return (false);
}

bool BcuDefault::processDeviceDescriptorReadTelegram(uint8_t* sendBuffer, const int id) const
{
    if (id != 0)
    {
        return (false); // unknown device descriptor
    }

    telegramSetApduLength(sendBuffer, 3);
    setApciCommand(sendBuffer, APCI_DEVICEDESCRIPTOR_RESPONSE_PDU, 0);
    sendBuffer[telegramTpciIndex(sendBuffer) + 2] = HIGH_BYTE(getMaskVersion());
    sendBuffer[telegramTpciIndex(sendBuffer) + 3] = lowByte(getMaskVersion());
    return (true);
}

bool BcuDefault::processApciMasterResetPDU(uint8_t* sendBuffer, const uint8_t eraseCode, const uint8_t channelNumber)
{
    RestartPDUErrorcode errorCode;
    RestartType restartType;

    // special version of APCI_MASTER_RESET_PDU used by Selfbus Bootloader
    if (checkApciForMagicWord(eraseCode, channelNumber))
    {
        errorCode = T_RESTART_NO_ERROR;
        restartType = RestartType::MasterIntoBootloader;
    }
    else if (eraseCode == 0 || eraseCode > T_MASTERRESET_FACTORY_WO_IA)
    {
        errorCode = T_RESTART_UNSUPPORTED_ERASE_CODE;
        restartType = RestartType::None;
    }
    else
    {
        // The Erase Code 01h has the fixed Channel Number 00h (03_05_02 3.7.1.2.3.1 Table 4, page 82), any other value
        // is answered with Error Code 03h (Table 5, page 83/84). The unsupported Erase Codes are answered first
        // (exception handling 3.7.1.2.3.1 (3) before (4)), so the Channel Number of the other Erase Codes is checked
        // by the mask that supports them in masterResetErase().
        if ((eraseCode == T_MASTERRESET_CONFIRMED_RESTART) && (channelNumber != 0))
        {
            errorCode = T_RESTART_INVALID_CHANNEL_NUMBER;
        }
        else
        {
            errorCode = masterResetErase(eraseCode, channelNumber);
        }

        if (errorCode == T_RESTART_NO_ERROR)
        {
            restartType = RestartType::Master;
        }
        else
        {
            // a negative confirmation does not restart the device
            restartType = RestartType::None;
        }
    }

    // See KNX spec 2.1 chapter 3/5/2 section 3.7.1.2.2 page 65:
    // "If the Management Server confirms the Master Reset negatively (Error Code != 00h), then it shall set the
    // Process Time to 0000h in the A_Restart_Response-PDU."
    const auto seconds = (errorCode == T_RESTART_NO_ERROR) ? 1 : 0; // 1 second or error

    // create the APCI_MASTER_RESET_RESPONSE_PDU
    telegramSetApduLength(sendBuffer, 4);
    setApciCommand(sendBuffer, APCI_MASTER_RESET_RESPONSE_PDU, 0);
    sendBuffer[telegramTpciIndex(sendBuffer) + 2] = errorCode;
    // restart process time 2 byte unsigned integer value expressed in seconds, DPT_TimePeriodSec / DPT7.005
    sendBuffer[telegramTpciIndex(sendBuffer) + 3] = 0;
    sendBuffer[telegramTpciIndex(sendBuffer) + 4] = seconds;

    if (restartType != RestartType::None)
    {
        scheduleRestart(restartType);
    }

    return (true);
}

RestartPDUErrorcode BcuDefault::masterResetErase(const uint8_t eraseCode, [[maybe_unused]] const uint8_t channelNumber)
{
    // the other Erase Codes reset Resources that the masks keep differently, see the overrides of the masks
    if (eraseCode == T_MASTERRESET_CONFIRMED_RESTART)
    {
        return (T_RESTART_NO_ERROR);
    }
    return (T_RESTART_UNSUPPORTED_ERASE_CODE);
}

void BcuDefault::softSystemReset()
{
    flushUserMemoryBeforeStop(UsrCallbackType::reset);
    BcuBase::softSystemReset();
}

void BcuDefault::flushUserMemoryBeforeStop(const UsrCallbackType reason) const
{
    if (!flushUserMemory(reason) && !flushUserMemory(reason))
    {
        fatalError(); // the user EEPROM can't be written, stop instead of losing the changes
    }
}

bool BcuDefault::flushUserMemory(const UsrCallbackType reason) const
{
///\todo workaround for lib test cases running into an infinitive loop
#ifndef IAP_EMULATION
    bus->pause();
#else
    extern bool testFlushPauseEnabled; // false by default, a host test sets it to get the real pause
    if (testFlushPauseEnabled)
    {
        bus->pause();
    }
#endif

    if (usrCallback)
    {
        usrCallback->Notify(reason);
    }

    // The user EEPROM holds the load states. A load state that left Loaded goes first, Loaded last: a power loss in
    // between must not leave a loaded state with missing or new parameters.
    // KNX 03_05_01 4.23.2.4.1 (Figure 64): the load procedure starts loading before it writes the loadable data.
    if (userEeprom->leftLoaded() && !userEeprom->writeUserEeprom())
    {
        bus->resume();
        return false;
    }
    if (memMapper)
    {
        memMapper->doFlash();
    }
    if (!flushUserMemoryExtension())
    {
        bus->resume();
        return false; // the user EEPROM waits, its load states must not come before the extension
    }

    const bool flushed = userEeprom->writeUserEeprom();

    bus->resume();
    return flushed;
}

uint8_t& BcuDefault::layerStatus()
{
    return userRam->status();
}
