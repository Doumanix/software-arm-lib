#ifndef SBLIB_KNX_USEREEPROM_SYSTEMB_H_
#define SBLIB_KNX_USEREEPROM_SYSTEMB_H_

#include <sblib/eib/userEepromMASK0701.h>
#include <sblib/eib/systemb/layout.h>
#include <sblib/eib/systemb/persist.h>
#include <sblib/eib/systemb/store.h>
#include <sblib/utils.h>
#include <cstdint>

/**
 * The BCU SYSTEM B user EEPROM
 * @details The head and the allocation range are kept by a @ref SystemBStore on the RAM mirror (@ref store), with the
 *          layout @ref LAYOUT. Its writes go through the Memory API of this user EEPROM, so they are flushed like
 *          all other writes.
 */
class UserEepromSYSTEMB : public UserEepromMASK0701
{
public:
    ///\todo check start of 0x3300, SYSTEM B has typically dynamic memory allocation
    static constexpr uint32_t USER_EEPROM_START = 0x3300; //!< 0x3300-0x3EFF
    static constexpr uint32_t USER_EEPROM_SIZE = 3072;
    static constexpr uint32_t USER_EEPROM_FLASH_SIZE = 4096; //!< size of the flash copy of the user EEPROM

    /**
     * The data relative allocation (KNX 03_05_03 v02.01.01 3.5.1.2) hands out [ALLOCATION_START, ALLOCATION_END)
     * ascending. Never allocated are the own head 0x3300-0x337F (table addresses, versions), the error codes
     * 0x3380-0x3384, the MCB field [MCB_FIELD_START, MCB_FIELD_END), the allocation sizes [ALLOCATION_SIZE_FIELD_START,
     * ALLOCATION_SIZE_FIELD_END) and the head inherited from BCU2 0x3670-0x36D5 (load states, table addresses, serial
     * number, order info, BCU2 MCBs and versions). The range from ALLOCATION_SIZE_FIELD_END to 0x366F is unused.
     */
    static constexpr uint32_t ALLOCATION_OFFSET = 0x400;
    static constexpr uint32_t ALLOCATION_START = USER_EEPROM_START + ALLOCATION_OFFSET; //!< 0x3700
    static constexpr uint32_t ALLOCATION_END = USER_EEPROM_START + USER_EEPROM_SIZE; //!< 0x3F00, behind the last octet

    /**
     * The memory control blocks (PID_MCB_TABLE, KNX 03_05_01 v01.10.01 4.2.27, Table 12) of the five tables lie one
     * behind the other in [MCB_FIELD_START, MCB_FIELD_END), each table with mcbElements() elements of MCB_ELEMENT_SIZE
     * octets: segment size (4 octets, big endian), CRC control byte, read access (bit 7..4) and write access (bit
     * 3..0), CRC (2 octets, big endian). The MCBs at 0x334D-0x3374 of former versions are not used any more.
     */
    static constexpr uint32_t MCB_FIELD_START = USER_EEPROM_START + 0x90; //!< 0x3390
    static constexpr uint32_t MCB_FIELD_END = USER_EEPROM_START + 0xC8;   //!< 0x33C8, behind the last element
    static constexpr uint32_t MCB_ELEMENT_SIZE = SystemBLayout::MCB_ELEMENT_SIZE;

    /**
     * The sizes of the segments that the data relative allocation (KNX 03_05_03 v02.01.01 3.5.1.2) handed out lie one
     * behind the other in [ALLOCATION_SIZE_FIELD_START, ALLOCATION_SIZE_FIELD_END), one per table in the order of
     * mcbElements(), 4 octets big endian each, 0 for a table without a segment. They are independent of the MCB, whose
     * elements the Management Client writes with the sizes of subsegments (03_05_01 v01.10.01 4.2.27, 4.20.3.3.7).
     */
    static constexpr uint32_t ALLOCATION_SIZE_FIELD_START = MCB_FIELD_END; //!< 0x33C8
    static constexpr uint32_t ALLOCATION_SIZE_LENGTH = SystemBLayout::ALLOCATION_SIZE_LENGTH;
    static constexpr uint32_t ALLOCATION_SIZE_FIELD_END = USER_EEPROM_START + 0xDC; //!< 0x33DC, behind the last size

