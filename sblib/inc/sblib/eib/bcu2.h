/*
 *  bcu2.h - BCU 2 specific stuff.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *
 *
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_BCU2_H_
#define SBLIB_KNX_BCU2_H_

#include <sblib/eib/bcu1.h>
#include <sblib/eib/userEepromBCU2.h>
#include <sblib/eib/userRamBCU2.h>
#include <sblib/eib/propertiesBCU2.h>
#include <sblib/eib/com_objectsBCU2.h>
#include <sblib/eib/addr_tablesBCU2.h>
#include <sblib/eib/userMemoryExtension.h>

/**
 * Class for controlling all BCU related things.
 *
 * In order to use the EIB bus, you need to call bcu.begin() once in your application's
 * setup() function.
 */
class BCU2 : public BcuDefault
{
public:
    BCU2();
    BCU2(UserRamBCU2* userRam, UserEepromBCU2* userEeprom, ComObjectsBCU2* comObjects, AddrTablesBCU2* addrTables, PropertiesBCU2* properties);

    /**
     * Begin using the EIB bus coupling unit, and set the manufacturer-ID, device type,
     * program version and a optional read-only CommObjectTable address which
     * can't be changed by ETS/KNX telegrams
     *
     * @param manufacturer - the manufacturer ID (16 bit)
     * @param deviceType - the device type (16 bit)
     * @param version - the version of the application program (8 bit)
     * @param readOnlyCommObjectTableAddress - optional (16bit), to set a read-only CommObjectTable address which won't be changed by KNX telegrams
     *                                         This is a workaround for ETS product databases, which send the "wrong" ComObjectTable address.
     *                                         Compare inside the extracted *.knxprod product database M-xxxx_x_xxxx-xx-xxxx.xml
     *                                         node <KNX/ManufacturerData/Manufacturer/ApplicationPrograms/ApplicationProgram/Static/ComObjectTable CodeSegment="M-xxxx_x-xxxx-xx-xxxx_xx-HHHH"
     *                                         HHHH = communication object table address in hexadecimal
     *                                         and
     *                                         node <KNX/ManufacturerData/Manufacturer/ApplicationPrograms/ApplicationProgram/Static/LoadProcedures/LdCtrlTaskSegment LsmIdx="3" Address="dddddd" />
     *                                         dddddd = communication object table address in decimal ETS wants us to use
     *                                         convert dddddd to hexadecimal => WWWW
     *                                         in case HHHH != WWWW ,
     *                                         use bcu.begin(MANUFACTURER, DEVICETYPE, APPVERSION, 0xHHHH) to set the correct read-only ComObjectTable address (HHHH)
     */
    virtual void begin(int manufacturer, int deviceType, int version, uint16_t readOnlyCommObjectTableAddress);

    /**
     * Begin using the EIB bus coupling unit, and set the manufacturer-ID, device type,
     * program version and a optional read-only CommObjectTable address which
     * can't be changed by ETS/KNX telegrams
     *
     * @param manufacturer - the manufacturer ID (16 bit)
     * @param deviceType - the device type (16 bit)
     * @param version - the version of the application program (8 bit)
     */
    void begin(int manufacturer, int deviceType, int version) override;

    /**
     * BcuDefault::loop() and a step of the backends of the user EEPROM and of the extension, if there are any
     * (@ref UserEepromBackend::loop), while the bus isn't sending a frame. Flushes a change of the extension alone.
     * The first loop after @ref setMemMapper reads the address table again
     * (@ref AddrTablesBCU2::refreshGroupAddresses).
     */
    void loop() override;

    bool applicationRunning() const override;

    /**
     * @brief Tell if the application object is loaded.
     * @details PID_RUN_STATE_CONTROL reads Halted while it is not (KNX 3/5/1 4.24.2.3.3 f), see
     *          PropertyDef::valuePointer().
     *
     * @return True if the load state of the application object (interface object 3) is "Loaded"
     */
    [[nodiscard]] virtual bool applicationLoaded() const;

