/******************************************************************************
 * @addtogroup SBLIB_MAIN_GROUP Main Group Description
 * @defgroup SBLIB_SUB_GROUP_1 Sub Group 1 Description
 * @ingroup SBLIB_MAIN_GROUP
 * @brief   
 * @details 
 *
 *
 * @{
 *
 * @file   memory.h
 * @author Darthyson <darth@maptrack.de>
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#ifndef SBLIB_KNX_MEMORY_H_
#define SBLIB_KNX_MEMORY_H_

#include <cstdint>
#include <type_traits>

/**
 * Byte order of a multibyte value in memory.
 */
enum class ByteOrder : uint8_t
{
    LittleEndian, //!< Lowest address holds the least significant byte
    BigEndian     //!< Lowest address holds the most significant byte
};

/**
 * Class for basic memory operations.
 *
 * @details @ref read and @ref write copy a block between the memory and a buffer of the caller. The typed
 *          @ref read and @ref write for 8, 16 and 32 bit values with an explicit byte order are built upon them,
 *          without alignment restrictions. getUInt8/16/32 and setUInt8/16/32 are big endian shortcuts of them.
 *          All of them use the primitives @ref readBlock and @ref writeBlock, which every memory implements.
 *          The caller provides the buffer, so no pointer into the memory is needed and it doesn't matter
 *          where the data physically is.
 */
class Memory
{
public:
    Memory() = delete;
    virtual ~Memory() = default;
    Memory(uint32_t start, uint32_t size);

    /**
     * Access the memory like an ordinary array
     *
     * @param address  The address of the data byte to access.
     * @return The data byte at the given address.
     * @note @ref startAddress will be subtracted from @ref address
     */
    virtual uint8_t& operator[](uint32_t address) const = 0;

    /**
     * Access the memory like an ordinary array
     *
     * @param address  The address of the data byte to access.
     * @return The data byte at the given address.
     * @note @ref startAddress will be subtracted from @ref address
     */
    virtual uint8_t& operator[](uint32_t address) = 0;

    /**
     * Gets a byte from the memory at given @ref address
     *
     * @param address   Address to get the byte from
     * @return          Content as byte at the given @ref address
     * @note @ref startAddress will be subtracted from @ref address
     */
    [[nodiscard]] uint8_t getUInt8(uint32_t address) const;

    /**
     * Gets a word from the memory at given @ref address and address + 1
     *
     * @param address   Address to get the byte from
     * @return          Content as word at the @ref address
     * @note @ref startAddress will be subtracted from @ref address
     */
    [[nodiscard]] uint16_t getUInt16(uint32_t address) const;

    /**
     * Gets a double word (big endian, like @ref getUInt16) from the memory at given @ref address up to address + 3
     *
     * @param address   Address to get the first byte from
     * @return          Content as double word at the @ref address, 0 if the range is not accessible
     * @note @ref startAddress will be subtracted from @ref address
     */
    [[nodiscard]] uint32_t getUInt32(uint32_t address) const;

    /**
     * Copies @ref count bytes from the memory at given @ref address to @ref dst
     *
     * @param address   Address of the first byte to copy
     * @param dst       Destination buffer, must be at least @ref count bytes large
     * @param count     Number of bytes to copy
     * @return          True if the whole range is accessible and was copied, otherwise false
     *                  and nothing is copied. Unlike @ref operator[] this does not end in fatalError().
     * @note @ref startAddress will be subtracted from @ref address
     */
    [[nodiscard]] bool read(uint32_t address, uint8_t* dst, uint32_t count) const;

    /**
     * Reads a value, works on any address without alignment restrictions
     *
     * @tparam T        uint8_t, uint16_t or uint32_t
     * @param address   Address of the first byte of the value
     * @param byteOrder Byte order of the value in memory
     * @return          The value, 0 if it isn't completely inside of the memory
     * @note @ref startAddress will be subtracted from @ref address
     */
    template <typename T>
    [[nodiscard]] T read(uint32_t address, ByteOrder byteOrder) const;

    /**
     * Sets a byte in the memory at given @ref address
     *
     * @param address   Address of the byte
     * @param value     New content
     * @return          True if @ref address is accessible and the byte was set, otherwise false
     * @note @ref startAddress will be subtracted from @ref address
     */
    bool setUInt8(uint32_t address, uint8_t value);

    /**
     * Sets a word (big endian, like @ref getUInt16) in the memory at given @ref address and address + 1
     *
     * @param address   Address of the first byte
     * @param value     New content
     * @return          True if the range is accessible and the word was set, otherwise false and nothing is changed
     * @note @ref startAddress will be subtracted from @ref address
     */
    bool setUInt16(uint32_t address, uint16_t value);

    /**
     * Sets a double word (big endian, like @ref getUInt32) in the memory at given @ref address up to address + 3
     *
     * @param address   Address of the first byte
     * @param value     New content
     * @return          True if the range is accessible and the double word was set, otherwise false and nothing is changed
     * @note @ref startAddress will be subtracted from @ref address
     */
    bool setUInt32(uint32_t address, uint32_t value);

    /**
     * Copies @ref count bytes from @ref src to the memory at given @ref address
     *
     * @param address   Address of the first byte to set
     * @param src       Source buffer with at least @ref count bytes
     * @param count     Number of bytes to copy
     * @return          True if the whole range is accessible and was copied, otherwise false and nothing is changed
     * @note @ref startAddress will be subtracted from @ref address
     */
    bool write(uint32_t address, const uint8_t* src, uint32_t count);

