/*
 * com_objectsSYSTEMB.cpp
 *
 *  Created on: 19.11.2021
 *      Author: dridders
 */

#include <sblib/eib/com_objectsSYSTEMB.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb.h>
#include <sblib/bits.h>
#include <sblib/eib/typesSYSTEMB.h>

#include <algorithm>

int ComObjectsSYSTEMB::objectCount()
{
    // Spec: Resources 4.18.6 Group Object Table - Realization Type 7, the number of group objects has 2 octets
    uint8_t count[TABLE_LENGTH_FIELD_SIZE];
    if (!readObjectConfigTable(0, count, sizeof(count)))
    {
        return 0;
    }
    return makeWord(count[0], count[1]);
}

namespace
{
    /// The second octet of a group object descriptor is the type, see ComObjectsSYSTEMB::objectConfig()
    constexpr uint32_t DESCRIPTOR_TYPE_OCTET = 1;

    /// The ASAP (group object number) and the TSAP (index in the group address table, which is the position of a
    /// group address in it) start at 1, the object number of the application at 0 (KNX 03_05_01 4.17.5.2.5)
    constexpr int ASAP_OFFSET = 1;

    /// Types from BIT_7 up to OBJECT_TYPE_TABLE_END (exclusive) have their size in OBJECT_TYPE_SIZES, the following
    /// ones up to OBJECT_TYPE_ESCAPE (exclusive) have the size of the type minus OBJECT_TYPE_SIZE_OFFSET,
    /// OBJECT_TYPE_ESCAPE has OBJECT_TYPE_ESCAPE_SIZE octets (KNX 03_05_01 4.12.5.2.4.1.4)
    constexpr int OBJECT_TYPE_TABLE_END = 21;
    constexpr int OBJECT_TYPE_ESCAPE = 255;
    constexpr int OBJECT_TYPE_SIZE_OFFSET = 6;
    constexpr int OBJECT_TYPE_ESCAPE_SIZE = 252;

    /**
     * @param type SYSTEM B object type from the group object descriptor
     * @return the size of the value of a group object of this type in octets
     */
    int typeSize(const int type)
    {
        // KNX spec v2.1 3/5/1 p. 178 (section 4.12.5.2.4.1.4)
        // The size of the object types 6...20 in bytes
        static constexpr uint8_t OBJECT_TYPE_SIZES[OBJECT_TYPE_TABLE_END - BIT_7] =
            {1, 1, 2, 3, 4, 6, 8, 10, 14, 5, 7, 9, 11, 12, 13};

        if (type < BIT_7)
        {
            return 1;
        }
        if (type < OBJECT_TYPE_TABLE_END)
        {
            return OBJECT_TYPE_SIZES[type - BIT_7];
        }
        if (type < OBJECT_TYPE_ESCAPE)
        {
            return type - OBJECT_TYPE_SIZE_OFFSET;
        }
        return OBJECT_TYPE_ESCAPE_SIZE;
    }
} // namespace

int ComObjectsSYSTEMB::objectSize(const int objno)
{
    return typeSize(objectType(objno));
}

uint32_t ComObjectsSYSTEMB::objectValueAddr(const int objno)
{
    // The values of the group objects follow each other in the user RAM, there are no value pointers in the table
    uint32_t ramAddr = bcu->userRam->startAddr() + 2;
    uint8_t chunk[sizeof(ComConfigSYSTEMB) * DESCRIPTOR_READ_CHUNK];
    for (int first = 0; first < objno; first += DESCRIPTOR_READ_CHUNK)
    {
        const int count = std::min(DESCRIPTOR_READ_CHUNK, objno - first);
        if (!readObjectConfigTable(TABLE_LENGTH_FIELD_SIZE + first * sizeof(ComConfigSYSTEMB), chunk,
                                   count * sizeof(ComConfigSYSTEMB)))
        {
            // e.g. the chunk reaches behind the user EEPROM: the descriptors in it are read one by one
            for (int i = first; i < first + count; ++i)
            {
                ramAddr += objectSize(i);
            }
            continue;
        }
        for (int i = 0; i < count; ++i)
        {
            ramAddr += typeSize(chunk[sizeof(ComConfigSYSTEMB) * i + DESCRIPTOR_TYPE_OCTET]);
        }
    }
    return ramAddr;
}

