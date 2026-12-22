/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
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
    /** The address table has a length field of 2 octets and no individual address (KNX 03_05_01 4.16.8.2.4). */
    explicit AddrTablesSYSTEMB(SYSTEMB* bcuInstance);

    /**
     * @brief Get the index of a group address in the address table, see @ref AddrTables::indexOfAddr.
     * @details The index of the first group address is 1. Searches like @ref AddrTablesBCU2::indexOfAddr: with a
     *          @ref MemMapper only the user EEPROM and the user RAM, a table outside of them in the RAM copy of the
     *          group addresses in the layout of SYSTEM B (@ref AddrTablesBCU2::memMapperUnreadableInInterrupt). With
     *          an extension the bus interrupt can't read (@ref extensionUnreadableInInterrupt) only a table in the
     *          user EEPROM: a table that runs over its end into the extension finds nothing, like a table over the
     *          end of the user memory.
     */
    int indexOfAddr(int addr) override;

    /**
     * @brief Get the number of group addresses, see @ref AddrTables::tableLength.
     * @details The 2 octets count of the table, without the individual address. Read like @ref indexOfAddr; with an
     *          extension the bus interrupt can't read only from the user EEPROM, a count outside of it is no table.
     */
    [[nodiscard]] bool tableLength(uint16_t& length) override;

    /**
     * @brief SYSTEM B keeps no RAM copy of the group addresses for the extension: from now on @ref indexOfAddr and
     *        @ref tableLength read only the user EEPROM. @ref readAddrTable and @ref readAssocTable still read the
     *        whole user memory.
     */
    void extensionUnreadableInInterrupt() override;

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
     * @param tableStart   Virtual address of the table, 0 is no table: no memory is allocated (KNX 03_05_03 3.5.1.2,
     *                     03_05_01 4.20.3.3.6), also if a MemMapper or an extension of the user memory covers the
     *                     address 0.
     * @param allocationSize Size of the allocated segment of the table, a table is read no further than this; 0 if the
     *                     table has none, then only its count limits it.
     * @param entrySize    Size of one entry in octets.
     * @param offset       Offset of the first byte to read, 0 is the count.
     * @param buffer       Buffer of at least @p length bytes, provided by the caller.
     * @param length       Number of bytes to read.
     * @return true if the bytes were read, false if there is no table or they are outside of the user memory or
     *         behind the last entry or the allocated segment.
     */
    bool readTable(uint16_t tableStart, uint32_t allocationSize, uint32_t entrySize, uint32_t offset, uint8_t* buffer,
                   uint32_t length);

    /**
     * Read bytes of the user memory by virtual address: only the user EEPROM and the user RAM while the search reads
     * only those (@ref readsOnlyUserMemory), else also an extension or the @ref MemMapper (@ref BCU2::readUserMemory).
     *
     * @return true if all bytes were read
     */
    bool readMemory(uint32_t address, uint8_t* buffer, uint32_t length) const;

    SYSTEMB* bcu;
    bool searchUserEepromOnly = false; //!< Set by @ref extensionUnreadableInInterrupt
};

#endif /* SBLIB_KNX_ADDR_TABLES_SYSTEMB_H_ */
