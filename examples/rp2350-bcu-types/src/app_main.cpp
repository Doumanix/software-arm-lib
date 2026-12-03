/*
 * rp2350-bcu-types - link check of the BCU types BCU2, MASK0701, MASK0705 and SYSTEMB on the RP2350.
 *
 * One firmware per BCU type, selected by the macro BCU_TYPE_BCU2, BCU_TYPE_MASK0701,
 * BCU_TYPE_MASK0705 or BCU_TYPE_SYSTEMB (see CMakeLists.txt). BCU_TYPE_MASK0701_STORE is a MASK0701
 * with the user EEPROM in the power fail safe store (UserEepromStore) instead of the RAM mirror.
 * Uses the main() of the sblib:
 * setup() creates the BCU and calls begin(), then bcu.loop() and loop() or loop_noapp().
 * No communication objects are used.
 *
 * MASK0701, MASK0705 and SYSTEMB also get a MemMapper. It uses the persistent storage at the
 * end of the flash (linker/rp2350_storage.ld) in front of the region of the EepromPageStore,
 * which holds the UserEeprom, and maps 0x300 bytes behind the UserEeprom range.
 *
 * PIN_RUN blinks slowly while the application runs, fast otherwise.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#if defined(BCU_TYPE_BCU2)
#   include "sblib/eibBCU2.h"
#elif defined(BCU_TYPE_MASK0701)
#   include "sblib/eibMASK0701.h"
#elif defined(BCU_TYPE_MASK0705)
#   include "sblib/eibMASK0705.h"
#elif defined(BCU_TYPE_SYSTEMB)
#   include "sblib/eibSYSTEMB.h"
#elif defined(BCU_TYPE_MASK0701_STORE)
#   include "sblib/eibMASK0701.h"
#   include "sblib/eib/userEepromStore.h"
#else
#   error "No BCU type macro defined"
#endif

#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "sblib/timeout.h"

#if !defined(BCU_TYPE_BCU2)
#   include "sblib/eib/eepromStoreRegion.h"
#   include "sblib/mem_mapper.h"
#   include "sblib/platform.h"
#endif

constexpr int Manufacturer = 0x4c; // Selfbus test manufacturer
constexpr int DeviceType = 0x0001;
constexpr int AppVersion = 1;

#if defined(BCU_TYPE_BCU2)
BCU2 bcu = BCU2();
#elif defined(BCU_TYPE_MASK0701)
MASK0701 bcu = MASK0701();
#elif defined(BCU_TYPE_MASK0705)
MASK0705 bcu = MASK0705();
#elif defined(BCU_TYPE_SYSTEMB)
SYSTEMB bcu = SYSTEMB();
#elif defined(BCU_TYPE_MASK0701_STORE)
// Takes the RAM mirror of the last sector (UserEeprom::flashSize() of MASK0701) over on the first start
static UserEepromStore userEepromStore(UserEepromMASK0701::SIZE, FLASH_SECTOR_SIZE);
MASK0701 bcu = MASK0701(&userEepromStore);
#endif

static Timeout blinkTimeout;

#if !defined(BCU_TYPE_BCU2)
// Persistent storage, defined in linker/rp2350_storage.ld
extern "C" uint8_t __sblib_storage_start[];

constexpr uint32_t MappedSize = 0x300; // bytes mapped behind the UserEeprom range

/**
 * @brief Set up a MemMapper in the persistent storage in front of the region of the EepromPageStore.
 */
static void setupMemMapper()
{
    const EepromStoreRegion storeRegion = eepromStoreRegion();
    if (storeRegion.unitCount == 0 || storeRegion.start <= __sblib_storage_start)
    {
        fatalError(); // no room for a MemMapper in front of the region of the EepromPageStore
    }

    const uint32_t base = static_cast<uint32_t>(__sblib_storage_start - FLASH_BASE_ADDRESS);
    static MemMapper memMapper(base, static_cast<uint32_t>(storeRegion.start - __sblib_storage_start));
    bcu.setMemMapper(&memMapper);
    const uint32_t mappedStart = bcu.userEeprom->startAddr() + bcu.userEeprom->size();
    if (memMapper.addRange(mappedStart, MappedSize) != MemMapper::Error::Success)
    {
        fatalError();
    }
}
#endif

static void blink(const unsigned int periodMs)
{
    if (blinkTimeout.expired())
    {
        digitalWrite(PIN_RUN, !digitalRead(PIN_RUN));
        blinkTimeout.start(periodMs);
    }
}

BcuBase* setup()
{
    pinMode(PIN_RUN, OUTPUT);
    bcu.begin(Manufacturer, DeviceType, AppVersion);
#if !defined(BCU_TYPE_BCU2)
    setupMemMapper();
#endif
    blinkTimeout.start(1);
    return &bcu;
}

void loop()
{
    blink(1000);
}

void loop_noapp()
{
    blink(200);
}
