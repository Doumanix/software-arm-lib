/**
 * Power fail safe storage of the user EEPROM in flash erase units, changed through one RAM page
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef SBLIB_EIB_EEPROMPAGESTORE_H_
#define SBLIB_EIB_EEPROMPAGESTORE_H_

#include <cstdint>

/**
 * @brief Physical storage of a logical memory of @p logicalSize bytes in a flash region of N erase units of E bytes.
 *
 * @details The logical memory is split into L = ceil(logicalSize / E) logical pages. Every logical page lives in
 *          its own erase unit, a directory unit maps the logical pages to the units. A change is collected in one
 *          RAM page and committed with four flash steps (erase data unit, program it, erase directory unit,
 *          program the new directory). The current directory and the units it maps are never erased or
 *          programmed, so after a power cut each logical page reads either its old or its new content.
 *          There is no atomicity over several logical pages.
 *
 *          Directory unit (only the start is used, the rest of the unit has no meaning):
 *          | Offset | Field         | Content                                                   |
 *          |--------|---------------|-----------------------------------------------------------|
 *          | 0      | magic (u32)   | @ref Magic ("SBEE")                                       |
 *          | 4      | version (u8)  | @ref Version                                              |
 *          | 5      | L (u8)        | number of logical pages                                   |
 *          | 6      | reserved (u16)| 0xFFFF                                                    |
 *          | 8      | seq (u32)     | 1, 2, ..., 0xFFFFFFFF is invalid                          |
 *          | 12     | map[L] (u8)   | unit of the logical page, or @ref NoUnit (page reads 0)   |
 *          | 12+L   | crc (u16)     | @ref crc16 over the offsets 0 ... 11+L                    |
 *          All values little endian.
 *
 *          The class knows nothing about KNX and uses no heap. The commit runs one flash step per @ref loop(),
 *          so the caller decides when the bus may be blocked. The class is not interrupt safe: all functions are
 *          called from the same (main loop) context.
 */
class EepromPageStore
{
public:
    static constexpr uint32_t Magic = 0x45454253;  //!< "SBEE"
    static constexpr uint8_t Version = 1;          //!< Version of the directory format
    static constexpr uint8_t NoUnit = 0xFF;        //!< Map entry of a logical page that was never written
    static constexpr uint8_t MaxLogicalPages = 16; //!< Most logical pages, size of the RAM directory
    static constexpr uint32_t DirHeaderSize = 12;  //!< Bytes in front of the map
    static constexpr uint32_t MaxDirSize = DirHeaderSize + MaxLogicalPages + 2; //!< Largest directory with CRC

    /** States of the store: a commit runs through the four flash steps in this order, one per @ref loop(). */
    enum class State : uint8_t
    {
        Idle,      //!< RAM page and flash are equal
        Dirty,     //!< RAM page changed, waiting for @ref startCommit()
        EraseData, //!< next step: erase the free data unit
        ProgData,  //!< next step: program the RAM page into the data unit
        EraseDir,  //!< next step: erase the free directory unit
        ProgDir,   //!< next step: program the new directory
        Fail       //!< a flash step failed after the retry, or the configuration is invalid
    };

    /** How @ref begin() found the flash region. */
    enum class StartKind : uint8_t
    {
        None,      //!< @ref begin() was not called yet or failed on the configuration
        Directory, //!< a valid directory was found
        Migrated,  //!< the legacy format was found and taken over
        Empty      //!< neither a directory nor the legacy format, all logical pages read 0
    };

    EepromPageStore() = delete;
    EepromPageStore(const EepromPageStore&) = delete;
    EepromPageStore(EepromPageStore&&) = delete;
    EepromPageStore& operator=(const EepromPageStore&) = delete;
    EepromPageStore& operator=(EepromPageStore&&) = delete;

