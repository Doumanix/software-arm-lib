/*
 * Helpers shared by the tests of the group address reception in the bus interrupt with a Mask0701Fixture
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_GROUP_ADDRESS_HELPERS_H_
#define TEST_SBLIB_KNX_GROUP_ADDRESS_HELPERS_H_

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <sblib/eib/addr_tablesBCU2.h>

#include <cstdint>

namespace group_addresses
{
using Data = mask07xx::Data;

/** Loads the address table @p table at @p address over the load state machine, like Mask0701Fixture::downloadTables */
inline void loadAddressTable(Mask0701Fixture& f, const Data& table,
                             const uint16_t address = Mask0701Fixture::ADDR_TABLE)
{
    f.loadControlMem(OT_ADDR_TABLE, LC_START_LOADING);
    f.allocTaskSegmentMem(OT_ADDR_TABLE, address);
    f.memoryWriteChunked(address, table);
    f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
    REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    REQUIRE(f.bcu->userEeprom->addrTabAddr() == address);
}

/** Download of the three tables, written to the backend, ready to receive group telegrams */
inline void downloadAndFlush(Mask0701Fixture& f)
{
    f.downloadTables();
    mask07xx::flush(f);
    REQUIRE(f.bcu->applicationRunning());
    f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
}

/** @return true if the bcu uses the RAM copy of the group addresses */
inline bool copyActive(const Mask0701Fixture& f)
{
    return static_cast<AddrTablesBCU2*>(f.bcu->addrTables)->groupAddresses != nullptr;
}

} // namespace group_addresses

#endif /* TEST_SBLIB_KNX_GROUP_ADDRESS_HELPERS_H_ */
