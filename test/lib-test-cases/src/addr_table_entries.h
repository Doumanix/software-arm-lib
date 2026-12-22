/*
 * Entries of the address tables for the tests of AddrTablesBCU2 and AddrTablesSYSTEMB
 */

#ifndef TEST_LIB_TEST_CASES_ADDR_TABLE_ENTRIES_H_
#define TEST_LIB_TEST_CASES_ADDR_TABLE_ENTRIES_H_

#include <cstdint>

namespace addrTableEntries
{
    /// Writes @p address as entry @p index behind @p firstEntry, high octet first as AddrTables::indexOfAddr() reads it
    inline void putAddress(uint8_t* firstEntry, const int index, const int address)
    {
        firstEntry[index * 2] = static_cast<uint8_t>(address >> 8);
        firstEntry[index * 2 + 1] = static_cast<uint8_t>(address & 255);
    }

    /// Writes @p count into the head @p head of a table of SYSTEM B: 2 octets, high octet first (KNX 03_05_01
    /// 4.16.8.2.4 for the address table, 4.17.5.2.5 for the association table), as AddrTables::tableLength() reads it
    inline void putTableCount(uint8_t* head, const int count)
    {
        head[0] = static_cast<uint8_t>(count >> 8);
        head[1] = static_cast<uint8_t>(count & 255);
    }
} // namespace addrTableEntries

#endif /* TEST_LIB_TEST_CASES_ADDR_TABLE_ENTRIES_H_ */
