/*
 *  eepromStoreRegion.cpp - Flash region of the EepromPageStore, LPC11xx.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <sblib/eib/eepromStoreRegion.h>

#include <sblib/internal/iap.h>
#include <sblib/platform.h>

EepromStoreRegion eepromStoreRegion()
{
    // the sector of the legacy user EEPROM (UserEeprom::flashSectorAddress()), one unit per flash page
    EepromStoreRegion region;
    region.start = FLASH_BASE_ADDRESS + iapFlashSize() - FLASH_SECTOR_SIZE;
    region.unitCount = FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE;
    region.unitSize = FLASH_PAGE_SIZE;
    region.legacyOffset = 0;
    return region;
}