    /**
     * The table of the authorization keys (KNX 03_03_07 v02.01.01 3.5.8, Figure 88): one key of KEY_SIZE octets, big
     * endian, per access level with a key, the level 0 first. SYSTEM B has ACCESS_LEVELS access levels (06 Profiles
     * v02.01.01 4.2 row 12). Interpretation: the highest number is the free access without a key (as in Figure 88), so
     * the levels 0 to 2 have a key. A key FFFFFFFFh is no key (3.5.8) and the ex-factory value (03_05_02 v02.01.02
     * 3.7.1.2.3.2.3 note 15). The keys are stored inverted: the user EEPROM of a new device is filled with 00h
     * (UserEeprom), so a new device has no key, like after a Master Reset. The table lies in the unused range behind
     * the allocation sizes, in front of the head inherited from BCU2 at 0x3670; no load procedure of the mask 07B0h
     * writes there, they only write properties and the allocated segments.
     */
    static constexpr uint32_t ACCESS_LEVELS = 4;
    static constexpr uint32_t KEY_LEVELS = ACCESS_LEVELS - 1;
    static constexpr uint32_t KEY_SIZE = SystemBLayout::KEY_SIZE;
    static constexpr uint32_t KEY_INVALID = SystemBStore::KEY_INVALID;
    static constexpr uint32_t KEY_TABLE_START = ALLOCATION_SIZE_FIELD_END;             //!< 0x33DC
    static constexpr uint32_t KEY_TABLE_END = KEY_TABLE_START + KEY_LEVELS * KEY_SIZE; //!< 0x33E8, behind the last key

    /// Access byte of the MCB of the tables 0 to 2, see SystemBStore::MCB_ACCESS_LOWEST_LEVEL
    static constexpr uint8_t MCB_ACCESS_LOWEST_LEVEL = SystemBStore::MCB_ACCESS_LOWEST_LEVEL;
    /// The tables 0 to 2 use the checksum of the MCB only, see SystemBStore::CHECKSUM_ONLY_TABLES
    static constexpr uint32_t CHECKSUM_ONLY_TABLES = SystemBStore::CHECKSUM_ONLY_TABLES;

    explicit UserEepromSYSTEMB() : UserEepromSYSTEMB(USER_EEPROM_START, USER_EEPROM_SIZE, USER_EEPROM_FLASH_SIZE) {}

    /// The store that keeps the head and the allocation range of this user EEPROM, for the System B core
    [[nodiscard]] SystemBStore& store() { return systemBStore; }
    [[nodiscard]] const SystemBStore& store() const { return systemBStore; }

    /// The table addresses lie at odd offsets, so they are read byte by byte and not as uint16_t.
    [[nodiscard]] uint16_t addrTabAddr() const override { return static_cast<uint16_t>(systemBStore.tableAddr(0)); }
    [[nodiscard]] uint16_t assocTabAddr() const override { return static_cast<uint16_t>(systemBStore.tableAddr(1)); }

    /// Setters for the table addresses, they write at the SYSTEM B offsets through the Memory API
    bool setAddrTabAddr(const uint16_t value) override { return systemBStore.setTableAddr(0, value); }
    bool setAssocTabAddr(const uint16_t value) override { return systemBStore.setTableAddr(1, value); }