    /**
     * @brief Set up the store, the flash is not accessed before @ref begin().
     * @param regionStart   start of the flash region, aligned to @p unitSize
     * @param unitCount     number of erase units N in the region (at most 255)
     * @param unitSize      size E of an erase unit: FLASH_PAGE_SIZE (page erase) or FLASH_SECTOR_SIZE (sector erase)
     * @param logicalSize   size of the logical memory in bytes, at most @ref MaxLogicalPages * E
     * @param pageBuffer    RAM page of E bytes, aligned to FLASH_RAM_BUFFER_ALIGNMENT, owned by the caller
     */
    EepromPageStore(uint8_t* regionStart, uint8_t unitCount, uint32_t unitSize, uint32_t logicalSize,
                    uint8_t* pageBuffer);

    /**
     * @brief Start automaton: scan the region for the current directory, else take over the legacy format,
     *        else start empty.
     * @param legacyCopySize size of one copy in the legacy format (UserEeprom::flashSize(): 256, 1024 or 4096),
     *                       0 if there is no legacy format. The copies lie in one FLASH_SECTOR_SIZE sector of the
     *                       region. A copy covers whole units, or lies inside one unit (BCU2 with E = 4096: four
     *                       copies of 1024 bytes in one unit), then a migration moves the content into a data unit.
     *                       As long as there is no directory, no unit with the last byte of a legacy copy is used;
     *                       fewer than 3 other units are a configuration error (BCU1 with E = 256: every unit holds
     *                       such a byte).
     * @param legacyOffset   offset of the legacy sector from the region start, a multiple of FLASH_SECTOR_SIZE:
     *                       0 on the LPC1115 (the region is the legacy sector), on the RP2350 the legacy sector is
     *                       the last unit of the region
     * @return true if the store is ready, false on an invalid configuration or a failed migration (@ref State::Fail)
     * @note A migration programs the flash synchronously (at most one erase and one program per step, with one
     *       retry; a copy inside one unit needs a data unit and the directory, so two steps).
     */
    bool begin(uint32_t legacyCopySize, uint32_t legacyOffset = 0);

    /**
     * @brief Start again with the parameters of the last @ref begin(): the RAM page and a running commit are
     *        discarded, the store reads what the flash holds, as after a restart.
     * @return like @ref begin(); also leaves @ref State::Fail if the flash region is usable
     * @note Without a directory the legacy format is taken over again, which programs the flash (see @ref begin()).
     */
    bool reload();

    /**
     * @brief Copy @p count bytes from the logical @p offset to @p dst.
     * @return false if the range is outside of the logical memory, @p dst is unchanged then
     */
    bool read(uint32_t offset, uint8_t* dst, uint32_t count) const;

    /** @brief The byte at the logical @p offset, 0 outside of the logical memory. */
    [[nodiscard]] uint8_t readByte(uint32_t offset) const;

    /**
     * @brief Pointer to the byte at the logical @p offset, in the RAM page or in the flash.
     * @return the pointer, nullptr outside of the logical memory
     * @warning Valid only until the next write, fill or flash step.
     */
    [[nodiscard]] const uint8_t* bytePointer(uint32_t offset) const;

    /**
     * @brief Copy @p count bytes from @p src to the logical @p offset.
     * @details A write to the logical page in the RAM page changes it, also while a commit runs (the commit is
     *          repeated then). A write to another logical page first calls @ref flush() and then loads that page.
     *          Bytes that equal the content of the RAM page change nothing: they start no commit.
     * @param changed set to true if at least one byte changed, false otherwise; nullptr if not needed
     * @return false if the range is outside of the logical memory or a needed flush failed
     */
    bool write(uint32_t offset, const uint8_t* src, uint32_t count, bool* changed = nullptr);

    /** @brief Set @p count bytes at the logical @p offset to @p value, like @ref write(). */
    bool fill(uint32_t offset, uint8_t value, uint32_t count, bool* changed = nullptr);

    /**
     * @brief Start the commit of a changed RAM page. Nothing happens if the RAM page is unchanged or a commit runs.
     * @return false in @ref State::Fail
     */
    bool startCommit();

    /** @brief Execute the next flash step of a running commit, exactly one IAP erase or program. */
    void loop();

    /**
     * @brief Commit the RAM page synchronously, until the store is idle.
     * @return true if idle, false in @ref State::Fail
     */
    bool flush();

