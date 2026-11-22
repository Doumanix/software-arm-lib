/**************************************************************************//**
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX
 * @ingroup SBLIB_MAIN_GROUP
 * @brief
 * @details
 *
 *
 * @{
 *
 * @file   userEepromStore.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_KNX_USEREEPROM_STORE_H_
#define SBLIB_KNX_USEREEPROM_STORE_H_

#include "sblib/eib/eepromPageStore.h"
#include "sblib/eib/eepromStoreRegion.h"
#include "sblib/eib/userEepromBackend.h"
#include "sblib/platform.h"

/**
 * User EEPROM in the power fail safe @ref EepromPageStore, in the flash region of the platform
 * (@ref eepromStoreRegion()).
 *
 * @details Saves the RAM mirror like @ref UserEepromFlash, but a power loss never loses written data: every logical
 *          page reads either its old or its new content (@ref EepromPageStore). One unit of the region is kept in RAM
 *          (LPC11xx: a flash page of 256 bytes, RP2350: a sector of 4096 bytes).
 *          - Start: @ref begin looks for the directory of the store. Without one it takes over the RAM mirror of
 *            @ref UserEeprom (copies of @p legacyCopySize bytes in the sector of the user EEPROM), so an update keeps
 *            the ETS programming. The format of @ref UserEepromFlash with a page size below the copy size is not
 *            taken over, a change from it loses the programming. Before @ref begin nothing may be read.
 *          - Writing: into the RAM page. Writing to another logical page commits the changed RAM page first (four
 *            flash steps, the bus is paused by the @ref FlashGuard). Writing bytes that don't change anything starts
 *            no commit.
 *          - @ref flush commits the RAM page synchronously, the bus is paused by the caller: every flush of the
 *            user EEPROM goes through @ref BcuDefault::flushUserMemory.
 *          - Reading: not in an interrupt (@ref readableInInterrupt is false), the group addresses are kept in RAM.
 *
 *          The store replaces @ref UserEepromFlash, both use the last flash sector on the LPC11xx. An extension of the
 *          user memory (@ref UserMemoryExtension) stays with @ref UserEepromFlash.
 *
 * @warning If committing the RAM page fails on a change of the page, @ref fatalError() is called: the RAM page is
 *          needed for the new page and the error can't be reported.
 * @note After a failed commit the store stays in @ref EepromPageStore::State::Fail until @ref reload or a restart:
 *       @ref failed is true, writes change nothing and @ref flush reports false. @ref BcuDefault doesn't call
 *       @ref reload (it would lose the changes in RAM), its @ref BcuDefault::loop gives up after a few attempts.
 */
class UserEepromStore : public UserEepromBackend
{
public:
    /**
     * @param size           Size of the user EEPROM in bytes
     * @param legacyCopySize Size of a copy of the RAM mirror (@ref UserEeprom::flashSize, MASK0701: 4096) to take
     *                       over on the first start, 0 for none
     */
    UserEepromStore(uint32_t size, uint32_t legacyCopySize);

    /** Looks for the directory of the store or takes over the RAM mirror (may program the flash). */
    void begin() override;

    void read(uint32_t offset, uint8_t* buffer, uint32_t length) const override;

    /**
     * @copydoc UserEepromBackend::write
     * @warning Calls @ref fatalError() if committing the RAM page fails on a change of the page.
     * @note In @ref EepromPageStore::State::Fail nothing is written and no change is reported (see @ref failed), so
     *       a write doesn't start a new series of flushes (@ref BcuDefault::flushUserMemoryFromLoop).
     */
    bool write(uint32_t offset, const uint8_t* buffer, uint32_t length) override;

    /** @copydoc UserEepromBackend::flush */
    bool flush() override;

    /** Discards the RAM page and starts the store again, like @ref begin. */
    void reload() override;

    /** @return true while a commit runs, never in @ref EepromPageStore::State::Fail */
    [[nodiscard]] bool busy() const override;

    /** Does the next flash step of a running commit, with the bus paused. */
    void loop() override;

    /** @return The store, for diagnosis and tests. */
    [[nodiscard]] const EepromPageStore& pageStore() const { return store; }

#if defined(SBLIB_PLATFORM_RP2350)
    static constexpr uint32_t PageSize = FLASH_SECTOR_SIZE; //!< unit of the region, RP2350: sector erase only
#else
    static constexpr uint32_t PageSize = FLASH_PAGE_SIZE; //!< unit of the region, LPC11xx: page erase
#endif

private:
    UserEepromStore(uint32_t size, uint32_t legacyCopySize, const EepromStoreRegion& region);

    /** Commits the RAM page before another page is loaded, calls @ref fatalError() if that fails. */
    void commitBeforeChange();

    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t page[PageSize] {}; //!< RAM page of the store
    EepromPageStore store;
    const uint32_t legacySize;   //!< see @ref UserEepromStore()
    const uint32_t legacyOffset; //!< offset of the legacy sector in the region
};

#endif /* SBLIB_KNX_USEREEPROM_STORE_H_ */
/** @}*/
