/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_ADDR_TABLES_BCU2_H_
#define SBLIB_KNX_ADDR_TABLES_BCU2_H_

#include <sblib/eib/addr_tables.h>

class BCU2;

class AddrTablesBCU2 : public AddrTables ///\todo derive from AddrTablesBCU1, to get rid of indexOfAddr(int addr)
{
public:
    explicit AddrTablesBCU2(BCU2* bcuInstance) : bcu(bcuInstance) {}

    /**
     * Get the index of a group address in the address table.
     *
     * @param addr - the address to find.
     * @return The index of the address, -1 if not found.
     *
     * @brief The address table contains the configured group addresses and our
     * own physical address. This function skips the own physical address and
     * only scans the group addresses.
     */
    int indexOfAddr(int addr) override;

    /**
     * Get the address table. The address table contains the configured group addresses
     * and our own physical address.
     *
     * @return The pointer to the address table.
     *
     * @brief The first byte of the table contains the number of entries. The rest of
     * the table consists of the addresses: 2 bytes per address.
     */
    uint8_t* addrTable() override;

    /**
     * Get the association table. The association table connects group addresses
     * with communication objects.
     *
     * @return The pointer to the association table.
     *
     * @brief The first byte of the table contains the number of entries. The rest of
     * the table consists of the associations - 2 bytes per association:
     * 1 byte addr-table index, 1 byte com-object number.
     */
    uint8_t* assocTable() override;

    [[nodiscard]] bool readAssocTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;

    [[nodiscard]] bool readAddrTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;

    /**
     * @brief Write a part of the address table, without a pointer into the memory.
     * @param offset Offset of the first byte to write, 0 is the number of entries.
     * @param buffer Bytes to write, at least @p length bytes.
     * @param length Number of bytes to write.
     * @return true if the bytes were written, false if they are outside of the user memory.
     * @note Marks the user EEPROM as modified only if a byte really changes, see @ref UserEeprom::writeBlock.
     */
    bool writeAddrTable(uint32_t offset, const uint8_t* buffer, uint32_t length);

    /**
     * Get total number of address entries
     * @return Total number of address entries including own address
     */
    uint16_t addrCount() override;

protected:
    /** @return The virtual address stored in a table pointer of the user EEPROM, low byte first. */
    static uint16_t tableAddress(const uint16_t& tablePointer);

private:
    BCU2* bcu;
};

#endif /* SBLIB_KNX_ADDR_TABLES_BCU2_H_ */