    /**
     * Number of elements of the MCB of a table. The address table, the association table and the group object table
     * use the checksum only and have 1 element (03_05_01 v01.10.01 4.16.8.2.6, 4.17.5.2.6, 4.18.6.2.5). The number of
     * an application program is fixed by the device, at least 1 (4.20.3.3.7): 3 for the application program 1, which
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
        return LAYOUT.mcbElementCounts[tableIdx];
    }

    /**
     * Address of an element of the MCB of a table, from the layout of the store.
     *
     * @param element  1 to mcbElements(), like the start index of PID_MCB_TABLE
     * @return the address of the first octet of the element, 0 if @p tableIdx or @p element is invalid
     */
    [[nodiscard]] static constexpr uint32_t mcbElementAddress(const uint32_t tableIdx, const uint32_t element)
    {
        const uint32_t offset = LAYOUT.mcbElementOffset(tableIdx, element);
        if (offset == 0)
        {
            return 0;
        }
        return USER_EEPROM_START + offset;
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
        return systemBStore.setMcbSize(tableIdx, size, element);
    }

    bool setMcbCrc(const uint32_t tableIdx, const uint16_t crc, const uint32_t element = 1)
    {
        return systemBStore.setMcbCrc(tableIdx, crc, element);
    }

    bool setMcbAccess(const uint32_t tableIdx, const uint8_t access, const uint32_t element = 1)
    {
        return systemBStore.setMcbAccess(tableIdx, access, element);
    }

    /**
     * Sets the access byte of the MCB of the tables 0 to 2 to MCB_ACCESS_LOWEST_LEVEL. The access of the application
     * programs is not fixed by the spec and is not changed.
     *
     * @return false if @p tableIdx is invalid or the write is rejected
     */
    bool setDefaultMcbAccess(const uint32_t tableIdx) { return systemBStore.setDefaultMcbAccess(tableIdx); }

    /**
     * Sets all octets of all elements of the MCB of a table to 0 through the Memory API.
     *
     * @param tableIdx  see mcbElements()
     * @return false if @p tableIdx is invalid or the write is rejected
     */
    bool clearMcb(const uint32_t tableIdx) { return systemBStore.clearMcb(tableIdx); }

    /// Segment size of an element of the MCB, 0 if @p tableIdx or @p element is invalid
    [[nodiscard]] uint32_t mcbSize(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        return systemBStore.mcbSize(tableIdx, element);
    }

    /// CRC control byte of an element of the MCB (03_05_01 v01.10.01 4.2.27.1.1), 0 if @p tableIdx or @p element is
    /// invalid
    [[nodiscard]] uint8_t mcbCrcControl(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        return systemBStore.mcbCrcControl(tableIdx, element);
    }

    /// Read access (bit 7..4) and write access (bit 3..0) of an element of the MCB, 0 if it is invalid
    [[nodiscard]] uint8_t mcbAccess(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        return systemBStore.mcbAccess(tableIdx, element);
    }

    /// CRC of an element of the MCB (03_05_01 v01.10.01 4.2.27.1.2), 0 if @p tableIdx or @p element is invalid
    [[nodiscard]] uint16_t mcbCrc(const uint32_t tableIdx, const uint32_t element = 1) const
    {
        return systemBStore.mcbCrc(tableIdx, element);
    }

    /// Size of the allocated segment of the table, 0 if it has none or @p tableIdx is invalid
    [[nodiscard]] uint32_t allocationSize(const uint32_t tableIdx) const
    {
        return systemBStore.allocationSize(tableIdx);
    }

    /// Sets the size of the allocated segment through the Memory API, false if @p tableIdx is invalid or not written
    bool setAllocationSize(const uint32_t tableIdx, const uint32_t size)
    {
        return systemBStore.setAllocationSize(tableIdx, size);
    }

    /// Address of the table, 0 if it is not allocated or @p tableIdx is invalid
    [[nodiscard]] uint32_t tableAddr(const uint32_t tableIdx) const { return systemBStore.tableAddr(tableIdx); }

    /// Sets the address of the table through the Memory API, false if @p tableIdx is invalid or the write is rejected
    bool setTableAddr(const uint32_t tableIdx, const uint16_t value)
    {
        return systemBStore.setTableAddr(tableIdx, value);
    }

