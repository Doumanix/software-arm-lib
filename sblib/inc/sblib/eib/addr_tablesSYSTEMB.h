/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *  Copyright (c) 2026 Doumanix <doumanix@gmx.de>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_ADDR_TABLES_SYSTEMB_H_
#define SBLIB_KNX_ADDR_TABLES_SYSTEMB_H_

#include <sblib/eib/addr_tablesMASK0701.h>

class SYSTEMB;

class AddrTablesSYSTEMB : public AddrTablesMASK0701
{
public:
    explicit AddrTablesSYSTEMB(SYSTEMB* bcuInstance) : AddrTablesMASK0701((MASK0701*)bcuInstance), bcu(bcuInstance) {}

    /**
     * Get the index of a group address in the address table.
     *
     * @param addr - the address to find.
     * @return The index of the address, -1 if not found. 0 if the table has count 0, which
     * accepts all group addresses (03_05_01 4.16.8.2.4); such an address has no association.
     *
     * @brief The address table starts with a 16 bit count followed by the
     * configured group addresses. The index of the first group address is 1.
     */
    int indexOfAddr(int addr) override;

    /**
     * Get the number of group addresses
     * @return The big endian 16 bit count from the first two bytes of the table
     *
     * @brief The SYSTEMB address table does not contain the individual address.
     */
    uint16_t addrCount() override;

    /**
     * Read a part of the association table, without a pointer into the memory.
     *
     * @param offset Offset of the first byte to read, 0 is the 2 octet count (big endian). Entry i (from 0) starts at
     *               offset 2 + 4 * i: 2 octets address table index, 2 octets ASAP, both big endian.
     * @param buffer Buffer of at least @p length bytes, provided by the caller.
     * @param length Number of bytes to read.
     * @return true if the bytes were read, false if there is no table, the bytes are outside of the user memory or
     *         behind the last entry of the table.
     */
    [[nodiscard]] bool readAssocTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;

    /**
     * Read a part of the address table, without a pointer into the memory.
     *
     * @param offset Offset of the first byte to read, 0 is the 2 octet count (big endian). Group address i (from 1)
     *               starts at offset 2 * i, the table holds no individual address.
     * @param buffer Buffer of at least @p length bytes, provided by the caller.
     * @param length Number of bytes to read.
     * @return true if the bytes were read, false if there is no table, the bytes are outside of the user memory or
     *         behind the last entry of the table.
     */
    [[nodiscard]] bool readAddrTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;

private:
    /**
     * Read a part of a table with a 2 octet count (big endian) followed by entries of @p entrySize octets.
     *
     * @param tableStart   Virtual address of the table.
     * @param entrySize    Size of one entry in octets.
     * @param offset       Offset of the first byte to read, 0 is the count.
     * @param buffer       Buffer of at least @p length bytes, provided by the caller.
     * @param length       Number of bytes to read.
     * @return true if the bytes were read, false if they are outside of the user memory or behind the last entry.
     */
    bool readTable(uint16_t tableStart, uint32_t entrySize, uint32_t offset, uint8_t* buffer, uint32_t length);

    SYSTEMB* bcu;
};

#endif /* SBLIB_KNX_ADDR_TABLES_SYSTEMB_H_ */
