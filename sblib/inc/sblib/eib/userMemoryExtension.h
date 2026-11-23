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
 * @file   userMemoryExtension.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_KNX_USERMEMORY_EXTENSION_H_
#define SBLIB_KNX_USERMEMORY_EXTENSION_H_

#include <sblib/eib/memory.h>
#include <sblib/eib/userEepromBackend.h>

/**
 * A further range of non-volatile configuration memory beside the user EEPROM, e.g. a segment of the product database
 * outside of it (MultiSensorAktor: 0x6000-0x6EFF).
 *
 * @details The replacement of a @ref MemMapper range: the bytes are kept by a @ref UserEepromBackend, e.g. a second
 *          @ref UserEepromSpi in the same chip (no RAM buffer, no flash sector), or a range of the flash
 *          (@ref UserEepromFlash) sharing the cache page of the user EEPROM, at the place where the MemMapper kept it.
 *          Register it with @ref BCU2::setUserMemoryExtension; memory telegrams and @ref BCU2::readUserMemory /
 *          @ref BCU2::writeUserMemory reach it then, and it is flushed before the user EEPROM (the load states).
 *          Access it like every @ref Memory with @ref read and @ref write: they check the range, and only a write
 *          that changes a byte marks the extension as modified (@ref isModified).
 */
class UserMemoryExtension : public Memory
{
public:
    UserMemoryExtension() = delete;
    UserMemoryExtension(const UserMemoryExtension&) = delete;
    UserMemoryExtension& operator=(const UserMemoryExtension&) = delete;

    /**
     * @param start   Virtual (ETS) address of the first byte
     * @param size    Size in bytes
     * @param backend Keeps the bytes, its size must be @p size (otherwise @ref fatalError()); it has to live as long
     *                as the extension
     */
    UserMemoryExtension(uint32_t start, uint32_t size, UserEepromBackend* backend);

    /** No pointers into the extension, use @ref read / @ref write. Calls @ref fatalError(). */
    uint8_t& operator[](uint32_t address) const override;
    uint8_t& operator[](uint32_t address) override;

    /**
     * Makes the changes persistent, if there are any (@ref UserEepromBackend::flush).
     *
     * @return true on success or without changes. false if the backend failed: the extension stays modified, the
     *         caller tries again later.
     */
    bool flush();

    /** @return true if a write changed a byte that isn't persistent yet, see @ref flush */
    [[nodiscard]] bool isModified() const { return modified; }

    /**
     * @return true if the last @ref flush failed and no write changed a byte since, like
     *         @ref UserEeprom::flushHeld (@ref BcuDefault::flushUserMemoryFromLoop)
     */
    [[nodiscard]] bool flushHeld() const { return held; }

    /**
     * @return true if the extension is modified, its backend isn't busy and the last change is @ref WRITE_DELAY_MS
     *         ago, like @ref UserEeprom::writeDelayElapsed: a series of writes is flushed once.
     */
    [[nodiscard]] bool writeDelayElapsed() const;

    static constexpr uint32_t WRITE_DELAY_MS = 50; //!< delay of a flush after the last change, like the user EEPROM

    /** @return The backend that keeps the bytes. */
    [[nodiscard]] UserEepromBackend* backend() const { return storage; }

protected:
    [[nodiscard]] bool readBlock(uint32_t address, uint8_t* dst, uint32_t count) const override;
    /** @return false also if the backend failed, like @ref UserEeprom::writeBlock */
    [[nodiscard]] bool writeBlock(uint32_t address, const uint8_t* src, uint32_t count) override;

private:
    UserEepromBackend* const storage;
    bool modified = false; //!< see @ref isModified
    bool held = false;     //!< see @ref flushHeld
    uint32_t flushTime = 0; //!< millis() from which on @ref writeDelayElapsed is true
};

#endif /* SBLIB_KNX_USERMEMORY_EXTENSION_H_ */
/** @}*/
