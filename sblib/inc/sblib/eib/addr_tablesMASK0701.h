/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_ADDR_TABLES_MASK0701_H_
#define SBLIB_KNX_ADDR_TABLES_MASK0701_H_

#include <sblib/eib/addr_tablesBCU2.h>

class MASK0701;
class BCU2;

class AddrTablesMASK0701 : public AddrTablesBCU2
{
public:
    explicit AddrTablesMASK0701(MASK0701* bcuInstance) : AddrTablesBCU2((BCU2*)bcuInstance) {}

protected:
    /** For a table with another layout, see @ref AddrTables::AddrTables(uint8_t, uint8_t). */
    AddrTablesMASK0701(MASK0701* bcuInstance, const uint8_t lengthOctets, const uint8_t ownAddressEntries) :
        AddrTablesBCU2((BCU2*)bcuInstance, lengthOctets, ownAddressEntries)
    {}
};

#endif /* SBLIB_KNX_ADDR_TABLES_MASK0701_H_ */