    /**
     * Sets the load state of an interface object, the user EEPROM is modified only if the state changes.
     *
     * @details Unwritten parameters of the MemMapper go to the flash before (bus paused). A backend of the user
     *          EEPROM may persist the load state right away (@ref UserEepromSpi, a page of @ref UserEepromFlash), and
     *          a power loss must not leave a loaded state with missing parameters. With the RAM mirror,
     *          @ref flushUserMemory kept this order alone.
     *          An extension of the user memory (@ref setUserMemoryExtension) is made persistent first as well. A load
     *          state that left Loaded goes to the flash with the user EEPROM before both (@ref UserEeprom::leftLoaded).
     *          If that fails or the load state can't be written, it is an error during the load process: this and
     *          every load state machine in Loading go to Error (KNX 03_05_01 4.23.2.3.2, @ref userMemoryWriteFailed),
     *          then @ref loadStateWriteFailed for this object.
     * @return The load state set: @p state or LS_ERROR
     */
    uint8_t storeLoadState(uint8_t objectIdx, uint8_t state);

    /**
     * A failed write of the user memory (a flush, or a write the backend of the user EEPROM or of the extension
     * reported as failed) is an error during the load process: every load state machine in Loading goes to Error
     * (KNX 03_05_01 4.23.2.3.2). Error is stored like every load state (4.23.1); if it can't be written, the user
     * EEPROM keeps it in RAM (@ref UserEepromBCU2::setLoadState). Loaded and Unloaded stay. A write rejected for its
     * address or length isn't a failed write.
     */
    void userMemoryWriteFailed() const override;

    /**
     * A further range of configuration memory beside the user EEPROM, e.g. instead of a @ref MemMapper range when the
     * user EEPROM is in an external EEPROM. Memory telegrams and @ref readUserMemory / @ref writeUserMemory reach it,
     * @ref flushUserMemory and @ref storeLoadState make it persistent before the user EEPROM.
     * It can be set before or after @ref begin. Before, nothing is read here: @ref begin calls the begin() of its
     * backend together with the one of the user EEPROM and enables the copy of the group addresses (see the note)
     * before the bus starts. After, this calls the begin() of its backend and enables the copy first; the extension
     * counts, also for memory telegrams, only after that, and the copy is read again with it. So the bus interrupt
     * never reads a backend that can't be read in an interrupt, also not during its begin().
     * A change of the extension alone is flushed by @ref loop after the same delay as the user EEPROM
     * (@ref UserMemoryExtension::writeDelayElapsed); after a failed flush it waits for a change like the user EEPROM
     * (@ref flushUserMemoryFromLoop).
     * @note The bus interrupt reads the address table, a defective one could run into the extension. For an extension
     *       that can't be read in an interrupt (e.g. @ref UserEepromSpi) the address table decides
     *       (@ref AddrTablesBCU2::extensionUnreadableInInterrupt): BCU2 and MASK0701 put the group addresses into RAM,
     *       System B keeps no copy and searches only the user EEPROM then. The @ref MemMapper: see @ref setMemMapper.
     *
     * @param extension The range, @c nullptr for none; it has to live as long as the bcu
     */
    void setUserMemoryExtension(UserMemoryExtension* extension);

    /**
     * Sets the @ref MemMapper like @ref BcuDefault::setMemMapper, before or after @ref begin.
     * @details The MemMapper reads the flash, the bus interrupt mustn't call it. With a MemMapper the search of the
     *          group addresses reads only the user EEPROM and the user RAM, a table outside of them, e.g. in a range
     *          of the MemMapper, is kept in RAM (@ref AddrTablesBCU2::memMapperUnreadableInInterrupt): set here after
     *          @ref begin, by @ref begin otherwise. The next @ref loop reads the table again, for ranges the
     *          application adds after this call.
     * @note Hides @ref BcuDefault::setMemMapper like @ref readUserMemory: a call through a @ref BcuDefault only sets
     *       the MemMapper.
     *
     * @param mapper The MemMapper, @c nullptr for none; the search stays as it is then
     */
    void setMemMapper(MemMapper* mapper);

