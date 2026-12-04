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

    [[nodiscard]] bool readAssocTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;

    /**
     * @brief Read a part of the address table, see @ref AddrTables::readAddrTable.
     * @details The table ends in front of the checksum of the EEPROM (@ref UserEepromBCU1::addrTableSize), so it
     *          holds at most 116 entries. Bytes behind the table are not read.
     */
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
