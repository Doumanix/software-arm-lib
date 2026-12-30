/*
 * com_objectsBCU1.cpp
 *
 *  Created on: 19.11.2021
 *      Author: dridders
 */

#include "sblib/eib/com_objectsBCU1.h"
#include "sblib/eib/bcu1.h"
#include "sblib/eib/apci.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/utils.h"

#include <algorithm>

#if defined(INCLUDE_SERIAL)
#   include "sblib/serial.h"
#endif

namespace
{
    /** @return The size of the value of a group object of @p type in octets, -1 if the type has no size */
    int typeSize(const int type)
    {
        // The size of the object types BIT_7...VARDATA in bytes
        const uint8_t objectTypeSizes[10] = {1, 1, 2, 3, 4, 6, 8, 10, 14, 14};

        if (type < BIT_7)
        {
            return 1;
        }
        if (type <= VARDATA)
        {
            return objectTypeSizes[type - BIT_7];
        }
        return -1;
    }
} // namespace

int ComObjectsBCU1::objectSize(const int objno)
{
    return typeSize(objectType(objno));
}

uint8_t* ComObjectsBCU1::objectValuePtr(const int objno)
{
    // The object configuration
    const ComConfigBCU1* cfg = objectConfigBCU1(objno);
    if (cfg == nullptr)
    {
        return (nullptr);
    }
    uint16_t addrObjValue = cfg->dataPtr;
    if (cfg->baseConfig.config & COMCONF_VALUE_TYPE) // 0 in user RAM, >0 in user EEPROM
    {
        addrObjValue += ((BcuDefault*)bcu)->userEeprom->startAddr();
    }
    return valuePtr(cfg->baseConfig.type, addrObjValue);
}

uint8_t* ComObjectsBCU1::valuePtr(const uint8_t type, const uint32_t valueAddress) const
{
    // the memory of the first octet, chosen like BcuDefault::userMemoryPtr() does
    Memory* memory = static_cast<BcuDefault*>(bcu)->userEeprom;
    if (!memory->inRange(valueAddress))
    {
        memory = bcu->userRam;
    }
    if (!memory->inRange(valueAddress))
    {
        return nullptr;
    }

    // The whole value must be in this memory. The last octet is not calculated as valueAddress + size - 1, the
    // octets left from valueAddress to the end of the memory are compared with the size.
    const int size = typeSize(type);
    const uint32_t octetsLeft = memory->endAddr() - valueAddress + 1;
    if ((size < 0) || (static_cast<uint32_t>(size) > octetsLeft))
    {
        return nullptr;
    }
    return &(*memory)[valueAddress];
}

/*
 *  A Group read/write Telegram on the bus or a
 *  Telegram transmit-request (object read/write) from the app was received
 *
 *  From bus: Called from bus::ProcessTelegram function triggered by the BCUbase-loop function.
 *  From app: Called from sendGroupWriteTelegram or sendGroupReadTelegram
 *
 *  Scan the AssociationTable for the received GrpAdr for a valid association to a local object.
 *
 *  In order to avoid an endless loop by updating we need to skip the triggering object from the app.
 *  In case of a received bus request the triggering objectnumber was set to an invalid value (-1).
 *
 *
 *  @return void
 *
 */
void ComObjectsBCU1::processGroupTelegram(const uint16_t addr, const int apci, uint8_t* tel, const int trg_objno)
{
    /**
     * Spec: Resources 4.11.2 Group Object Association Table - Realization Type 1
     */
    DB_COM_OBJ(
        serial.print("grpAddr ", mainGroupAddress(addr));
        serial.print("/", middleGroupAddress(addr));
        serial.print("/", lowGroupAddress(addr));
        serial.print(": gapos ");
    );
    // Convert the group address into the index of the group address table
    const int gapos = bcu->addrTables->indexOfAddr(addr);
    if (gapos < 0)
    {
        DB_COM_OBJ(serial.println("not found"););
        return;
    }
    else
    {
        DB_COM_OBJ(serial.println(gapos););
    }

    // 1 octet length, 2 octets per entry
    int assocCount = 0;
    if (!readAssocCount(1, 2, assocCount))
    {
        return;
    }

    // Loop over all entries in the association table, as one group address
    // could be assigned to multiple com-objects. The table is read in chunks, entry i starts at offset 1 + 2 * i.
    uint8_t chunk[2 * AddrTables::TableReadChunk];
    for (int first = 0; first < assocCount; first += AddrTables::TableReadChunk)
    {
        const int entries = std::min(AddrTables::TableReadChunk, assocCount - first);
        if (!bcu->addrTables->readAssocTable(1 + 2 * first, chunk, 2 * entries))
        {
            return;
        }
        for (int entry = 0; entry < entries; ++entry)
        {
            // Check if grp-address index in assoc table matches the dest grp address index
            if (gapos != chunk[2 * entry])
            {
                continue;
            }
            // We found an association for our addr
            const int objno = chunk[2 * entry + 1]; // Get the com-object number from the assoc table
            DB_COM_OBJ(serial.println("objno  : ", objno););

            if (objno == trg_objno)
            {
                DB_COM_OBJ(serial.println("triggered by app ", objno););
                continue; // no update of the object triggered by the app
            }

            //DB_COM_OBJ(serial.println("commsTabAddr: 0x", ((UserEepromBCU1*)((BcuDefault*)bcu)->userEeprom)->commsTabAddr(), HEX););
            const uint8_t objConf = objectConfig(objno).config;
            DB_COM_OBJ(serial.println("objConf: 0x", objConf, HEX, 2););

            if ((objConf & COMCONF_COMM) != COMCONF_COMM)
            {
                // communication is disabled, just continue and check remaining associations
                continue;
            }

            switch (apci)
            {
                case APCI_GROUP_VALUE_WRITE_PDU:
                    // Check if write is enabled
                    if ((objConf & COMCONF_WRITE) == COMCONF_WRITE)
                        processGroupWriteTelegram(objno, tel); // set update flag and update value of object
                    break;

                case APCI_GROUP_VALUE_RESPONSE_PDU:
                    // Check if update is enabled
                    if ((objConf & COMCONF_UPDATE) == COMCONF_UPDATE)
                        processGroupWriteTelegram(objno, tel); // set update flag and update value of object
                    break;

                case APCI_GROUP_VALUE_READ_PDU:
                    // Check if read is enabled
                    if ((objConf & COMCONF_READ) == COMCONF_READ)
                        // we received read-request from bus - so send response back and search for more associations
                        sendGroupWriteTelegram(objno, addr, true); // send write to the bus and update all associated local objects
                    break;

                default:
                    // this should never happen
                    IF_DEBUG(fatalError(););
            }
        }
    }
}

