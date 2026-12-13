/*
 * userEeprom.h
 *
 *  Created on: 19.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USEREEPROM_H_
#define SBLIB_KNX_USEREEPROM_H_

#include "sblib/eib/memory.h"
#include "sblib/eib/userEepromBackend.h"
#include "sblib/platform.h"


/**
 * The user EEPROM
 * @details Can be accessed by name, like userEeprom.manuDataH() and as an array, like
 *          userEeprom[addr]. Please note that the @ref startAddress is subtracted.
 *          E.g. userEeprom[0x107] is the correct address for userEeprom.version() not userEeprom[0x07].
 *
 * @note KNX Spec. 3.0 9/4/1 Basic and System Components
 *      - BCU 1 (256 bytes), 3.1.10.3.1 p.13ff
 *      - BCU 2 (1024 bytes), 5.1.2.12.5 p.45ff
 *      - BIM M112, not in Spec. 3.0 some information in 06 Profiles 4.2.10 User EEPROM p. 41
 * @note KNX Spec. 3.0 06 Profiles 4.2.10 User EEPROM p. 41
 *      - BCU 1 0x119 - 0x1fe (only the range of the UserEEPROM, not the whole EEPROM)
 *      - BCU 2 0x119 - 0x46f (only the range of the UserEEPROM, not the whole EEPROM)
 *      - BIM M112 0x4000 - 0xcfff
 * @note By default the bytes are kept in a fixed mirror of the whole user EEPROM in RAM, persisted in the last flash
 *       sector, without virtual calls (the only choice of the BCU1). The user EEPROM of BCU2 and the masks derived
 *       from it can take a @ref UserEepromBackend instead, chosen at runtime. The pointer interfaces
 *       (@ref operator[], @ref userEepromData, @ref addrTab) only work with the mirror.
 */
class UserEeprom : public Memory
{
public:
    // Delete default and assigment constructors
    UserEeprom() = delete;
    UserEeprom(const UserEeprom&) = delete;
    UserEeprom(UserEeprom&&) = delete;
    UserEeprom& operator=(const UserEeprom&) = delete;
    UserEeprom& operator=(UserEeprom&&) = delete;

    /**
     * User EEPROM with the RAM mirror, persisted in pages of @p flashSize bytes. The mirror starts with the last
     * valid page of the flash sector (@ref findValidPage), with zeros if there is none.
     */
    explicit UserEeprom(uint32_t start, uint32_t size, uint32_t flashSize);

    /**
     * User EEPROM with the given backend instead of the RAM mirror.
     *
     * @details With a backend every named getter is a read of the backend, @ref field16 two of them (one transfer
     *          each with the SPI EEPROM).
     *
     * @param backend Keeps the bytes, its @ref UserEepromBackend::size must be @p size. It has to live as long as the
     *                user EEPROM and isn't deleted with it, like the RAM mirror. @c nullptr or another size ends in
     *                @ref fatalError().
     */
    UserEeprom(uint32_t start, uint32_t size, UserEepromBackend* backend);

    /**
     * The RAM mirror of the user EEPROM, @c nullptr with a @ref UserEepromBackend.
     *
     * @warning Use new accesses only through getUInt8/16/32, read, setUInt8/16/32, write and fill.
     */
    ///\todo Enable deprecation warning after making userEepromData private
    //[[deprecated("Use getUInt8, getUInt16, getUInt32 or the [] operator.")]]
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t* userEepromData; // must be word aligned, otherwise iapProgram will fail

    /** @return The backend that keeps the bytes, @c nullptr with the RAM mirror. */
    [[nodiscard]] UserEepromBackend* backend() const { return storage; }

    [[nodiscard]] virtual uint8_t optionReg() const = 0;
    [[nodiscard]] virtual uint8_t manuDataH() const = 0;
    [[nodiscard]] virtual uint8_t manuDataL() const = 0;
    [[nodiscard]] virtual uint8_t manufacturerH() const = 0;
    [[nodiscard]] virtual uint8_t manufacturerL() const = 0;
    [[nodiscard]] virtual uint8_t deviceTypeH() const = 0;
    [[nodiscard]] virtual uint8_t deviceTypeL() const = 0;
    [[nodiscard]] virtual uint8_t version() const = 0;
    [[nodiscard]] virtual uint8_t checkLimit() const = 0;
    [[nodiscard]] virtual uint8_t appPeiType() const = 0;
    [[nodiscard]] virtual uint8_t syncRate() const = 0;
    [[nodiscard]] virtual uint8_t portCDDR() const = 0;
    [[nodiscard]] virtual uint8_t portADDR() const = 0;
    [[nodiscard]] virtual uint8_t runError() const = 0;
    [[nodiscard]] virtual uint8_t routeCnt() const = 0;
    [[nodiscard]] virtual uint8_t maxRetransmit() const = 0;
    [[nodiscard]] virtual uint8_t confDesc() const = 0;
    [[nodiscard]] virtual uint8_t assocTabPtr() const = 0;
    [[nodiscard]] virtual uint8_t commsTabPtr() const = 0;
    [[nodiscard]] virtual uint8_t usrInitPtr() const = 0;
    [[nodiscard]] virtual uint8_t usrProgPtr() const = 0;