    /**
     * Writes a value, works on any address without alignment restrictions
     *
     * @tparam T        uint8_t, uint16_t or uint32_t
     * @param address   Address of the first byte of the value
     * @param value     New content
     * @param byteOrder Byte order of the value in memory
     * @return          True if the value is completely inside of the memory and was written, otherwise false
     *                  and nothing is changed
     * @note @ref startAddress will be subtracted from @ref address
     */
    template <typename T>
    [[nodiscard]] bool write(uint32_t address, T value, ByteOrder byteOrder);

    /**
     * Sets @ref count bytes of the memory at given @ref address to @ref value
     *
     * @details The range is checked once with @ref blockAccessible(), then written with @ref writeBlock() in pieces
     *          of up to @ref FillChunkSize bytes from a small buffer on the stack.
     *
     * @param address   Address of the first byte to set
     * @param count     Number of bytes to set
     * @param value     Value for every byte
     * @return          True if the whole range is accessible and was set, otherwise false. An invalid range is
     *                  rejected before anything is written. If @ref writeBlock() fails, the pieces before are set.
     * @note @ref startAddress will be subtracted from @ref address
     */
    bool fill(uint32_t address, uint32_t count, uint8_t value);

    /**
     * Checks, if an @ref address is accessible in the memory
     *
     * @param address   Address to check for valid access
     * @return          True if @ref address is accessible, otherwise false
     */
    [[nodiscard]] virtual bool inRange(uint32_t address) const;

    /**
     * Checks, if a given address range is accessible in the memory
     *
     * @param start     Start address of the range to check
     * @param end       End address of the range to check
     * @return          True if range is accessible, otherwise false
     */
    [[nodiscard]] virtual bool inRange(uint32_t start, uint32_t end) const;

    /**
     * Get the start address of the memory
     *
     * @return Start address of the memory
     */
    [[nodiscard]] uint32_t startAddr() const;

    /**
     * Get the end address of the memory
     *
     * @return end address of the memory
     */
    [[nodiscard]] uint32_t endAddr() const;

    /**
     * Get the size of the memory
     *
     * @return size of the memory in bytes
     */
    [[nodiscard]] uint32_t size() const;

protected:
    /**
     * Checks, if @ref count bytes starting at @ref address (absolute, not yet normalized) are accessible
     *
     * @param address   Address of the first byte
     * @param count     Number of bytes
     * @return          True if all bytes are accessible, overflow safe. An empty range is always valid.
     */
    [[nodiscard]] bool rangeValid(uint32_t address, uint32_t count) const;

    /**
     * Checks, if @p count bytes starting at @p address can be read and written
     *
     * @param address   Address of the first byte (absolute)
     * @param count     Number of bytes
     * @return          @ref rangeValid() here; a memory with an accessible address outside of its range extends it
     */
    [[nodiscard]] virtual bool blockAccessible(uint32_t address, uint32_t count) const;

    /**
     * Copies a block of bytes out of the memory, the primitive of all read functions
     *
     * @param address   Address of the first byte
     * @param dst       Buffer of the caller, receives @p count bytes
     * @param count     Number of bytes to read
     * @return          True if successful, false if the block isn't completely accessible.
     *                  Then @p dst stays untouched. A @p count of 0 does nothing and is successful.
     */
    [[nodiscard]] virtual bool readBlock(uint32_t address, uint8_t* dst, uint32_t count) const = 0;

    /**
     * Copies a block of bytes into the memory, the primitive of all write functions
     *
     * @param address   Address of the first byte
     * @param src       Buffer of the caller, provides @p count bytes
     * @param count     Number of bytes to write
     * @return          True if successful, false if the block isn't completely accessible.
     *                  Then the memory stays untouched. A @p count of 0 does nothing and is successful.
     */
    [[nodiscard]] virtual bool writeBlock(uint32_t address, const uint8_t* src, uint32_t count) = 0;

    uint32_t startAddress; //!< virtual start address of the memory
    uint32_t endAddress;   //!< virtual end address of the memory
    uint32_t sizeTotal;    //!< size in bytes of the memory

    /**
     * Changes the given absolute memory address to the real internal index
     *
     * @param address The absolute memory address
     */
    void normalizeAddress(uint32_t* address) const { (*address -= startAddress); }

private:
    /** Size of the stack buffer in bytes, with which @ref fill() calls @ref writeBlock() */
    static constexpr uint32_t FillChunkSize = 16;

    template <typename T>
    static constexpr bool isSupportedValueType =
            std::is_same_v<T, uint8_t> || std::is_same_v<T, uint16_t> || std::is_same_v<T, uint32_t>;
};

template <typename T>
T Memory::read(const uint32_t address, const ByteOrder byteOrder) const
{
    static_assert(isSupportedValueType<T>, "Memory::read supports uint8_t, uint16_t and uint32_t");

    uint8_t bytes[sizeof(T)];
    if (!read(address, bytes, sizeof(T)))
    {
        return 0;
    }

    uint32_t value = 0;
    for (uint32_t i = 0; i < sizeof(T); i++)
    {
        uint32_t index = sizeof(T) - 1 - i;
        if (byteOrder == ByteOrder::BigEndian)
        {
            index = i;
        }
        value = (value << 8) | bytes[index];
    }
    return static_cast<T>(value);
}

template <typename T>
bool Memory::write(const uint32_t address, const T value, const ByteOrder byteOrder)
{
    static_assert(isSupportedValueType<T>, "Memory::write supports uint8_t, uint16_t and uint32_t");

    uint8_t bytes[sizeof(T)];
    uint32_t remaining = value;
    for (uint32_t i = 0; i < sizeof(T); i++)
    {
        uint32_t index = sizeof(T) - 1 - i;
        if (byteOrder == ByteOrder::LittleEndian)
        {
            index = i;
        }
        bytes[index] = static_cast<uint8_t>(remaining);
        remaining >>= 8;
    }
    return write(address, bytes, sizeof(T));
}


#endif /* SBLIB_KNX_MEMORY_H_ */
/** @}*/