uint8_t* ComObjectsSYSTEMB::objectValuePtr(const int objno)
{
    const uint32_t valueAddr = objectValueAddr(objno);

    // The whole value must be in the user RAM. The last octet is not calculated as valueAddr + size - 1,
    // the octets left from valueAddr to the end of the user RAM are compared with the size of the value.
    if (!bcu->userRam->inRange(valueAddr))
    {
        return nullptr;
    }
    const uint32_t octetsLeft = bcu->userRam->endAddr() - valueAddr + 1;
    if (static_cast<uint32_t>(objectSize(objno)) > octetsLeft)
    {
        return nullptr;
    }
    return static_cast<BcuDefault*>(bcu)->userMemoryPtr(valueAddr);
}

/*
 *  A Group read/write Telegram on the bus or a
 *  Telegram transmitt-request (object read/write)from the app was received
 *
 *  From bus: Called from bus::ProcessTelegram function triggered by the BCUbase-loop function.
 *  From app: Called from sendGroupWriteTelegram or sendGroupReadTelegram
 *
 *  Scan the AssociationTable for the received GrpAdr for a valid association to a local object.
 *  A read request is answered once, by the first object of the table that can answer, and on the sending address
 *  of that object (KNX 03_03_07 v02.01.01 3.1.1 p. 12), see sendReadResponse().
 *
 *  In order to avoid an endless loop by updating we need to skip the triggering object from the app.
 *  In case of a received bus request the triggering objectnumber was set to an invalid value (-1).
 *
 *
 *  @return void
 *
 */
void ComObjectsSYSTEMB::processGroupTelegram(const uint16_t addr, const int apci, uint8_t* tel, const int trg_objno)
{
    //
    // Spec: Resources 4.11.4 Group Object Association Table - Realization Type 6
    //
    const int numObjs = objectCount();

    // Convert the group address into the index into the group address table
    const int gapos = bcu->addrTables->indexOfAddr(addr);
    if (gapos < 0)
        return;

    // the association table of SYSTEM B, see TABLE_LENGTH_FIELD_SIZE and ASSOCIATION_TABLE_ENTRY_SIZE
    int assocCount = 0;
    if (!readAssocCount(TABLE_LENGTH_FIELD_SIZE, ASSOCIATION_TABLE_ENTRY_SIZE, assocCount))
    {
        return;
    }

    if (assocCount == 0)
    {
        // The standard association table: the ASAP is the TSAP, which is the index in the group address table. The
        // content of a table that is not loaded is not valid.
        if (isStandardAssociationTable())
        {
            processAssociation(gapos - ASAP_OFFSET, numObjs, apci, tel, trg_objno);
        }
        return;
    }

    // Loop over all entries in the association table, as one group address
    // could be assigned to multiple com-objects. The table is read in chunks, entry i starts behind the length field.
    uint8_t chunk[ASSOCIATION_TABLE_ENTRY_SIZE * AddrTables::TableReadChunk];
    for (int first = 0; first < assocCount; first += AddrTables::TableReadChunk)
    {
        const int entries = std::min(AddrTables::TableReadChunk, assocCount - first);
        if (!bcu->addrTables->readAssocTable(TABLE_LENGTH_FIELD_SIZE + ASSOCIATION_TABLE_ENTRY_SIZE * first, chunk,
                                             ASSOCIATION_TABLE_ENTRY_SIZE * entries))
        {
            return;
        }
        for (int entry = 0; entry < entries; ++entry)
        {
            const uint8_t* assoc = chunk + ASSOCIATION_TABLE_ENTRY_SIZE * entry;
            // Check if grp-address index in assoc table matches the dest grp address index
            if (gapos != makeWord(assoc[0], assoc[1]))
            {
                continue;
            }
            // We found an association for our addr.
            // The association table holds the ASAP, which starts at 1, the object number of the application at 0
            const int objno = makeWord(assoc[2], assoc[3]) - ASAP_OFFSET;
            if (processAssociation(objno, numObjs, apci, tel, trg_objno))
            {
                return; // one response to a read request, the other objects of the address are not asked
            }
        }
    }
}