    [[nodiscard]] virtual uint8_t addrTabSize() const = 0;
    [[nodiscard]] virtual uint8_t* addrTab() const = 0;

    /**
     * @brief Own individual address, the first entry of the address table (high byte first).
     * @details Set it with @ref setOwnAddressInAddrTable.
     * @return The own individual address.
     */
    [[nodiscard]] virtual uint16_t physicalAddress() const = 0;

    /**
     * @brief Set the PEI type that the application program requires (AppPeiType).
     * @param value  The new PEI type.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setAppPeiType(const uint8_t value) = 0;

    /**
     * @brief Set the high byte of the software manufacturer (ManufacturerH).
     * @param value  The new high byte.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setManufacturerH(const uint8_t value) = 0;

    /**
     * @brief Set the low byte of the software manufacturer (ManufacturerL).
     * @param value  The new low byte.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setManufacturerL(const uint8_t value) = 0;

    /**
     * @brief Set the high byte of the device type (DeviceTypeH).
     * @param value  The new high byte.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setDeviceTypeH(const uint8_t value) = 0;

    /**
     * @brief Set the low byte of the device type (DeviceTypeL).
     * @param value  The new low byte.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setDeviceTypeL(const uint8_t value) = 0;

    /**
     * @brief Set the software version (Version).
     * @param value  The new version.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setVersion(const uint8_t value) = 0;

    /**
     * @brief Set the port A DDR settings (PortADDR).
     * @param value  The new port A DDR settings.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setPortADDR(const uint8_t value) = 0;

    /**
     * @brief Set the runtime error flags (RunError).
     * @param value  The new runtime error flags.
     * @return True if the byte was set, otherwise false.
     */
    virtual bool setRunError(const uint8_t value) = 0;

    /**
     * @brief Set the own individual address in the first two bytes of the address table (high byte first).
     * @param value  The new individual address.
     * @return True if both bytes were set, otherwise false and nothing is changed.
     */
    virtual bool setOwnAddressInAddrTable(const uint16_t value) = 0;

    /**
     * Access the user EEPROM like an ordinary array.
     *
     * @param address  The address of the data byte to access.
     * @return The data byte.
     * @warning Needs the RAM mirror (no backend), calls @ref fatalError() otherwise.
     */
    uint8_t& operator[](uint32_t address) const override;

    /**
     * Access the user EEPROM like an ordinary array.
     *
     * @param address  The address of the data byte to access.
     * @return The data byte.
     * @warning Needs the RAM mirror (no backend), calls @ref fatalError() otherwise.
     */
    uint8_t& operator[](uint32_t address) override;

    /**
     * @note The write functions of @ref Memory (setUInt8/16/32, write and fill) mark the user EEPROM as modified
     *       (see @ref modified) only if at least one byte really changes. Writing the current content keeps the
     *       flash untouched.
     */

    /**
     * Mark/unmark the user EEPROM as modified. The EEPROM will be written to flash when the
     * bus is idle, all telegrams are processed, and no direct data connection is open.
     *
     * @param newModified Set true to mark the eeprom as modified
     *
     */
    void modified(bool newModified);

    /**
     * Test if the user EEPROM is modified.
     */
    [[nodiscard]] bool isModified() const;

    /**
     * Marks that a flush failed (@ref BcuDefault::flushUserMemoryFromLoop): @ref flushHeld is true until the next
     * call of @ref modified. While the backend failed (@ref UserEepromBackend::failed) it stays true, a write can't
     * make a flush succeed then.
     */
    void holdFlush() { flushIsHeld = true; }

    /** @return true if a flush failed and the user EEPROM didn't change since, see @ref holdFlush */
    [[nodiscard]] bool flushHeld() const { return flushIsHeld; }

    /**
     * @return true if a load state left Loaded (@ref UserEepromBCU2::setLoadState) and the user EEPROM wasn't
     *         written since: it goes to the flash before the data of the load procedure
     *         (@ref BcuDefault::flushUserMemory, @ref BCU2::storeLoadState)
     */
    [[nodiscard]] bool leftLoaded() const { return loadedLeft; }

    /**
     * @return true if the user EEPROM is modified, the write delay after the last modification elapsed and the
     *         backend (if any) isn't busy (@ref UserEepromBackend::busy).
     * @note The deadline is compared without sign, so the wrap around of millis() works. A flush that stays held
     *       (@ref holdFlush) for more than 2^31 ms (24.8 days) is reported as not elapsed for another 24.8 days.
     */
    [[nodiscard]] bool writeDelayElapsed() const;

    [[nodiscard]] uint32_t flashSize() const;

    [[nodiscard]] uint32_t numEepromPages() const;
    [[nodiscard]] uint8_t* lastEepromPage() const;
    [[nodiscard]] uint8_t* flashSectorAddress() const;