    [[nodiscard]] State state() const { return currentState; }
    [[nodiscard]] StartKind startKind() const { return start; }
    [[nodiscard]] bool isDirty() const { return currentState != State::Idle || redirty; }
    [[nodiscard]] bool isBusy() const { return currentState >= State::EraseData && currentState <= State::ProgDir; }
    [[nodiscard]] bool isFailed() const { return currentState == State::Fail; }

    /** @brief Sequence number of the current directory, the number of commits; 0 before the first commit. */
    [[nodiscard]] uint32_t sequence() const { return seq; }

    /** @brief Unit of the current directory, @ref NoUnit before the first commit. */
    [[nodiscard]] uint8_t directoryUnit() const { return dirUnit; }

    /** @brief Unit of the logical @p page in the current directory, @ref NoUnit if never written. */
    [[nodiscard]] uint8_t unitOfPage(uint8_t page) const;

    /** @brief Number of logical pages L. */
    [[nodiscard]] uint8_t logicalPages() const { return pageCount; }

    /** @brief Logical page in the RAM page, @ref NoUnit if none is loaded. A write to another page flushes first. */
    [[nodiscard]] uint8_t bufferedPage() const { return bufPage; }

    /**
     * @brief CRC-16 CCITT of the directory, start value 0x1D0F, polynomial 0x1021 (as PropertiesSYSTEMB::crc16).
     */
    static uint16_t crc16(const uint8_t* data, uint32_t length);

private:
    [[nodiscard]] uint8_t* unitAddress(uint8_t unit) const;
    [[nodiscard]] bool isMapped(uint8_t unit) const;
    [[nodiscard]] bool isBlank(uint8_t unit) const;
    [[nodiscard]] bool isMarkerUnit(uint8_t unit) const;
    [[nodiscard]] uint8_t nextFreeUnit(uint8_t after, uint8_t exclude) const;
    [[nodiscard]] const uint8_t* pageAddress(uint8_t page) const;
    [[nodiscard]] bool parseDirectory(uint8_t unit, uint32_t& unitSeq) const;
    uint32_t buildDirectory(uint8_t* image, uint32_t newSeq, uint8_t page, uint8_t unit) const;
    bool eraseUnit(uint8_t unit);
    bool programUnit(uint8_t unit, const uint8_t* source);
    bool programDirectory(uint8_t unit, uint32_t newSeq, uint8_t page, uint8_t pageUnit);
    bool change(uint32_t offset, const uint8_t* src, uint8_t value, uint32_t count, bool* changed);
    bool loadPage(uint8_t page);
    bool migrate(uint32_t legacyCopySize);
    uint8_t migrationTarget(uint8_t tried, bool& ok);
    void retryData();
    void retryDir();
    void stepEraseData();
    void stepProgData();
    void stepEraseDir();
    void stepProgDir();

    uint8_t* region;              //!< start of the flash region
    uint8_t* buffer;              //!< RAM page, E bytes
    uint32_t unitSize;            //!< E
    uint32_t size;                //!< logical size in bytes
    uint32_t seq;                 //!< sequence number of the current directory
    uint32_t legacySize;          //!< size of a legacy copy, 0 without legacy format
    uint32_t legacyBase;          //!< offset of the legacy sector in the region
    uint8_t unitCount;            //!< N
    uint8_t pageCount;            //!< L
    uint8_t dirUnit;              //!< unit of the current directory
    uint8_t map[MaxLogicalPages]; //!< RAM copy of the current directory map
    uint8_t bufPage;              //!< logical page in the RAM page, @ref NoUnit if none is loaded
    uint8_t lastUsed;             //!< unit programmed last, the search for a free unit starts behind it
    uint8_t dataUnit;             //!< F, unit of the running commit for the data
    uint8_t newDirUnit;           //!< G, unit of the running commit for the directory
    State currentState;
    StartKind start;
    bool redirty; //!< RAM page changed during the running commit
    bool retried; //!< the current phase (data or directory) used its retry
};

#endif /* SBLIB_EIB_EEPROMPAGESTORE_H_ */