bool ComObjectsSYSTEMB::isStandardAssociationTable() const
{
    // KNX 03_05_01 4.17.5.2.5: the content of PID_TABLE is valid in the load state Loaded only
    return static_cast<SYSTEMB*>(bcu)->userEeprom->loadState(OBJECT_IDX_ASSOCIATION_TABLE) == LS_LOADED;
}

bool ComObjectsSYSTEMB::processAssociation(const int objno, const int numObjs, const int apci, uint8_t* tel,
                                           const int trg_objno)
{
    if ((objno < 0) || (objno >= numObjs))
    {
        return false; // ASAP not in the group object table
    }
    if (objno == trg_objno)
    {
        return false; // no update of the object triggered by the app
    }

    // same byte as the former configTab[objno] with configTab = &objectConfig(0), both entries have 2 bytes
    const int objConf = objectConfig(objno).config;

    // Check if communication and write are enabled
    const bool writeEnabled = (objConf & COMCONF_WRITE_COMM) == COMCONF_WRITE_COMM;

    if (((apci == APCI_GROUP_VALUE_WRITE_PDU) || (apci == APCI_GROUP_VALUE_RESPONSE_PDU)) && writeEnabled)
    {
        processGroupWriteTelegram(objno, tel); // set update flag and update value of object
        return false;
    }
    if (apci == APCI_GROUP_VALUE_READ_PDU)
    {
        return sendReadResponse(objno, objConf);
    }
    return false;
}

bool ComObjectsSYSTEMB::sendReadResponse(const int objno, const int objConf)
{
    // Check if communication and read are enabled
    if ((objConf & COMCONF_READ_COMM) != COMCONF_READ_COMM)
    {
        return false;
    }

    // The response goes to the sending address of the object, the address of its first association like the write of
    // the object, not to the address of the read request (KNX 03_03_07 v02.01.01 3.1.1 p. 12)
    const int responseAddr = firstObjectAddr(objno);
    if (responseAddr == 0)
    {
        return false;
    }

    // The conditions under which sendGroupWriteTelegram() sends nothing: the value must be in the user RAM and the
    // APDU, the APCI octet and the value, must fit into the frame. A response that is not sent does not count.
    if ((objectValuePtr(objno) == nullptr) || (telegramObjectSize(objno) + 1 > SBLIB_MAX_APDU_LENGTH))
    {
        return false;
    }

    // The own objects on the address of the response are updated by sendGroupWriteTelegram() as after a write
    sendGroupWriteTelegram(objno, responseAddr, true);
    return true;
}

int ComObjectsSYSTEMB::standardGroupAddress(const int objno, const uint16_t addressCount) const
{
    if (!isStandardAssociationTable())
    {
        return 0;
    }

    // The ASAP is the TSAP, which is the index in the group address table. The objno is the number of a group object,
    // so only the end of the group address table limits the mapping.
    const int addressTablePos = objno + ASAP_OFFSET;
    if ((addressTablePos < ASAP_OFFSET) || (addressTablePos > addressCount))
    {
        return 0;
    }
    return readGroupAddress(addressTablePos);
}

int ComObjectsSYSTEMB::readGroupAddress(const int addressTablePos) const
{
    uint8_t addr[ADDRESS_TABLE_ENTRY_SIZE];
    const uint32_t addrOffset = TABLE_LENGTH_FIELD_SIZE + ADDRESS_TABLE_ENTRY_SIZE * (addressTablePos - ASAP_OFFSET);
    if (!bcu->addrTables->readAddrTable(addrOffset, addr, sizeof(addr)))
    {
        return 0;
    }
    return makeWord(addr[0], addr[1]);
}

