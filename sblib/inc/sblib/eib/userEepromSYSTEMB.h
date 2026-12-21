#ifndef SBLIB_KNX_USEREEPROM_SYSTEMB_H_
#define SBLIB_KNX_USEREEPROM_SYSTEMB_H_

#include <sblib/eib/userEepromMASK0701.h>
#include <sblib/utils.h>
#include <algorithm>
#include <cstdint>

/**
 * The BCU SYSTEM B user EEPROM
 */
class UserEepromSYSTEMB : public UserEepromMASK0701
{
public:
    ///\todo check start of 0x3300, SYSTEM B has typically dynamic memory allocation
    static constexpr uint32_t USER_EEPROM_START = 0x3300; //!< 0x3300-0x3EFF
    static constexpr uint32_t USER_EEPROM_SIZE = 3072;
    static constexpr uint32_t USER_EEPROM_FLASH_SIZE = 4096; //!< size of the flash copy of the user EEPROM

    /**
     * The data relative allocation (KNX 03_05_03 3.5.1.2) hands out [ALLOCATION_START, ALLOCATION_END) ascending.
     * Never allocated are the own head 0x3300-0x337F (table addresses, versions), the error codes 0x3380-0x3384,
     * the MCB field [MCB_FIELD_START, MCB_FIELD_END), the allocation sizes [ALLOCATION_SIZE_FIELD_START,
     * ALLOCATION_SIZE_FIELD_END) and the head inherited from BCU2 0x3670-0x36D5 (load states, table addresses, serial
     * number, order info, BCU2 MCBs and versions). The range from ALLOCATION_SIZE_FIELD_END to 0x366F is unused.
     */
    static constexpr uint32_t ALLOCATION_OFFSET = 0x400;
    static constexpr uint32_t ALLOCATION_START = USER_EEPROM_START + ALLOCATION_OFFSET; //!< 0x3700
    static constexpr uint32_t ALLOCATION_END = USER_EEPROM_START + USER_EEPROM_SIZE; //!< 0x3F00, behind the last octet

    /**
     * The memory control blocks (PID_MCB_TABLE, KNX 03_05_01 4.2.27, Table 12) of the five tables lie one behind the
     * other in [MCB_FIELD_START, MCB_FIELD_END), each table with mcbElements() elements of MCB_ELEMENT_SIZE octets:
     * segment size (4 octets, big endian), CRC control byte, read access (bit 7..4) and write access (bit 3..0), CRC
     * (2 octets, big endian). The MCBs at 0x334D-0x3374 of former versions are not used any more.
     */
    static constexpr uint32_t MCB_FIELD_START = USER_EEPROM_START + 0x90; //!< 0x3390
    static constexpr uint32_t MCB_FIELD_END = USER_EEPROM_START + 0xC8;   //!< 0x33C8, behind the last element
    static constexpr uint32_t MCB_ELEMENT_SIZE = 8;

    /**
     * The sizes of the segments that the data relative allocation (KNX 03_05_03 3.5.1.2) handed out lie one behind the
     * other in [ALLOCATION_SIZE_FIELD_START, ALLOCATION_SIZE_FIELD_END), one per table in the order of mcbElements(), 4
     * octets big endian each, 0 for a table without a segment. They are independent of the MCB, whose elements the
     * Management Client writes with the sizes of subsegments (03_05_01 4.2.27, 4.20.3.3.7).
     */
    static constexpr uint32_t ALLOCATION_SIZE_FIELD_START = MCB_FIELD_END; //!< 0x33C8
    static constexpr uint32_t ALLOCATION_SIZE_LENGTH = 4;
    static constexpr uint32_t ALLOCATION_SIZE_FIELD_END = USER_EEPROM_START + 0xDC; //!< 0x33DC, behind the last size