    /** @return The range set by @ref setUserMemoryExtension, @c nullptr if none */
    [[nodiscard]] UserMemoryExtension* userMemoryExtension() const { return memoryExtension; }

    /**
     * Read bytes of the user memory by virtual address, without a pointer into the memory: user EEPROM, user RAM,
     * the extension (@ref setUserMemoryExtension) or a range of the @ref MemMapper, chosen by @p virtAddress.
     *
     * @return true if all bytes were read, false if they are not completely in one of the memories.
     * @note Hides @ref BcuDefault::readUserMemory (not virtual, so the BCU1 has no further vtable entry): a call
     *       through a @ref BcuDefault reaches only the user EEPROM and the user RAM.
     */
    [[nodiscard]] bool readUserMemory(uint32_t virtAddress, uint8_t* buffer, uint32_t length) const;

    /**
     * Write bytes of the user memory by virtual address, without a pointer into the memory: user EEPROM, user RAM or
     * the extension (@ref setUserMemoryExtension), chosen by @p virtAddress. The @ref MemMapper is not written here,
     * memory telegrams reach it.
     *
     * @return true if all bytes were written, false if they are not completely in one of the memories.
     * @note Writing the user EEPROM or the extension marks it as modified only if a byte really changes.
     *       Hides @ref BcuDefault::writeUserMemory like @ref readUserMemory.
     */
    bool writeUserMemory(uint32_t virtAddress, const uint8_t* buffer, uint32_t length);

    /** The extension (@ref setUserMemoryExtension) first, the rest like @ref BcuDefault::processApciMemoryReadPDU */
    bool processApciMemoryReadPDU(int addressStart, uint8_t* payLoad, int lengthPayLoad) override;

    /**
     * The extension (@ref setUserMemoryExtension) first, the rest like @ref BcuDefault::processApciMemoryWritePDU.
     * @details A load state that left Loaded goes to the flash with the user EEPROM before a write of the
     *          @ref MemMapper or of the extension (@ref writesMapperOrExtension). If that fails, it is an error during
     *          the load process (@ref userMemoryWriteFailed) and nothing is written.
     */
    bool processApciMemoryWritePDU(int addressStart, uint8_t* payLoad, int lengthPayLoad) override;

    /**
     * Set our own physical address. Normally the physical address is set by ETS when
     * programming the device.
     *
     * @param addr - the physical address
     */
    void setOwnAddress(uint16_t addr) override;

    /**
     * Process a broadcast telegram.
     */
    bool processBroadCastTelegram(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength) override;

    //  BCU 2, mask version 2.0
    unsigned short getMaskVersion() const override { return 0x20; }

    /**
     * Get the read-only CommObjectTable address, which can be set calling Begin(...)
     * @return The read-only CommObjectTable address which can't be changed by KNX telegrams
     */
    uint16_t getCommObjectTableAddressStatic() const;

    /** Start address of the user RAM when ETS talks with us. */
    const int userRamStartDefault = 0;

    /** The size of the user RAM in bytes. */
    const int userRamSize = 0x100;

    /** The start of the HighRam, will be ignored by us, its only needed for device programming */
    const int highRamStart = 0x0900;

    /** The length of the HighRam */
    const int highRamLength = 0xBC;

    /**
     * Set the hardware type (Object ID 0, Property 78 (PID_HARDWARE_TYPE) formerly done by memcpy(userEeprom.order()...)
     *
     * @param hardwareType  Buffer containing the hardware type
     * @param size          Size of the provided buffer
     */
    virtual void setHardwareType(const uint8_t* hardwareType, uint8_t size);

    UserRamBCU2* userRam;

    UserEepromBCU2* userEeprom;

    PropertiesBCU2* properties;

protected:
    /**
     * Tell if the individual address is stored in the address table, at the offset of the
     * first address behind the 1 byte count. The table is then written by setOwnAddress() and
     * read by begin() while the address table is loading.
     *
     * @return true if the individual address is part of the address table
     */
    virtual bool ownAddressInAddrTable() const { return true; }

