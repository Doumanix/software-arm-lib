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
 * @file   userEepromBackend.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_KNX_USEREEPROM_BACKEND_H_
#define SBLIB_KNX_USEREEPROM_BACKEND_H_

#include <cstdint>

/**
 * Lets a backend stop bus access while it writes the flash outside of @ref UserEepromBackend::flush.
 *
 * @details While the flash is erased or programmed, interrupts are disabled and the bus driver misses edges.
 *          @ref BcuDefault pauses the bus for @ref UserEepromBackend::flush itself; a backend that has to write
 *          in between (e.g. when its cache is full) asks the guard.
 */
class FlashGuard
{
public:
    /** Called before the backend writes the flash. Returns when the bus is paused. */
    virtual void pauseForFlash() = 0;

    /** Called after the backend has written the flash. */
    virtual void resumeAfterFlash() = 0;

protected:
    ~FlashGuard() = default; // not virtual: a guard is never deleted through this interface
};

/**
 * Exchangeable non-volatile storage behind a @ref UserEeprom, chosen at runtime.
 *
 * @details The @ref UserEeprom checks the range and keeps track of modifications; the backend only moves bytes.
 *          All offsets are relative to the start of the user EEPROM. Without a backend the @ref UserEeprom keeps
 *          its fixed RAM mirror (default of all masks, the only choice of the BCU1: no vtable, no virtual call).
 *          Only the user EEPROM of BCU2 and the masks derived from it can take a backend.
 *          Implementations: @ref UserEepromFlash (reads directly from the flash, writes through a cache of one
 *          flash page, which further backends, e.g. a @ref UserMemoryExtension in the flash, may share) and
 *          @ref UserEepromSpi (in an external SPI EEPROM or FRAM, nothing in RAM) and @ref UserEepromStore (power fail
 *          safe in the flash, one unit of the flash in RAM).
 */
class UserEepromBackend
{
public:
    UserEepromBackend() = delete;
    UserEepromBackend(const UserEepromBackend&) = delete;
    UserEepromBackend& operator=(const UserEepromBackend&) = delete;

    /**
     * Prepares the backend for use, e.g. a peripheral it needs.
     *
     * @details Called by @ref BcuDefault::begin before the bus starts. The backends of the internal flash are usable
     *          right after their construction, before @c main().
     */
    virtual void begin() {}

    /** Copies @p length bytes starting at @p offset into @p buffer. The range is checked by the caller. */
    virtual void read(uint32_t offset, uint8_t* buffer, uint32_t length) const = 0;

    /**
     * Copies @p length bytes from @p buffer to @p offset. The range is checked by the caller.
     *
     * @return true if at least one byte changed, false if the backend held these bytes already.
     */
    virtual bool write(uint32_t offset, const uint8_t* buffer, uint32_t length) = 0;

    /**
     * Makes all changes persistent.
     *
     * @return true on success. false if writing failed, e.g. an IAP error: the changes stay pending, the caller
     *         tries again later (@ref BcuDefault::loop) instead of calling @ref fatalError().
     */
    virtual bool flush() = 0;

    /**
     * Reads the persistent content again, changes that weren't written yet are lost.
     * @note A backend with a cache may have written some changes before @ref flush already
     *       (@ref UserEepromFlash on a change of the page), they stay.
     */
    virtual void reload() = 0;

    /**
     * @return true while the backend can't write, e.g. an external EEPROM in its write cycle.
     *         @ref UserEeprom::writeDelayElapsed waits for it. The backends of the internal flash write
     *         synchronously and are never busy.
     */
    [[nodiscard]] virtual bool busy() const { return false; }

    /**
     * Lets the backend do a step of its work, e.g. a pending write in pieces.
     *
     * @details Called by every @ref BCU2::loop while the bus isn't sending a frame, for the backend of the user EEPROM
     *          and for the one of an extension of the user memory (@ref BCU2::setUserMemoryExtension).
     */
    virtual void loop() {}

    /**
     * @return true if @ref read may be called in an interrupt, also while the main program is in the middle of an
     *         access. The bus interrupt looks up group addresses in the address table (@ref AddrTables::indexOfAddr).
     */
    [[nodiscard]] bool readableInInterrupt() const { return interruptReadable; }

    /** Sets the guard to ask before writing the flash outside of @ref flush, @c nullptr for none. */
    void setFlashGuard(FlashGuard* guard) { flashGuard = guard; }

    /** @return Size of the user EEPROM in bytes */
    [[nodiscard]] uint32_t size() const { return backendSize; }

    /**
     * @return true if the backend failed and writes nothing any more until a restart (@ref UserEepromStore: also
     *         until @ref reload): @ref UserEepromSpi if the chip didn't answer or a write failed,
     *         @ref UserEepromStore in @ref EepromPageStore::State::Fail. A flush can't succeed then, a write of the
     *         @ref UserEeprom or @ref UserMemoryExtension reports the failure to its caller.
     * @note Not virtual: the backend keeps the state in @ref backendFailed.
     */
    [[nodiscard]] bool failed() const { return backendFailed; }

protected:
    /**
     * @param size                Size of the user EEPROM in bytes
     * @param readableInInterrupt See @ref readableInInterrupt, false e.g. for an SPI EEPROM
     */
    explicit UserEepromBackend(const uint32_t size, const bool readableInInterrupt = true) :
        backendSize(size),
        interruptReadable(readableInInterrupt)
    {
    }

    ~UserEepromBackend() = default; // not virtual: a backend lives as long as its user EEPROM, it is never deleted

    FlashGuard* flashGuard = nullptr; //!< see @ref setFlashGuard
    const uint32_t backendSize;       //!< size of the user EEPROM in bytes
    const bool interruptReadable;     //!< see @ref readableInInterrupt, fixed by the backend type
    bool backendFailed = false;       //!< see @ref failed, set by the backend
};

#endif /* SBLIB_KNX_USEREEPROM_BACKEND_H_ */
/** @}*/
