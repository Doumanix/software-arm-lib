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
 * @file   userEepromSpi.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_KNX_USEREEPROM_SPI_H_
#define SBLIB_KNX_USEREEPROM_SPI_H_

#include <sblib/eib/userEepromBackend.h>
#include <sblib/spi_eeprom.h>

/**
 * The user EEPROM in an external serial EEPROM or FRAM of the 25xx family (@ref SpiEeprom).
 *
 * @details No RAM mirror and no cache: every write goes directly to the chip, in the order of the calls. So the
 *          load states, which ETS writes last, also reach the chip last. Bytes that don't change aren't written.
 *
 *          Layout in the chip, starting at @p chipAddress:
 *          @code
 *            +0   header: "SBUE", layout version, 0, size (16 bit, low byte first), CRC-16/CCITT of these 8 bytes
 *            +128 the user EEPROM, @ref size bytes
 *          @endcode
 *          The header has a write page of its own (128 bytes on the M95512-R): a power loss in a write cycle destroys
 *          the whole page, but data writes never touch the header page.
 *          The CRC only covers the header. It tells a used chip from an empty or foreign one. Only @ref begin formats
 *          such a chip, before the bus starts: zeros first, the header last (about 150 ms for 3 KB on a M95512-R).
 *          Formatting on the first write would block the processing of a telegram during an ETS download so long
 *          that ETS loses the next one. If @ref reload finds no valid header later on, the chip counts as failed.
 *          A CRC over the data would have to follow every write, and a power loss in between would invalidate the
 *          whole configuration.
 *
 * @note The chip is accessed only after @ref begin (called by @ref BcuDefault::begin before the bus starts).
 *       Reads before read zeros and are counted in @ref earlyReads.
 * @note If the chip doesn't answer, a write fails or the header is lost, @ref failed is set until a restart: from
 *       then on reads return zeros, writes are dropped and @ref flush returns false. A write of the @ref UserEeprom
 *       reports the failure to its caller, e.g. a Memory_Write.
 * @note A write waits for the write cycle of the previous one, @ref flush for the last one. @ref busy tells
 *       without waiting whether the chip is still in a write cycle, so @ref UserEeprom::writeDelayElapsed
 *       doesn't let @ref BcuDefault::loop block in @ref flush.
 * @note Not readable in an interrupt (@ref readableInInterrupt is false): an SPI transfer there would break one of the
 *       main program. @ref BCU2 keeps the group addresses in RAM then,
 *       see @ref AddrTablesBCU2::enableGroupAddressCache.
 */
class UserEepromSpi : public UserEepromBackend
{
public:
    /**
     * @param eeprom      The chip, @ref begin of the backend calls its begin()
     * @param size        Size of the user EEPROM in bytes
     * @param chipAddress Address in the chip of the header, the user EEPROM follows @ref HEADER_SIZE bytes later
     */
    UserEepromSpi(SpiEeprom& eeprom, uint32_t size, uint32_t chipAddress = 0);

    /** Starts the chip, checks the header and formats an empty or foreign chip, the only place that formats. */
    void begin() override;
    void read(uint32_t offset, uint8_t* buffer, uint32_t length) const override;

    /**
     * Writes the bytes that differ from the chip right away.
     *
     * @return true if at least one byte was written to the chip. false if nothing changed, @ref begin wasn't
     *         called yet or the chip had failed before (@ref failed). If the chip fails during the write,
     *         the bytes written so far count: @ref flush reports the failure.
     */
    bool write(uint32_t offset, const uint8_t* buffer, uint32_t length) override;

    /**
     * Waits until the last write cycle of the chip has finished.
     *
     * @return true if the chip is ready, false if it failed (@ref failed), e.g. it stayed in its write cycle
     *         for longer than the write timeout of its type.
     */
    bool flush() override;

    /**
     * @return true while the chip is in a write cycle, asked without waiting. false once the write cycle runs for
     *         longer than the write timeout of the chip: @ref UserEeprom::writeDelayElapsed lets
     *         @ref BcuDefault::loop call @ref flush then, which reports the failure.
     */
    [[nodiscard]] bool busy() const override;

    /**
     * Checks the header again. There is nothing cached, so there is nothing to discard. Without a valid header the
     * chip counts as failed (@ref failed): it isn't formatted, only @ref begin formats.
     */
    void reload() override;

    /** @return true if the chip holds a user EEPROM with a valid header */
    [[nodiscard]] bool formatted() const { return valid; }

    /** @return Number of reads before @ref begin, they returned zeros */
    [[nodiscard]] uint32_t earlyReads() const { return earlyReadCount; }

    static constexpr uint32_t HEADER_SIZE = 128; //!< bytes reserved for the header in front of the data, one write page
    static constexpr uint8_t LAYOUT_VERSION = 2; //!< layout version in the chip, a chip with another one is formatted

private:
    /** Reads the header, @ref formatted tells the result. If the chip doesn't answer, the backend fails. */
    void readHeader();

    /** The 8 bytes of the header with its CRC, 10 bytes in total */
    void makeHeader(uint8_t* header) const;

    /** Writes zeros into the whole user EEPROM, then the header. @return false if the chip failed */
    bool format();

    /**
     * Writes @p length bytes at @p chipOffset (relative to the data) if they differ from the chip.
     *
     * @return true if at least one byte was written, also if the chip failed afterwards
     */
    bool writeChanged(uint32_t chipOffset, const uint8_t* buffer, uint32_t length);

    SpiEeprom& eeprom;
    const uint32_t chipAddress;          //!< address of the header in the chip
    bool started = false;                //!< @ref begin was called
    bool valid = false;                  //!< see @ref formatted
    mutable uint32_t earlyReadCount = 0; //!< see @ref earlyReads
};

#endif /* SBLIB_KNX_USEREEPROM_SPI_H_ */
/** @}*/