uint8_t* ComObjectsBCU1::objectConfigTable() // stored in eeprom
{
    uint16_t commsTabPtr = ((BcuDefault*)bcu)->userEeprom->commsTabPtr();
    if (commsTabPtr == 0)
    {
        return (nullptr);
    }
    commsTabPtr += ((BcuDefault*)bcu)->userEeprom->startAddr(); // for BCU1 add 0x100

    return ((BcuDefault*)bcu)->userMemoryPtr(commsTabPtr);
}

uint8_t* ComObjectsBCU1::objectFlagsTable() // stored in RAM
{
    const uint8_t* objCfgTablePtr = objectConfigTable();
    if (objCfgTablePtr == 0)
    {
        return (nullptr);
    }
    objCfgTablePtr++; // add 1 to get the RAM-Flags-Table Pointer
    return ((BcuDefault*)bcu)->userMemoryPtr(*objCfgTablePtr);
}

ComConfig ComObjectsBCU1::objectConfig(const int objno)
{
    const ComConfigBCU1* cfg = objectConfigBCU1(objno);
    if (cfg == nullptr)
    {
        static constexpr ComConfig disabledConfig = {0, 0};
        return disabledConfig;
    }
    return cfg->baseConfig;
}

bool ComObjectsBCU1::readObjectConfigTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    const uint16_t commsTabPtr = ((BcuDefault*)bcu)->userEeprom->commsTabPtr();
    if (commsTabPtr == 0)
    {
        return false;
    }
    // for BCU1 add 0x100
    return ((BcuDefault*)bcu)->readUserMemory(((BcuDefault*)bcu)->userEeprom->startAddr() + commsTabPtr + offset, buffer,
                                              length);
}

inline const ComConfigBCU1* ComObjectsBCU1::objectConfigBCU1(const int objno)
{
    const uint8_t* objConfigTable = objectConfigTable();
    if (objConfigTable == nullptr || objno < 0 || objno >= *objConfigTable)
    {
        return (nullptr);
    }
    const auto* eeprom = static_cast<BcuDefault*>(bcu)->userEeprom;
    const uint32_t offset = 1 + sizeof(ComConfigBCU1::DataPtrType) + objno * sizeof(ComConfigBCU1);
    if (eeprom->commsTabPtr() + offset + sizeof(ComConfigBCU1) > eeprom->size())
    {
        return nullptr;
    }
    return reinterpret_cast<const ComConfigBCU1*>(objConfigTable + offset);
}

void ComObjectsBCU1::printObjectConfigTable()
{
#ifdef DUMP_COM_OBJ
    uint16_t comObjTableAddr = ((BcuDefault*)bcu)->userEeprom->commsTabPtr();
    comObjTableAddr += ((BcuDefault*)bcu)->userEeprom->startAddr(); // for BCU1 add 0x100
    serial.println("ObjectConfigTable:");
    serial.println("   address      : 0x", comObjTableAddr, HEX, 4);
    if (comObjTableAddr == 0)
    {
        serial.println("invalid address!");
        return;
    }
    uint8_t* currentTablePosition = ((BcuDefault*)bcu)->userMemoryPtr(comObjTableAddr);
    uint8_t currentSize = *currentTablePosition;
    serial.println("   #com objects : ", currentSize, DEC, 3);
    currentTablePosition++; // 1 byte #com objects
    uint16_t ramFlagsTablePointer;
    ramFlagsTablePointer = *currentTablePosition;

    currentTablePosition++; // 1 byte RAM-Flags-Pointer
    serial.println("   RAM-Flags-Ptr: 0x", ramFlagsTablePointer, HEX, 4);
    for (uint8_t i = 0; i < currentSize; i++)
    {
        uint8_t data;
        data = *currentTablePosition;
        currentTablePosition++; // 1 byte data pointer
        uint8_t config = *currentTablePosition;
        if ((config & COMCONF_VALUE_TYPE) == COMCONF_VALUE_TYPE)
        {
            data += 0x100; // Segment selector KNX Spec. 3.0 3/5/1 4.18.3.1.2.1
        }

        currentTablePosition++; // 1 byte config
        uint8_t type = *currentTablePosition;
        currentTablePosition++; // 1 byte type
        serial.print("#", i, DEC, 3);
        serial.print(": data 0x", data, HEX, 4);
        serial.print(" config (0x", config, HEX, 2);
        serial.print("): ");
        printComObjectConfig(config);
        serial.print(" type: ");
        printComObjectType(type);
        serial.println();
    }
#endif
}