    /**
     * Error code of the table (PID_ERROR_CODE, DPT_ErrorClass_System, KNX 03_05_01 v01.10.01 4.2.28). It is stored in
     * the EEPROM like the load state, because it belongs to the load state Error.
     *
     * @param tableIdx  0 address table, 1 association table, 2 communication objects table,
     *                  3 EIB object table, 4 communication objects segment 0
     * @return the error code, 0 (no error) if @p tableIdx is invalid
     */
    [[nodiscard]] uint8_t errorCode(const uint32_t tableIdx) const { return systemBStore.errorCode(tableIdx); }

    /// Sets the error code of the table through the Memory API, false if @p tableIdx is invalid or the write is
    /// rejected
    bool setErrorCode(const uint32_t tableIdx, const uint8_t code) { return systemBStore.setErrorCode(tableIdx, code); }

    /// The key of the access level @p level (03_03_07 v02.01.01 3.5.8), KEY_INVALID for a level without a key
    [[nodiscard]] uint32_t accessKey(const uint32_t level) const { return systemBStore.accessKey(level); }

    /// Sets the key of the access level @p level through the Memory API, KEY_INVALID removes it; false if the level has
    /// no key or the write is rejected
    bool setAccessKey(const uint32_t level, const uint32_t key) { return systemBStore.setAccessKey(level, key); }

    /**
     * Upper end of the segments of the tables in use (address and allocationSize() != 0), at least ALLOCATION_START.
     * The table @p exceptIdx is not counted, so that its segment is free for a new allocation.
     *
     * @param exceptIdx table to ignore, a value >= 5 ignores none
     * @return first address behind the topmost segment
     */
    [[nodiscard]] uint32_t allocatedEnd(const uint32_t exceptIdx = MCB_COUNT) const
    {
        return systemBStore.allocatedEnd(exceptIdx);
    }

    /**
     * Start of the lowest segment of another table at or above @p address, size 0 segments are not counted.
     *
     * @param exceptIdx table to ignore, a value >= 5 ignores none
     * @return the start address or ALLOCATION_END if there is none
     */
    [[nodiscard]] uint32_t nextSegmentStart(const uint32_t address, const uint32_t exceptIdx = MCB_COUNT) const
    {
        return systemBStore.nextSegmentStart(address, exceptIdx);
    }