    /**
     * The table of the authorization keys (KNX 03_03_07 3.5.8, Figure 88): one key of KEY_SIZE octets, big endian, per
     * access level with a key, the level 0 first. SYSTEM B has ACCESS_LEVELS access levels (06 Profiles 4.2 row 12),
     * the highest number is the free access without a key, so the levels 0 to 2 have a key. A key FFFFFFFFh is no key
     * (3.5.8) and the ex-factory value (03_05_02 3.7.1.2.3.2.3 note 15). The keys are stored inverted: the user EEPROM
     * of a new device is filled with 00h (UserEeprom), so a new device has no key, like after a Master Reset. The
     * table lies in the unused range behind the allocation sizes, in front of the head inherited from BCU2 at 0x3670;
     * no load procedure of the mask 07B0h writes there, they only write properties and the allocated segments.
     */
    static constexpr uint32_t ACCESS_LEVELS = 4;
    static constexpr uint32_t KEY_LEVELS = ACCESS_LEVELS - 1;
    static constexpr uint32_t KEY_SIZE = 4;
    static constexpr uint32_t KEY_INVALID = 0xFFFFFFFF;
    static constexpr uint32_t KEY_TABLE_START = ALLOCATION_SIZE_FIELD_END;             //!< 0x33DC
    static constexpr uint32_t KEY_TABLE_END = KEY_TABLE_START + KEY_LEVELS * KEY_SIZE; //!< 0x33E8, behind the last key

    /**
     * Access byte of the MCB of the address table, the association table and the group object table: read and write
     * access at the lowest access level (KNX 03_05_01 4.16.8.2.6, 4.17.5.2.6, 4.18.6.2.5). The read level is in bit
     * 7..4, the write level in bit 3..0 (Table 12). SYSTEM B has 4 access levels (06 Profiles 4.2, feature 12), level 0
     * has the maximum and level 3 the minimum access rights (03_03_07 3.5.7), so the lowest level is 3.
     */
    static constexpr uint8_t MCB_ACCESS_LOWEST_LEVEL = 0x33;
    static constexpr uint32_t CHECKSUM_ONLY_TABLES = 3; //!< the tables 0 to 2 use the checksum of the MCB only

    explicit UserEepromSYSTEMB() : UserEepromSYSTEMB(USER_EEPROM_START, USER_EEPROM_SIZE, USER_EEPROM_FLASH_SIZE) {}

    /// The table addresses lie at odd offsets, so they are read byte by byte with field16() and not as uint16_t.
    [[nodiscard]] uint16_t addrTabAddr() const override { return field16(addrTabAddrOffset); }
    [[nodiscard]] uint16_t assocTabAddr() const override { return field16(assocTabAddrOffset); }

    /// Setters for the table addresses, they write at the SYSTEM B offsets through the Memory API
    bool setAddrTabAddr(const uint16_t value) override { return setShadow16(addrTabAddrOffset, value); }
    bool setAssocTabAddr(const uint16_t value) override { return setShadow16(assocTabAddrOffset, value); }

    /**
     * Number of elements of the MCB of a table. The address table, the association table and the group object table
     * use the checksum only and have 1 element (03_05_01 4.16.8.2.6, 4.17.5.2.6, 4.18.6.2.5). The number of an
     * application program is fixed by the device, at least 1 (4.20.3.3.7): 3 for the application program 1, which
     * the load procedure of the ETS application writes and reads with 3 elements, 1 for the application program 2.
     *
     * @param tableIdx  0 address table, 1 association table, 2 communication objects table,
     *                  3 EIB object table (application program 1), 4 communication objects segment 0
     *                  (application program 2)
     * @return the number of elements, 0 if @p tableIdx is invalid
     */
    [[nodiscard]] static constexpr uint32_t mcbElements(const uint32_t tableIdx)
    {
        if (tableIdx >= MCB_COUNT)
        {
            return 0;
        }
        return MCB_ELEMENT_COUNTS[tableIdx];
    }

    /**
     * Address of an element of the MCB of a table.
     *
     * @param element  1 to mcbElements(), like the start index of PID_MCB_TABLE
     * @return the address of the first octet of the element, 0 if @p tableIdx or @p element is invalid
     */
    [[nodiscard]] static constexpr uint32_t mcbElementAddress(const uint32_t tableIdx, const uint32_t element)
    {
        if ((element == 0) || (element > mcbElements(tableIdx)))
        {
            return 0;
        }
        return USER_EEPROM_START + MCB_OFFSETS[tableIdx] + (element - 1) * MCB_ELEMENT_SIZE;
    }

