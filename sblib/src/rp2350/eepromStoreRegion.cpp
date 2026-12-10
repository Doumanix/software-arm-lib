/*
 *  eepromStoreRegion.cpp - Flash region of the EepromPageStore, RP2350.
 *
 *  The region is the end of the persistent storage (linker symbols __sblib_storage_start/__sblib_storage_end,
 *  see linker/rp2350_storage.ld), so every access of the store passes the checks of rp2350/iap.cpp.
 *  The last sector of the storage is the sector of the legacy user EEPROM (UserEeprom::flashSectorAddress()).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <sblib/eib/eepromStoreRegion.h>

#include <sblib/platform.h>

extern "C" uint8_t __sblib_storage_start[];
extern "C" uint8_t __sblib_storage_end[];

// The store erases a unit with iapEraseSector() (EepromPageStore::eraseUnit() for E = FLASH_SECTOR_SIZE, never
// iapErasePage(), whose read-erase-write of a sector is not power fail safe) and programs a whole unit with one
// iapProgram(). rp2350/iap.cpp accepts that if the unit is a sector, so a multiple of FLASH_PAGE_SIZE, and the RAM
// page of the store is aligned to FLASH_RAM_BUFFER_ALIGNMENT, which EepromPageStore::begin() checks. The region
// is a whole number of sectors inside the storage, so rp2350/iap.cpp isInStorage() holds for every unit.
static_assert(FLASH_SECTOR_SIZE % FLASH_PAGE_SIZE == 0, "a unit is programmed in whole flash pages");
static_assert(FLASH_SECTOR_SIZE % FLASH_RAM_BUFFER_ALIGNMENT == 0, "the RAM page can be aligned to a unit");
static_assert(EepromStoreRegion::Rp2350Units >= 5, "N = 5: survives one bad unit and one transient error per phase");

EepromStoreRegion eepromStoreRegion()
{
    const uint32_t regionSize = EepromStoreRegion::Rp2350Units * EepromStoreRegion::UnitSize;
    const uint32_t storageSize = static_cast<uint32_t>(__sblib_storage_end - __sblib_storage_start);

    EepromStoreRegion region;
    region.unitSize = EepromStoreRegion::UnitSize;
    region.legacyOffset = regionSize - FLASH_SECTOR_SIZE;
    if (storageSize < regionSize)
    {
        region.start = __sblib_storage_start;
        region.unitCount = 0;
        return region;
    }
    region.start = __sblib_storage_end - regionSize;
    region.unitCount = EepromStoreRegion::Rp2350Units;
    return region;
}