    /**
     * Lowest address in the allocation range where a segment of @p size octets fits between the segments of the
     * other tables, see SystemBStore::lowestFreeAddress().
     *
     * @param tableIdx  table whose segment is free, a value >= 5 frees none
     * @param size      size of the segment in octets
     * @return the address, or the end of the topmost segment (allocatedEnd()) if there is no gap that is large
     *         enough; the caller checks this one against ALLOCATION_END
     */
    [[nodiscard]] uint32_t lowestFreeAddress(const uint32_t tableIdx, const uint32_t size) const
    {
        return systemBStore.lowestFreeAddress(tableIdx, size);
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

    /**
     * Persist of the store: its writes go through the Memory API of the user EEPROM (and so through writeBlock() of
     * a derived class), saving is the flush of the user EEPROM. The constructor of UserEeprom loaded the mirror.
     * The user EEPROM keeps the one modified flag for the writes of the store and the direct writes, so a change is
     * flushed once, whichever way it was written.
     */
    class EepromPersist final : public SystemBPersist
    {
    public:
        explicit EepromPersist(UserEepromSYSTEMB& eeprom) :
            eeprom(eeprom)
        {}

        bool load(uint8_t* /* mirror */, const uint32_t /* size */) override { return true; }

        bool write(uint8_t* /* mirror */, const uint32_t offset, const uint8_t* src, const uint32_t count) override
        {
            return eeprom.write(eeprom.startAddr() + offset, src, count);
        }

        bool save(const uint8_t* /* mirror */, const uint32_t /* size */) override { return eeprom.writeUserEeprom(); }
        /// The writes of the Memory API mark the user EEPROM as modified, writeUserEeprom() unmarks it
        [[nodiscard]] bool modified(const bool /* storeChanged */) const override { return eeprom.isModified(); }

    private:
        UserEepromSYSTEMB& eeprom;
    };

    static constexpr uint32_t addrTabAddrOffset = 0x21;  //!< 0x3321-0x3322
    static constexpr uint32_t assocTabAddrOffset = 0x23; //!< 0x3323-0x3324

    static constexpr uint32_t MCB_COUNT = SystemBLayout::TABLE_COUNT;
    static constexpr uint32_t MCB_ELEMENT_COUNTS[MCB_COUNT] = {1, 1, 1, 3, 1}; //!< see mcbElements()

    // element 1 of the MCB of each table in the MCB field, the elements of a table follow each other
    static constexpr uint32_t addrTabMcbOffset = MCB_FIELD_START - USER_EEPROM_START;            //!< 0x3390-0x3397
    static constexpr uint32_t assocTabMcbOffset = addrTabMcbOffset + 1 * MCB_ELEMENT_SIZE; //!< 0x3398-0x339F
    static constexpr uint32_t commsTabMcbOffset = assocTabMcbOffset + 1 * MCB_ELEMENT_SIZE; //!< 0x33A0-0x33A7
    static constexpr uint32_t eibObjMcbOffset = commsTabMcbOffset + 1 * MCB_ELEMENT_SIZE;  //!< 0x33A8-0x33BF
    static constexpr uint32_t commsSeg0McbOffset = eibObjMcbOffset + 3 * MCB_ELEMENT_SIZE; //!< 0x33C0-0x33C7

    static constexpr uint32_t eibObjVerOffset = 0x75;    //!< 0x3375-0x3379 Application program 1 version
    static constexpr uint32_t commsSeg0VerOffset = 0x7A; //!< 0x337A-0x337E Application program 2 version
    static constexpr uint32_t COMMS_SEG0_PEI_TYPE_OFFSET = 0x7F; //!< 0x337F Application program 2 PEI type
    static constexpr uint32_t ERROR_CODE_OFFSET = 0x80;        //!< 0x3380-0x3384 error codes of the five tables

    /// Offset of the head that SYSTEMB inherits from BCU2 (load states, table addresses, serial number, ...), 0x3670
    static constexpr uint32_t BCU2_HEAD_OFFSET = 0x370;

    /// The fields of the head inherited from BCU2 (UserEepromBCU2, shift 0) that the store keeps: the load states first
    static constexpr uint32_t LOAD_STATE_OFFSET = BCU2_HEAD_OFFSET;             //!< 0x3670-0x3677
    static constexpr uint32_t COMMS_TAB_ADDR_OFFSET = BCU2_HEAD_OFFSET + 0x0C;  //!< 0x367C-0x367D
    static constexpr uint32_t COMMS_SEG0_ADDR_OFFSET = BCU2_HEAD_OFFSET + 0x0E; //!< 0x367E-0x367F
    static constexpr uint32_t EIB_OBJ_ADDR_OFFSET = BCU2_HEAD_OFFSET + 0x12;    //!< 0x3682-0x3683

    /// Layout of the store, the octets of the user EEPROM as before the store
    static constexpr SystemBLayout LAYOUT = {
            USER_EEPROM_START,
            USER_EEPROM_SIZE,
            ALLOCATION_START,
            ALLOCATION_END,
            LOAD_STATE_OFFSET,
            LOAD_STATE_COUNT,
            {addrTabAddrOffset, assocTabAddrOffset, COMMS_TAB_ADDR_OFFSET, EIB_OBJ_ADDR_OFFSET, COMMS_SEG0_ADDR_OFFSET},
            addrTabMcbOffset,
            {MCB_ELEMENT_COUNTS[0], MCB_ELEMENT_COUNTS[1], MCB_ELEMENT_COUNTS[2], MCB_ELEMENT_COUNTS[3],
             MCB_ELEMENT_COUNTS[4]},
            ALLOCATION_SIZE_FIELD_START - USER_EEPROM_START,
            ERROR_CODE_OFFSET,
            KEY_TABLE_START - USER_EEPROM_START,
            KEY_LEVELS};

    EepromPersist persist{*this};
    SystemBStore systemBStore{LAYOUT, userEepromData, &persist};

    static_assert(commsSeg0McbOffset + MCB_ELEMENT_COUNTS[4] * MCB_ELEMENT_SIZE == MCB_FIELD_END - USER_EEPROM_START,
                  "the MCB field must end at MCB_FIELD_END");
    static_assert(MCB_FIELD_END <= USER_EEPROM_START + BCU2_HEAD_OFFSET,
                  "the MCB field must end before the head inherited from BCU2");
    static_assert((MCB_ELEMENT_COUNTS[0] <= SystemBStore::MCB_MAX_ELEMENTS) &&
                          (MCB_ELEMENT_COUNTS[1] <= SystemBStore::MCB_MAX_ELEMENTS) &&
                          (MCB_ELEMENT_COUNTS[2] <= SystemBStore::MCB_MAX_ELEMENTS) &&
                          (MCB_ELEMENT_COUNTS[3] <= SystemBStore::MCB_MAX_ELEMENTS) &&
                          (MCB_ELEMENT_COUNTS[4] <= SystemBStore::MCB_MAX_ELEMENTS),
                  "clearMcb() needs room for the elements of each table");
    static_assert(ALLOCATION_SIZE_FIELD_START + MCB_COUNT * ALLOCATION_SIZE_LENGTH == ALLOCATION_SIZE_FIELD_END,
                  "the allocation sizes must end at ALLOCATION_SIZE_FIELD_END");
    static_assert(ALLOCATION_SIZE_FIELD_END <= USER_EEPROM_START + BCU2_HEAD_OFFSET,
                  "the allocation sizes must end before the head inherited from BCU2");

    // the store and mcbElementAddress() find the MCBs where the properties (friend PropertiesSYSTEMB) expect them
    static_assert(LAYOUT.mcbElementOffset(0, 1) == addrTabMcbOffset, "MCB of the address table moved");
    static_assert(LAYOUT.mcbElementOffset(1, 1) == assocTabMcbOffset, "MCB of the association table moved");
    static_assert(LAYOUT.mcbElementOffset(2, 1) == commsTabMcbOffset, "MCB of the group object table moved");
    static_assert(LAYOUT.mcbElementOffset(3, 1) == eibObjMcbOffset, "MCB of the application program 1 moved");
    static_assert(LAYOUT.mcbElementOffset(3, 3) == eibObjMcbOffset + 2 * MCB_ELEMENT_SIZE, "MCB element 3 moved");
    static_assert(LAYOUT.mcbElementOffset(4, 1) == commsSeg0McbOffset, "MCB of the application program 2 moved");
    static_assert(LAYOUT.mcbFieldEndOffset() == MCB_FIELD_END - USER_EEPROM_START, "the MCB field must end there");
    static_assert(LAYOUT.allocationSizeOffset + MCB_COUNT * ALLOCATION_SIZE_LENGTH ==
                          ALLOCATION_SIZE_FIELD_END - USER_EEPROM_START,
                  "the allocation sizes moved");
    static_assert(LAYOUT.keyTableOffset + LAYOUT.keyLevels * KEY_SIZE == KEY_TABLE_END - USER_EEPROM_START,
                  "the keys moved");
    static_assert(LAYOUT.keyTableOffset + LAYOUT.keyLevels * KEY_SIZE <= LOAD_STATE_OFFSET,
                  "the keys must end before the head inherited from BCU2");
};

#endif /* SBLIB_KNX_USEREEPROM_SYSTEMB_H_ */
