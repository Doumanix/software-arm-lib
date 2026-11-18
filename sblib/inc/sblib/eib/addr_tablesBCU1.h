/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_ADDR_TABLES_BCU1_H_
#define SBLIB_KNX_ADDR_TABLES_BCU1_H_

#include <sblib/eib/addr_tables.h>
#include <sblib/eib/userEeprom.h>

class AddrTablesBCU1 : public AddrTables
{
public:
    explicit AddrTablesBCU1(UserEeprom* aUserEeprom) : userEeprom(aUserEeprom) {}
    ~AddrTablesBCU1() override = default;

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
     * @brief Get total number of address entries.
     * @details Reads the size field of the user EEPROM directly, without @ref readAddrTable. The bus interrupt calls it.
     * @return Total number of address entries including own address.
     */
    uint16_t addrCount() override;

private:
    UserEeprom* userEeprom;
};

#endif /* SBLIB_KNX_ADDR_TABLES_BCU1_H_ */
