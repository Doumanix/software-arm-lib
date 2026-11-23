/**
 * Flash region of the EepromPageStore, per platform
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef SBLIB_EIB_EEPROMSTOREREGION_H_
#define SBLIB_EIB_EEPROMSTOREREGION_H_

#include <cstdint>

/**
 * @brief Where the EepromPageStore lives in the flash: the parameters for its constructor and for begin().
 *
 * @details LPC1115: the last flash sector, 16 units of FLASH_PAGE_SIZE (page erase, command 59). The region is the
 *          sector of the legacy user EEPROM.
 *          RP2350: the last EepromStoreRegion::Rp2350Units sectors of the persistent storage (at the end of the
 *          flash, SBLIB_RP2350_STORAGE_SIZE), units of FLASH_SECTOR_SIZE (the RP2350 erases whole sectors only).
 *          The last unit is the legacy user EEPROM sector.
 */
struct EepromStoreRegion
{
    /** N = 5: L + 1 + 2 units for MASK0701/SYSTEMB and BCU2 (L = 1) plus one spare, so the store survives one
     *  bad unit and one transient error per phase. The only source of this number: sblib/CMakeLists.txt reads it
     *  from this line and stops the configuration if SBLIB_RP2350_STORAGE_SIZE has no room for the region. */
    static constexpr uint8_t Rp2350Units = 5;

    uint8_t* start;        //!< first byte of the region, aligned to @ref unitSize
    uint8_t unitCount;     //!< N, number of erase units, 0 if the platform has no room for the region
    uint32_t unitSize;     //!< E, FLASH_PAGE_SIZE or FLASH_SECTOR_SIZE
    uint32_t legacyOffset; //!< offset of the legacy user EEPROM sector in the region (EepromPageStore::begin())
};

/** @brief The region of the platform the library is built for. */
EepromStoreRegion eepromStoreRegion();

#endif /* SBLIB_EIB_EEPROMSTOREREGION_H_ */
