/*
 *  addr_tables.h - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_ADDR_TABLES_BCU2_H_
#define SBLIB_KNX_ADDR_TABLES_BCU2_H_

#include <sblib/eib/addr_tables.h>

class BCU2;

class AddrTablesBCU2 : public AddrTables
{
public:
    explicit AddrTablesBCU2(BCU2* bcuInstance) : bcu(bcuInstance) {}

    /** Frees the RAM copy of the group addresses. */
    ~AddrTablesBCU2() override;

    /**
     * @brief Get the index of a group address in the address table, see @ref AddrTables::indexOfAddr.
     * @details With the RAM copy of the group addresses (@ref enableGroupAddressCache) it searches the copy. With a
     *          @ref MemMapper and no copy it reads only the user EEPROM and the user RAM
     *          (@ref memMapperUnreadableInInterrupt).
     */
    int indexOfAddr(int addr) override;

    /**
     * @brief Get the length of the address table, see @ref AddrTables::tableLength.
     * @details With the RAM copy of the group addresses (@ref enableGroupAddressCache) the length of the last
     *          refresh: the bus interrupt reads it for group telegrams with an unknown address. With a @ref MemMapper
     *          and no copy from the user EEPROM or the user RAM only, like @ref indexOfAddr.
     */
    [[nodiscard]] bool tableLength(uint16_t& length) override;

    [[nodiscard]] bool readAssocTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;
    [[nodiscard]] bool readAddrTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;

    /**
     * @brief Write a part of the address table, without a pointer into the memory.
     * @param offset Offset of the first byte to write, 0 is the number of entries.
     * @param buffer Bytes to write, at least @p length bytes.
     * @param length Number of bytes to write.
     * @return true if the bytes were written, false if they are outside of the user memory.
     * @note Marks the user EEPROM as modified only if a byte really changes, see @ref UserEeprom::writeBlock.
     */
    bool writeAddrTable(uint32_t offset, const uint8_t* buffer, uint32_t length);

    /**
     * From now on @ref indexOfAddr searches a copy of the group addresses in RAM (2 bytes per address).
     *
     * @details The bus interrupt calls @ref indexOfAddr for every group telegram. If the user EEPROM can't be read
     *          in an interrupt (@ref UserEepromBackend::readableInInterrupt, e.g. an SPI EEPROM), @ref BCU2 enables the
     *          copy. It is read again by @ref refreshGroupAddresses, which @ref BCU2::storeLoadState calls whenever
     *          the load state of the address table changes. A table changed without load control stays unseen until
     *          the next start. The copy has the layout of the table (@ref AddrTables::AddrTables(uint8_t, uint8_t)).
     * @note Only @ref indexOfAddr and @ref tableLength use the copy, @ref readAddrTable reads the user EEPROM; after a
     *       change without load control both differ until the next start.
     */
    void enableGroupAddressCache();

    /**
     * @brief The user memory has an extension the bus interrupt can't read (@ref BCU2::setUserMemoryExtension).
     * @details A defective address table could run into the extension, then the search in the bus interrupt would
     *          read it. BCU2 and MASK0701 enable the RAM copy of the group addresses (@ref enableGroupAddressCache).
     *          A table class that doesn't search the copy overrides this, @ref AddrTablesSYSTEMB searches only the
     *          user EEPROM then.
     */
    virtual void extensionUnreadableInInterrupt();

    /**
     * @brief There is a @ref MemMapper (@ref BCU2::setMemMapper), it reads the flash and the bus interrupt can't
     *        read it.
     * @details From now on @ref indexOfAddr and @ref tableLength read only the user EEPROM and the user RAM, a
     *          table in them counts at once like without a MemMapper. A table that isn't completely in them, e.g. in
     *          a range of the MemMapper, gets the RAM copy of the group addresses instead (like
     *          @ref enableGroupAddressCache, in the layout of the table): @ref refreshGroupAddresses decides it anew.
     *          Such a table changed without load control stays unseen until the next refresh.
     */
    void memMapperUnreadableInInterrupt();

    /**
     * @brief Reads the group addresses into the RAM copy again, if it is enabled. Not in an interrupt.
     * @details The new copy is complete before it replaces the old one, then the old one is freed. If the new copy
     *          can't be allocated, an empty copy without a table replaces the old one: until the next refresh that
     *          succeeds, the bus accepts only broadcasts and telegrams to our own address. With only a
     *          @ref MemMapper (@ref memMapperUnreadableInInterrupt) a table in the user EEPROM or the user RAM has no
     *          copy.
     */
    void refreshGroupAddresses();

protected:
    /** For a table with another layout, see @ref AddrTables::AddrTables(uint8_t, uint8_t). */
    AddrTablesBCU2(BCU2* bcuInstance, const uint8_t lengthOctets, const uint8_t ownAddressEntries) :
        AddrTables(lengthOctets, ownAddressEntries),
        bcu(bcuInstance)
    {}

    /**
     * @return true while @ref indexOfAddr and @ref tableLength read only the user EEPROM and the user RAM
     *         (@ref memMapperUnreadableInInterrupt): a table class with its own @ref readAddrTable reads only those.
     */
    [[nodiscard]] bool readsOnlyUserMemory() const { return readsUserMemoryOnly; }

private:
    /**
     * RAM copy of the address table, replaced as a whole: the bus interrupt reads the pointer once.
     * The largest copy of a BCU2 table (length 255) has 12 bytes for the structure and 508 bytes for the 254 addresses
     * on the LPC1115 and the RP2350, in two blocks of the heap. During @ref refreshGroupAddresses the old and the new
     * copy exist at the same time.
     */
    struct GroupAddressCopy
    {
        uint16_t tableLength; //!< Length field of the table, see @ref AddrTables::tableLength
        uint16_t count;       //!< Number of group addresses in @ref addresses, 0 if they couldn't be read
        bool tableRead;       //!< false if the length couldn't be read: there is no table in the user memory
        uint16_t* addresses;  //!< The group addresses from index 1 on
    };

    /** Copy without a table, used if a copy can't be allocated. Static, it is never freed. */
    static const GroupAddressCopy NoTable;

    /** @return A new copy of the address table, @ref NoTable if it can't be allocated. */
    const GroupAddressCopy* readGroupAddresses();

    /** @return true if the length field and the last byte of the address table are in the user EEPROM or user RAM */
    bool tableInUserMemory();

    /**
     * Limits the reads of @ref readAddrTable to the user EEPROM and the user RAM if @p limit; the caller sets
     * @ref readsUserMemoryOnly back to the returned value. No object with a destructor: in the bus interrupt it would
     * bring the cleanup code of the exceptions, which lies in the flash.
     *
     * @return The limit before
     */
    bool limitReads(bool limit);

    /** Frees @p copy, unless it is @ref NoTable or nullptr. */
    static void release(const GroupAddressCopy* copy);

    BCU2* bcu;
    bool groupAddressCacheEnabled = false;
    bool memMapperUnreadable = false; //!< set by @ref memMapperUnreadableInInterrupt
    bool readsUserMemoryOnly = false; //!< @ref readAddrTable reads only the user EEPROM and the user RAM
    const GroupAddressCopy* volatile groupAddresses = nullptr; //!< RAM copy, nullptr if there is none
};

#endif /* SBLIB_KNX_ADDR_TABLES_BCU2_H_ */
