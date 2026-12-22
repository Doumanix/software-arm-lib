/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_ADDR_TABLES_H_
#define SBLIB_KNX_ADDR_TABLES_H_

#include <cstdint>
#include <sblib/types.h>

class AddrTables
{
public:
    /**
     * Number of table entries read at once when searching the address or association table.
     * Bigger values need more stack, smaller ones more read calls (with an external EEPROM one transaction each).
     */
    static constexpr int TableReadChunk = 16;

    virtual ~AddrTables() = default;

    /**
     * Get the index of a group address in the address table.
     *
     * @param addr - the address to find.
     * @return The index of the address, 1 for the first group address; -1 if not found.
     *
     * @brief The address table holds the configured group addresses, with BCU1 and BCU2 behind our own physical
     * address. This function only scans the group addresses. It reads the table through @ref readAddrTable in
     * chunks of @ref TableReadChunk entries. A table that runs over the end of the user memory finds nothing, also
     * not in the chunks before the end.
     */
    virtual int indexOfAddr(int addr);

    /**
     * Read a part of the association table, without a pointer into the memory.
     *
     * @param offset Offset of the first byte to read, 0 is the number of entries.
     * @param buffer Buffer of at least @p length bytes, provided by the caller.
     * @param length Number of bytes to read.
     * @return true if the bytes were read, false if there is no table or the bytes are outside of the user memory.
     */
    [[nodiscard]] virtual bool readAssocTable(uint32_t offset, uint8_t* buffer, uint32_t length) = 0;

    /**
     * Read a part of the address table, without a pointer into the memory.
     *
     * @param offset Offset of the first byte to read, 0 is the number of entries.
     * @param buffer Buffer of at least @p length bytes, provided by the caller.
     * @param length Number of bytes to read.
     * @return true if the bytes were read, false if there is no table or the bytes are outside of the user memory.
     */
    [[nodiscard]] virtual bool readAddrTable(uint32_t offset, uint8_t* buffer, uint32_t length) = 0;

    /**
     * @brief Get the length of the address table.
     * @param length Set to the number of entries: with BCU1 and BCU2 including our own address (KNX 03_05_01
     *               4.16.3.3.1), with SYSTEM B the number of group addresses (KNX 03_05_01 4.16.8.2.4). Unchanged if
     *               there is no table.
     * @return true if the table lies in the user memory, false if there is no table.
     */
    [[nodiscard]] virtual bool tableLength(uint16_t& length);

protected:
    /** Table of BCU1 and BCU2: 1 octet length, the first entry is our own physical address. */
    AddrTables() : AddrTables(1, 1) {}

    /**
     * @param aLengthOctets      Size of the length field at the start of the table: 1 octet (BCU1, BCU2), 2 octets
     *                           (SYSTEM B, KNX 03_05_01 4.16.8.2.4).
     * @param aOwnAddressEntries 1 if the first entry behind the length field is our own physical address (BCU1, BCU2,
     *                           KNX 03_05_01 4.16.3.3.1), 0 if the table holds only group addresses (SYSTEM B).
     */
    AddrTables(const uint8_t aLengthOctets, const uint8_t aOwnAddressEntries) :
        lengthOctets(aLengthOctets),
        ownAddressEntries(aOwnAddressEntries)
    {}

    /** @return Index of the last group address of a table of length @p length, less than 1 if there is none */
    [[nodiscard]] int lastGroupAddressIndex(const uint16_t length) const { return length - ownAddressEntries; }

    /** @return Offset of the group address @p index (1 for the first one) in the address table */
    [[nodiscard]] uint32_t groupAddressOffset(const int index) const
    {
        return lengthOctets + 2 * (ownAddressEntries + index - 1);
    }

private:
    uint8_t lengthOctets;      //!< Size of the length field, the entries follow it
    uint8_t ownAddressEntries; //!< Entries in front of the first group address (our own physical address)
};

#endif /* SBLIB_KNX_ADDR_TABLES_H_ */