    /**
     * Called by @ref storeLoadState when it sets the load state of @p objectIdx to Error because the user memory
     * couldn't be written (an error during the load process, KNX 03_05_01 4.23.2.3.2), not if the load event itself
     * resulted in Error. It follows @ref userMemoryWriteFailed, which only handles the load state machines in Loading.
     * BCU2 and MASK0701 do nothing, System B sets PID_ERROR_CODE of the object (@ref SYSTEMB::loadStateWriteFailed).
     *
     * @param objectIdx The index of the interface object whose load state is Error now
     */
    virtual void loadStateWriteFailed([[maybe_unused]] uint8_t objectIdx) const {}

    /**
     * Processes @ref APCI_PROPERTY_VALUE_READ_PDU,
     *           @ref APCI_PROPERTY_VALUE_WRITE_PDU,
     *           @ref APCI_PROPERTY_DESCRIPTION_READ_PDU telegrams.
     *
     * For all other telegrams @ref BcuDefault::processApci is invoked.
     *
     * @param apciCmd       @ref ApciCommand of the telegram
     * @param telegram      The APCI-telegram
     * @param telLength     Telegram length
     * @param sendBuffer    Pointer to the buffer for a potential response telegram
     * @return True if a response telegram was prepared, otherwise false
     */
    bool processApci(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength,
                     uint8_t* sendBuffer) override;

    void sendApciIndividualAddressSerialNumberReadResponse();

    /**
     * @brief Compare a serial number with the own one.
     * @param serialNumber  @ref KNX_SERIAL_NUMBER_LENGTH bytes of the serial number to compare.
     * @return True if @p serialNumber is the own serial number, otherwise false.
     */
    [[nodiscard]] bool serialNumberMatches(const uint8_t* serialNumber) const;

    uint16_t commObjectTableAddressStatic = 0; //!> The read-only CommObjectTable address which can't be changed by KNX telegrams

    /**
     * Pauses the bus while a backend of the user EEPROM writes the flash outside of @ref flushUserMemory.
     * @details Only BCU2 and the masks derived from it can have a backend (@ref UserEepromBackend), so the BCU1
     *          has no guard and no vtable for it.
     */
    class BusFlashGuard final : public FlashGuard
    {
    public:
        explicit BusFlashGuard(BCU2* bcu) : bcu(bcu) {}
        void pauseForFlash() override;
        void resumeAfterFlash() override;

    private:
        BCU2* const bcu;
    };

    BusFlashGuard flashGuard; //!< given to the backend of the user EEPROM in @ref begin

    /** Persists the extension before the user EEPROM, see @ref BcuDefault::flushUserMemoryExtension. */
    [[nodiscard]] bool flushUserMemoryExtension() const override;

    /**
     * Reads or writes a memory telegram if there is an extension (@ref setUserMemoryExtension): in pieces, the part in
     * the extension directly, the parts in front of and behind it through @ref BcuDefault.
     *
     * @return true if all pieces were done, false at the first one that failed (the pieces before are done)
     */
    bool extensionMemoryOperation(uint32_t addressStart, uint8_t* payLoad, uint32_t lengthPayLoad, bool readMem);

    /**
     * Writes the user EEPROM if a load state left Loaded (@ref UserEeprom::leftLoaded), with the bus paused.
     *
     * @return false if the user EEPROM couldn't be written
     */
    bool storeLeftLoaded();

    /**
     * @return true if a memory telegram of @p length bytes from @p addressStart writes the @ref MemMapper or the
     *         extension (@ref setUserMemoryExtension): both write a page to the flash as soon as a write reaches the
     *         next one.
     */
    [[nodiscard]] bool writesMapperOrExtension(uint32_t addressStart, uint32_t length) const;

    UserMemoryExtension* memoryExtension = nullptr; //!< see @ref setUserMemoryExtension
    bool refreshGroupAddressesInLoop = false;       //!< set by @ref setMemMapper, see there
};

#endif /* SBLIB_KNX_BCU2_H_ */