    /**
     * Setters for the MCBs of the five tables, they write through the Memory API. The allocation writes the size of
     * the segment into the element 1, the transition to Loaded the CRC of the subsegment into each element.
     *
     * @param tableIdx  see mcbElements()
     * @param element   1 to mcbElements()
     * @return false if @p tableIdx or @p element is invalid or the write is rejected
     */
    bool setMcbSize(const uint32_t tableIdx, const uint32_t size, const uint32_t element = 1)
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return false;
        }

        const uint8_t bytes[4] = {static_cast<uint8_t>(size >> 24), static_cast<uint8_t>(size >> 16),
                                  static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(size)};
        return write(address + MCB_SIZE_OFFSET, bytes, 4);
    }

    bool setMcbCrc(const uint32_t tableIdx, const uint16_t crc, const uint32_t element = 1)
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return false;
        }

        const uint8_t bytes[2] = {static_cast<uint8_t>(crc >> 8), static_cast<uint8_t>(crc)};
        return write(address + MCB_CRC_OFFSET, bytes, 2);
    }

    bool setMcbAccess(const uint32_t tableIdx, const uint8_t access, const uint32_t element = 1)
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return false;
        }
        return write(address + MCB_ACCESS_OFFSET, &access, 1);
    }

    /**
     * Sets the access byte of the MCB of the tables 0 to 2 to MCB_ACCESS_LOWEST_LEVEL. The access of the application
     * programs is not fixed by the spec and is not changed.
     *
     * @return false if @p tableIdx is invalid or the write is rejected
     */
    bool setDefaultMcbAccess(const uint32_t tableIdx)
    {
        if (tableIdx >= MCB_COUNT)
        {
            return false;
        }

        if (tableIdx >= CHECKSUM_ONLY_TABLES)
        {
            return true;
        }
        return setMcbAccess(tableIdx, MCB_ACCESS_LOWEST_LEVEL);
    }

    /**
     * Sets all octets of all elements of the MCB of a table to 0 through the Memory API.
     *
     * @param tableIdx  see mcbElements()
     * @return false if @p tableIdx is invalid or the write is rejected
     */
    bool clearMcb(const uint32_t tableIdx)
    {
        const uint32_t address = mcbElementAddress(tableIdx, 1);
        if (address == 0)
        {
            return false;
        }

        const uint8_t zero[MCB_MAX_ELEMENTS * MCB_ELEMENT_SIZE] = {};
        return write(address, zero, mcbElements(tableIdx) * MCB_ELEMENT_SIZE);
    }

    /// Segment size of an element of the MCB, 0 if @p tableIdx or @p element is invalid
    [[nodiscard]] uint32_t mcbSize(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return 0;
        }
        return getUInt32(address + MCB_SIZE_OFFSET);
    }

    /// CRC control byte of an element of the MCB (03_05_01 4.2.27.1.1), 0 if @p tableIdx or @p element is invalid
    [[nodiscard]] uint8_t mcbCrcControl(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return 0;
        }
        return getUInt8(address + MCB_CRC_CONTROL_OFFSET);
    }

    /// Read access (bit 7..4) and write access (bit 3..0) of an element of the MCB, 0 if it is invalid
    [[nodiscard]] uint8_t mcbAccess(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return 0;
        }
        return getUInt8(address + MCB_ACCESS_OFFSET);
    }

    /// CRC of an element of the MCB (03_05_01 4.2.27.1.2), 0 if @p tableIdx or @p element is invalid
    [[nodiscard]] uint16_t mcbCrc(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        const uint32_t address = mcbElementAddress(tableIdx, element);
        if (address == 0)
        {
            return 0;
        }
        return getUInt16(address + MCB_CRC_OFFSET);
    }

    /// Size of the allocated segment of the table, 0 if it has none or @p tableIdx is invalid
    [[nodiscard]] uint32_t allocationSize(const uint32_t tableIdx) const
    {
        if (tableIdx >= MCB_COUNT)
        {
            return 0;
        }
        return getUInt32(ALLOCATION_SIZE_FIELD_START + tableIdx * ALLOCATION_SIZE_LENGTH);
    }

    /// Sets the size of the allocated segment through the Memory API, false if @p tableIdx is invalid or not written
    bool setAllocationSize(const uint32_t tableIdx, const uint32_t size)
    {
        if (tableIdx >= MCB_COUNT)
        {
            return false;
        }

        const uint8_t bytes[4] = {static_cast<uint8_t>(size >> 24), static_cast<uint8_t>(size >> 16),
                                  static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(size)};
        return write(ALLOCATION_SIZE_FIELD_START + tableIdx * ALLOCATION_SIZE_LENGTH, bytes, ALLOCATION_SIZE_LENGTH);
    }

    /// Address of the table, 0 if it is not allocated or @p tableIdx is invalid
    [[nodiscard]] uint32_t tableAddr(const uint32_t tableIdx) const
    {
        switch (tableIdx)
        {
            case 0:
                return addrTabAddr();
            case 1:
                return assocTabAddr();
            case 2:
                return commsTabAddr();
            case 3:
                return eibObjAddr();
            case 4:
                return commsSeg0Addr();
            default:
                return 0;
        }
    }

    /// Sets the address of the table through the setters, false if @p tableIdx is invalid or the write is rejected
    bool setTableAddr(const uint32_t tableIdx, const uint16_t value)
    {
        switch (tableIdx)
        {
            case 0:
                return setAddrTabAddr(value);
            case 1:
                return setAssocTabAddr(value);
            case 2:
                return setCommsTabAddr(value);
            case 3:
                return setEibObjAddr(value);
            case 4:
                return setCommsSeg0Addr(value);
            default:
                return false;
        }
    }

    /**
     * Error code of the table (PID_ERROR_CODE, DPT_ErrorClass_System, KNX 03_05_01 4.2.28). It is stored in the
     * EEPROM like the load state, because it belongs to the load state Error.
     *
     * @param tableIdx  0 address table, 1 association table, 2 communication objects table,
     *                  3 EIB object table, 4 communication objects segment 0
     * @return the error code, 0 (no error) if @p tableIdx is invalid
     */
    [[nodiscard]] uint8_t errorCode(const uint32_t tableIdx) const
    {
        if (tableIdx >= MCB_COUNT)
        {
            return 0;
        }

        return getUInt8(startAddr() + ERROR_CODE_OFFSET + tableIdx);
    }

    /// Sets the error code of the table through the Memory API, false if @p tableIdx is invalid or the write is
    /// rejected
    bool setErrorCode(const uint32_t tableIdx, const uint8_t code)
    {
        if (tableIdx >= MCB_COUNT)
        {
            return false;
        }

        if (errorCode(tableIdx) == code)
        {
            return true; // no write cycle for an unchanged value
        }
        return write(startAddr() + ERROR_CODE_OFFSET + tableIdx, &code, 1);
    }

    /// The key of the access level @p level (03_03_07 3.5.8), KEY_INVALID for a level without a key
    [[nodiscard]] uint32_t accessKey(const uint32_t level) const
    {
        if (level >= KEY_LEVELS)
        {
            return KEY_INVALID;
        }
        return ~getUInt32(KEY_TABLE_START + level * KEY_SIZE); // stored inverted, see KEY_TABLE_START
    }

    /// Sets the key of the access level @p level through the Memory API, KEY_INVALID removes it; false if the level has
    /// no key or the write is rejected
    bool setAccessKey(const uint32_t level, const uint32_t key)
    {
        if (level >= KEY_LEVELS)
        {
            return false;
        }

        if (accessKey(level) == key)
        {
            return true; // no write cycle for an unchanged value
        }
        return setUInt32(KEY_TABLE_START + level * KEY_SIZE, ~key); // stored inverted, see KEY_TABLE_START
    }

    /**
     * Upper end of the segments of the tables in use (address and allocationSize() != 0), at least ALLOCATION_START.
     * The table @p exceptIdx is not counted, so that its segment is free for a new allocation.
     *
     * @param exceptIdx table to ignore, a value >= 5 ignores none
     * @return first address behind the topmost segment
     */
    [[nodiscard]] uint32_t allocatedEnd(const uint32_t exceptIdx = MCB_COUNT) const
    {
        uint32_t end = ALLOCATION_START;
        for (uint32_t idx = 0; idx < MCB_COUNT; idx++)
        {
            const uint32_t addr = tableAddr(idx);
            const uint32_t size = allocationSize(idx);
            if ((idx == exceptIdx) || (addr == 0) || (size == 0))
            {
                continue;
            }

            const uint64_t segmentEnd = static_cast<uint64_t>(addr) + size;
            if (segmentEnd > end)
            {
                end = static_cast<uint32_t>(std::min<uint64_t>(segmentEnd, UINT32_MAX));
            }
        }
        return end;
    }

    /**
     * Start of the lowest segment of another table at or above @p address, size 0 segments are not counted.
     *
     * @param exceptIdx table to ignore, a value >= 5 ignores none
     * @return the start address or ALLOCATION_END if there is none
     */
    [[nodiscard]] uint32_t nextSegmentStart(const uint32_t address, const uint32_t exceptIdx = MCB_COUNT) const
    {
        uint32_t next = ALLOCATION_END;
        for (uint32_t idx = 0; idx < MCB_COUNT; idx++)
        {
            const uint32_t addr = tableAddr(idx);
            if ((idx != exceptIdx) && (addr != 0) && (allocationSize(idx) != 0) && (addr >= address) && (addr < next))
            {
                next = addr;
            }
        }
        return next;
    }

    /**
     * Lowest address in the allocation range where a segment of @p size octets fits between the segments of the
     * other tables. Only segments inside [ALLOCATION_START, ALLOCATION_END) are candidates and limits, the segment of
     * the table @p tableIdx is free. The result is never below ALLOCATION_START, and a candidate fits only if the
     * segment ends at ALLOCATION_END at the latest.
     *
     * @param tableIdx  table whose segment is free, a value >= 5 frees none
     * @param size      size of the segment in octets
     * @return the address, or the end of the topmost segment (allocatedEnd()) if there is no gap that is large
     *         enough; the caller checks this one against ALLOCATION_END
     */
    [[nodiscard]] uint32_t lowestFreeAddress(const uint32_t tableIdx, const uint32_t size) const
    {
        // a candidate fits if it lies in the range, no other segment covers it and the gap up to the next segment
        // (at most up to ALLOCATION_END) is large enough
        const auto fits = [this, tableIdx, size](const uint32_t candidate)
        {
            if ((candidate < ALLOCATION_START) || (candidate > ALLOCATION_END) || (size > ALLOCATION_END - candidate))
            {
                return false;
            }

            for (uint32_t idx = 0; idx < MCB_COUNT; idx++)
            {
                const uint64_t segmentStart = tableAddr(idx);
                const uint64_t segmentEnd = segmentStart + allocationSize(idx);
                if ((idx != tableIdx) && (segmentStart != 0) && (segmentEnd != segmentStart) &&
                    (segmentStart < candidate) && (segmentEnd > candidate))
                {
                    return false;
                }
            }
            return size <= nextSegmentStart(candidate, tableIdx) - candidate;
        };

        // a segment starts at the start of the allocation range or directly behind another segment
        uint32_t lowest = allocatedEnd(tableIdx);
        if (fits(ALLOCATION_START))
        {
            return ALLOCATION_START;
        }

        for (uint32_t idx = 0; idx < MCB_COUNT; idx++)
        {
            const uint64_t segmentEnd = static_cast<uint64_t>(tableAddr(idx)) + allocationSize(idx);
            if ((idx == tableIdx) || (tableAddr(idx) < ALLOCATION_START) || (allocationSize(idx) == 0) ||
                (segmentEnd >= lowest))
            {
                continue; // not in the range, free, or not below the best candidate
            }

            if (fits(static_cast<uint32_t>(segmentEnd)))
            {
                lowest = static_cast<uint32_t>(segmentEnd);
            }
        }
        return lowest;
    }