int ComObjectsSYSTEMB::firstObjectAddr(const int objno) const
{
    // Spec: Resources 4.11.4 Group Object Association Table - Realization Type 6
    uint8_t count[TABLE_LENGTH_FIELD_SIZE];
    if (!bcu->addrTables->readAssocTable(0, count, sizeof(count)))
    {
        return 0;
    }
    const int assocCount = makeWord(count[0], count[1]); // the length field, big endian
    uint16_t addressCount = 0;
    if (!bcu->addrTables->tableLength(addressCount))
    {
        return 0;
    }

    if (assocCount == 0)
    {
        return standardGroupAddress(objno, addressCount);
    }

    // The association table is read in chunks, entry i starts behind the length field
    uint8_t chunk[ASSOCIATION_TABLE_ENTRY_SIZE * AddrTables::TableReadChunk];
    for (int first = 0; first < assocCount; first += AddrTables::TableReadChunk)
    {
        const int entries = std::min(AddrTables::TableReadChunk, assocCount - first);
        if (!bcu->addrTables->readAssocTable(TABLE_LENGTH_FIELD_SIZE + ASSOCIATION_TABLE_ENTRY_SIZE * first, chunk,
                                             ASSOCIATION_TABLE_ENTRY_SIZE * entries))
        {
            return 0;
        }
        for (int entry = 0; entry < entries; ++entry)
        {
            const uint8_t* assoc = chunk + ASSOCIATION_TABLE_ENTRY_SIZE * entry;
            // The association table holds the ASAP, which starts at 1, the object number of the application at 0
            if (makeWord(assoc[2], assoc[3]) != objno + 1)
            {
                continue;
            }

            // The address table has no individual address behind the length field, index 1 is the first group
            // address
            const int addressTablePos = makeWord(assoc[0], assoc[1]);
            if ((addressTablePos < 1) || (addressTablePos > addressCount))
            {
                continue;
            }

            return readGroupAddress(addressTablePos);
        }
    }
    return 0;
}

uint8_t* ComObjectsSYSTEMB::objectConfigTable()
{
    return static_cast<BcuDefault*>(bcu)->userMemoryPtr(static_cast<SYSTEMB*>(bcu)->userEeprom->commsTabAddr());
}

uint8_t* ComObjectsSYSTEMB::objectFlagsTable()
{
    // The group object table has no pointer to the RAM flags, they are placed in the user RAM directly behind the
    // values, one nibble per group object
    const int numObjs = objectCount();
    if (numObjs == 0)
    {
        return nullptr;
    }

    const uint32_t flagsAddr = objectValueAddr(numObjs);
    const uint32_t flagsEnd = flagsAddr + (numObjs + 1) / 2 - 1;
    if (flagsEnd > bcu->userRam->endAddr())
    {
        return nullptr;
    }
    return static_cast<BcuDefault*>(bcu)->userMemoryPtr(flagsAddr);
}

ComConfig ComObjectsSYSTEMB::objectConfig(const int objno)
{
    // the descriptors follow the number of group objects, 2 octets each: the flags, then the type
    ComConfig config {0, 0};
    uint8_t bytes[sizeof(ComConfigSYSTEMB)];
    if (readObjectConfigTable(TABLE_LENGTH_FIELD_SIZE + objno * sizeof(ComConfigSYSTEMB), bytes, sizeof(bytes)))
    {
        config.config = bytes[0];
        config.type = bytes[1];
    }
    return config;
}

bool ComObjectsSYSTEMB::valueReadOnInitialisation(const int objno)
{
    if ((objno < 0) || (objno >= objectCount()))
    {
        return false;
    }
    return (objectConfig(objno).config & COMCONF_SYSTEMB_VALUE_READ_INIT) != 0;
}

void ComObjectsSYSTEMB::requestValueReadOnInit()
{
    const int numObjs = objectCount();
    for (int objno = 0; objno < numObjs; ++objno)
    {
        if (valueReadOnInitialisation(objno))
        {
            requestObjectRead(objno);
        }
    }
}

bool ComObjectsSYSTEMB::readObjectConfigTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    return static_cast<BcuDefault*>(bcu)->readUserMemory(
        static_cast<SYSTEMB*>(bcu)->userEeprom->commsTabAddr() + offset, buffer, length);
}
