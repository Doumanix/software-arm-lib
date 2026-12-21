/*
 * addr_tablesSYSTEMB.cpp
 *
 *  Created on: 20.11.2021
 *      Author: dridders
 */

#include <sblib/eib/addr_tablesSYSTEMB.h>
#include <sblib/eib/systemb.h>
#include <sblib/bits.h>
#include <sblib/eib/typesSYSTEMB.h>

AddrTablesSYSTEMB::AddrTablesSYSTEMB(SYSTEMB* bcuInstance) :
    AddrTablesMASK0701(bcuInstance, TABLE_LENGTH_FIELD_SIZE, ADDRESS_TABLE_OWN_ADDRESS_ENTRIES),
    bcu(bcuInstance)
{}

int AddrTablesSYSTEMB::indexOfAddr(const int addr)
{
    if (searchUserEepromOnly)
    {
        // Only a table completely in the user EEPROM, then the search below doesn't reach the extension
        uint16_t length = 0;
        uint8_t lastByte = 0;
        if (!tableLength(length))
        {
            return -1;
        }

        const uint32_t tableEnd = bcu->userEeprom->addrTabAddr() + TABLE_LENGTH_FIELD_SIZE +
                                  ADDRESS_TABLE_ENTRY_SIZE * length; // behind the last entry
        if (!bcu->userEeprom->read(tableEnd - 1, &lastByte, 1))
        {
            return -1;
        }
    }
    return AddrTablesBCU2::indexOfAddr(addr); // the RAM copy with a MemMapper, see there
}

bool AddrTablesSYSTEMB::tableLength(uint16_t& length)
{
    if (!searchUserEepromOnly)
    {
        return AddrTablesBCU2::tableLength(length);
    }
    uint8_t count[TABLE_LENGTH_FIELD_SIZE];
    if (!bcu->userEeprom->read(bcu->userEeprom->addrTabAddr(), count, TABLE_LENGTH_FIELD_SIZE))
    {
        return false;
    }
    length = makeWord(count[0], count[1]); // big endian
    return true;
}

void AddrTablesSYSTEMB::extensionUnreadableInInterrupt()
{
    searchUserEepromOnly = true;
}

bool AddrTablesSYSTEMB::readAssocTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    const auto* const userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
    return readTable(userEeprom->assocTabAddr(), userEeprom->allocationSize(OBJECT_IDX_ASSOCIATION_TABLE - 1),
                     ASSOCIATION_TABLE_ENTRY_SIZE, offset, buffer, length);
}

bool AddrTablesSYSTEMB::readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    const auto* const userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
    return readTable(userEeprom->addrTabAddr(), userEeprom->allocationSize(OBJECT_IDX_ADDRESS_TABLE - 1),
                     ADDRESS_TABLE_ENTRY_SIZE, offset, buffer, length);
}

bool AddrTablesSYSTEMB::readTable(const uint16_t tableStart, const uint32_t allocationSize, const uint32_t entrySize,
                                  const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    if (tableStart == 0)
    {
        return false; // no table
    }

    uint8_t count[TABLE_LENGTH_FIELD_SIZE];
    if (!readMemory(tableStart, count, TABLE_LENGTH_FIELD_SIZE))
    {
        return false;
    }

    uint32_t tableSize = TABLE_LENGTH_FIELD_SIZE + entrySize * makeWord(count[0], count[1]);
    if ((allocationSize != 0) && (tableSize > allocationSize))
    {
        tableSize = allocationSize; // the head names more entries than the segment holds
    }
    if ((offset > tableSize) || (length > tableSize - offset))
    {
        return false;
    }
    return readMemory(tableStart + offset, buffer, length);
}

bool AddrTablesSYSTEMB::readMemory(const uint32_t address, uint8_t* buffer, const uint32_t length) const
{
    if (readsOnlyUserMemory())
    {
        return bcu->BcuDefault::readUserMemory(address, buffer, length);
    }
    return bcu->readUserMemory(address, buffer, length);
}