protected:
    /**
     * @warning System B hands out pointers into the user EEPROM (tables, property values), so it needs the RAM
     *          mirror and takes no @ref UserEepromBackend; @ref fatalError() otherwise.
     */
    UserEepromSYSTEMB(const uint32_t start, const uint32_t size, const uint32_t flashSize)
       :
        UserEepromMASK0701(start, size, flashSize, 0) // keeps the BCU2 location of the fields (shift 0)
    {
        if ((backend() != nullptr) || (userEepromData == nullptr))
        {
            fatalError(); // System B only with the RAM mirror
        }
    }

private:
    friend class PropertiesSYSTEMB;

    static constexpr uint32_t addrTabAddrOffset = 0x21;  //!< 0x3321-0x3322
    static constexpr uint32_t assocTabAddrOffset = 0x23; //!< 0x3323-0x3324

    static constexpr uint32_t MCB_COUNT = 5;
    static constexpr uint32_t MCB_ELEMENT_COUNTS[MCB_COUNT] = {1, 1, 1, 3, 1}; //!< see mcbElements()
    static constexpr uint32_t MCB_MAX_ELEMENTS = 3; //!< the largest of MCB_ELEMENT_COUNTS

    // element 1 of the MCB of each table in the MCB field, the elements of a table follow each other
    static constexpr uint32_t addrTabMcbOffset = MCB_FIELD_START - USER_EEPROM_START;            //!< 0x3390-0x3397
    static constexpr uint32_t assocTabMcbOffset = addrTabMcbOffset + 1 * MCB_ELEMENT_SIZE; //!< 0x3398-0x339F
    static constexpr uint32_t commsTabMcbOffset = assocTabMcbOffset + 1 * MCB_ELEMENT_SIZE; //!< 0x33A0-0x33A7
    static constexpr uint32_t eibObjMcbOffset = commsTabMcbOffset + 1 * MCB_ELEMENT_SIZE;  //!< 0x33A8-0x33BF
    static constexpr uint32_t commsSeg0McbOffset = eibObjMcbOffset + 3 * MCB_ELEMENT_SIZE; //!< 0x33C0-0x33C7
    static constexpr uint32_t MCB_OFFSETS[MCB_COUNT] = {addrTabMcbOffset, assocTabMcbOffset, commsTabMcbOffset,
                                                      eibObjMcbOffset, commsSeg0McbOffset};

    // octets of an MCB element (03_05_01 Table 12)
    static constexpr uint32_t MCB_SIZE_OFFSET = 0;       //!< segment size, 4 octets big endian
    static constexpr uint32_t MCB_CRC_CONTROL_OFFSET = 4; //!< CRC control byte
    static constexpr uint32_t MCB_ACCESS_OFFSET = 5;     //!< read access bit 7..4, write access bit 3..0
    static constexpr uint32_t MCB_CRC_OFFSET = 6;        //!< CRC16-CCITT, 2 octets big endian

    static constexpr uint32_t eibObjVerOffset = 0x75;    //!< 0x3375-0x3379 Application program 1 version
    static constexpr uint32_t commsSeg0VerOffset = 0x7A; //!< 0x337A-0x337E Application program 2 version
    static constexpr uint32_t COMMS_SEG0_PEI_TYPE_OFFSET = 0x7F; //!< 0x337F Application program 2 PEI type
    static constexpr uint32_t ERROR_CODE_OFFSET = 0x80;        //!< 0x3380-0x3384 error codes of the five tables

    /// Offset of the head that SYSTEMB inherits from BCU2 (load states, table addresses, serial number, ...), 0x3670
    static constexpr uint32_t BCU2_HEAD_OFFSET = 0x370;

    static_assert(commsSeg0McbOffset + MCB_ELEMENT_COUNTS[4] * MCB_ELEMENT_SIZE == MCB_FIELD_END - USER_EEPROM_START,
                  "the MCB field must end at MCB_FIELD_END");
    static_assert(MCB_FIELD_END <= USER_EEPROM_START + BCU2_HEAD_OFFSET,
                  "the MCB field must end before the head inherited from BCU2");
    static_assert((MCB_ELEMENT_COUNTS[0] <= MCB_MAX_ELEMENTS) && (MCB_ELEMENT_COUNTS[1] <= MCB_MAX_ELEMENTS) &&
                  (MCB_ELEMENT_COUNTS[2] <= MCB_MAX_ELEMENTS) && (MCB_ELEMENT_COUNTS[3] <= MCB_MAX_ELEMENTS) &&
                  (MCB_ELEMENT_COUNTS[4] <= MCB_MAX_ELEMENTS), "clearMcb() needs room for the elements of each table");
    static_assert(ALLOCATION_SIZE_FIELD_START + MCB_COUNT * ALLOCATION_SIZE_LENGTH == ALLOCATION_SIZE_FIELD_END,
                  "the allocation sizes must end at ALLOCATION_SIZE_FIELD_END");
    static_assert(ALLOCATION_SIZE_FIELD_END <= USER_EEPROM_START + BCU2_HEAD_OFFSET,
                  "the allocation sizes must end before the head inherited from BCU2");
};

#endif /* SBLIB_KNX_USEREEPROM_SYSTEMB_H_ */
