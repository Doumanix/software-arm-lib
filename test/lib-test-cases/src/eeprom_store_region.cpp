/*
 * Host tests: the flash region of the EepromPageStore
 *
 * The store is offered on the RP2350 only, the host tests check it with the region of the RP2350 on the emulated
 * flash, like rp2350/eepromStoreRegion.cpp at the end of the persistent storage.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/eib/eepromStoreRegion.h>
#include <sblib/internal/iap.h>
#include <sblib/platform.h>

EepromStoreRegion eepromStoreRegion()
{
    // the last sectors of the flash, the last one is the sector of the legacy user EEPROM
    // (UserEeprom::flashSectorAddress())
    const uint32_t regionSize = EepromStoreRegion::Rp2350Units * EepromStoreRegion::UnitSize;

    EepromStoreRegion region;
    region.start = FLASH_BASE_ADDRESS + iapFlashSize() - regionSize;
    region.unitCount = EepromStoreRegion::Rp2350Units;
    region.unitSize = EepromStoreRegion::UnitSize;
    region.legacyOffset = regionSize - FLASH_SECTOR_SIZE;
    return region;
}