    /**
     * If user-eeprom is modified, changes are written to the mcu's flash
     * @return true if nothing was to write or it was written. false if erasing or programming the flash (or the
     *         backend) failed, the user EEPROM stays modified and the next call tries again.
     * @warn While the eeprom is written, all interrupts are disabled.
     */
    bool writeUserEeprom();

protected:
    /**
     * Finds the last valid page in the flash sector.
     *
     * @details The search is done backwards from the end of the mcu flash in  @ref FLASH_SECTOR_SIZE steps. A page is
     *          valid if its last byte is @ref PageInUseMark, with all bits programmed. A program that fails leaves
     *          this byte erased or with only a part of its bits programmed, so a part of a copy isn't valid.
     *
     * @return If successful: number of the last valid flash page, otherwise 0
     */
    [[nodiscard]] uint8_t* findValidPage() const;

    /** @copydoc Memory::readBlock */
    [[nodiscard]] bool readBlock(uint32_t address, uint8_t* dst, uint32_t count) const override;

    /**
     * @copydoc Memory::writeBlock
     * @note Marks the user EEPROM as modified (see @ref modified) only if at least one byte really changes.
     * @return false also if the backend failed (@ref UserEepromBackend::failed), before this write (then nothing is
     *         written) or during it: the caller learns it, e.g. a Memory_Write.
     */
    [[nodiscard]] bool writeBlock(uint32_t address, const uint8_t* src, uint32_t count) override;

    /**
     * @brief Access the internal @ref userEepromData array directly by raw index, without
     *        any @ref startAddress offset subtraction.
     *
     * @param index  Zero-based index into @ref userEepromData. Must satisfy
     *               <tt>startAddress + index</tt> within the valid array range,
     *               otherwise @ref fatalError() is called.
     * @return Reference to the byte at @ref userEepromData[index].
     * @warning This method is intended for internal use only. Needs the RAM mirror (no backend), calls
     *          @ref fatalError() otherwise.
     */
    [[nodiscard]] uint8_t& directAccess_8(uint32_t index) const;

    /**
     * @brief Access the internal @ref userEepromData array directly by raw index, without
     *        any @ref startAddress offset subtraction.
     *
     * @note  Internally delegates to @ref directAccess_8() and reinterprets the result
     *        as a 16-bit reference via @c reinterpret_cast (little-endian).
     *
     * @warning **Alignment is mandatory.**
     *          The target platform (ARM Cortex-M0 / LPC11xx) does **not** support
     *          unaligned multibyte memory accesses. Passing an odd @p index will
     *          cause a **HardFault** at runtime, and is also Undefined Behavior
     *          in C++ (strict aliasing / alignment rules).\n
     *          Always verify the offset with a compile-time check before use, e.g.:
     *          @code
     *          static_assert(myOffset % 2 == 0, "myOffset must be 2-byte aligned");
     *          @endcode
     *          The base pointer @ref userEepromData is guaranteed to be aligned to
     *          @ref FLASH_RAM_BUFFER_ALIGNMENT, so only @p index itself needs to be even.
     *
     * @param index  Zero-based, **even** index into @ref userEepromData pointing to the
     *               low byte of the 16-bit value. Must satisfy
     *               <tt>startAddress + index</tt> within the valid address range,
     *               otherwise @ref fatalError() is called.
     * @return       Reference to the two bytes at @ref userEepromData[index] interpreted
     *               as @c uint16_t.
     * @warning This method is intended for internal use only.
     */
    [[nodiscard]] uint16_t& directAccess_16(uint32_t index) const;

    /**
     * @brief Value of a byte of the user EEPROM, by offset from its start (no @ref startAddress involved).
     * @details Used by the named getters of the system fields. Pointer free replacement of @ref directAccess_8.
     */
    [[nodiscard]] uint8_t field8(uint32_t offset) const;

    /**
     * @brief Value of a 16 bit field of the user EEPROM, low byte first, by offset from its start.
     * @details Read byte by byte, so @p offset may be odd. Pointer free replacement of @ref directAccess_16.
     */
    [[nodiscard]] uint16_t field16(uint32_t offset) const;

    bool userEepromModified = false;
    bool flushIsHeld = false; //!< see @ref flushHeld
    bool loadedLeft = false;  //!< see @ref leftLoaded
    uint32_t writeUserEepromTime = 0;

    const uint32_t userEepromFlashSize;

private:
    static constexpr uint8_t PageInUseMark = 0; //!< last byte of a page with a valid copy, see @ref findValidPage

    /**
     * Writes the RAM mirror into the next erased page behind the valid one, false if erasing or programming failed.
     * Without such a page it erases the flash sector and starts with its first page.
     */
    bool writeMirror();

    /** @return true if all bytes of a copy of the RAM mirror at @p page are erased (0xff) */
    [[nodiscard]] bool pageErased(const uint8_t* page) const;

    UserEepromBackend* const storage; //!< keeps the bytes instead of the RAM mirror, @c nullptr for the mirror
};


#endif /* SBLIB_KNX_USEREEPROM_H_ */
