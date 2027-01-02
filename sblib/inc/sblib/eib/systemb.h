/*
 *  systemb.h - BCU specific stuff.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_SYSTEMB_H_
#define SBLIB_KNX_SYSTEMB_H_

#include <sblib/eib/mask0701.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userRamSYSTEMB.h>
#include <sblib/eib/com_objectsSYSTEMB.h>
#include <sblib/eib/addr_tablesSYSTEMB.h>
#include <sblib/eib/propertiesSYSTEMB.h>
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>

/**
 * Class for controlling all BCU related things.
 *
 * In order to use the EIB bus, you need to call bcu.begin() once in your application's
 * setup() function.
 */
class SYSTEMB : public MASK0701
{
public:
    SYSTEMB();
    SYSTEMB(UserRamSYSTEMB* userRam, UserEepromSYSTEMB* userEeprom, ComObjectsSYSTEMB* comObjects, AddrTablesSYSTEMB* addrTables,
            PropertiesSYSTEMB* properties);

    uint16_t getMaskVersion() const override { return MASK_VERSION; }

    /// System B (KNX 03_05_01 v01.10.01 4.1, 06 Profiles v02.01.01 4.2)
    static constexpr uint16_t MASK_VERSION = 0x7B0;

    /**
     * The application runs if it is enabled, the run state is "running" and the address table, the association table,
     * the group object table and the application program 1 (interface objects 1 to 4) are loaded.
     */
    bool applicationRunning() const override;

    /**
     * @copydoc BCU2::applicationLoaded
     * @note The application object of SYSTEM B is the application program 1 (interface object 4).
     */
    [[nodiscard]] bool applicationLoaded() const override;

    /**
     * The memory of the BCU like BCU2::processApciMemoryReadPDU(), without the load state machine of the mask 0701h:
     * DMP_LoadStateMachineRead_RCo_Mem and _Write_RCo_Mem (B6E9h, 0104h) are for the mask 070nh only (KNX 03_05_02
     * v02.01.02 3.31.2 p. 134), SYSTEM B loads through PID_LOAD_STATE_CONTROL. The addresses are memory like any other.
     *
     * @note The user EEPROM and the user RAM have precedence over a @ref MemMapper (@ref setMemMapper) in both
     *       directions: a range of the MemMapper that overlaps them, e.g. one that an image with a smaller user EEPROM
     *       added to the flash, is ignored there. The core and the memory services see the same octets, the rest of
     *       the range stays reachable.
     */
    bool processApciMemoryReadPDU(int addressStart, uint8_t* payLoad, int lengthPayLoad) override;
    /// See processApciMemoryReadPDU(), like BCU2::processApciMemoryWritePDU()
    bool processApciMemoryWritePDU(int addressStart, uint8_t* payLoad, int lengthPayLoad) override;

    using MASK0701::begin;

    /**
     * Start of the application, BCU2::begin() does not call the virtual _begin(), so the reset of the application
     * is marked here for the reads of "Value Read on initialisation". The bus takes the repetitions of the stored
     * PID_MAX_RETRY_COUNT (SystemBServices::begin()).
     */
    void begin(int manufacturer, int deviceType, int version, uint16_t readOnlyCommObjectTableAddress) override;

    /**
     * Requests the reads of the group objects with "Value Read on initialisation" once after the start of the
     * application (Spec: 03_05_01 v01.10.01 Resources 4.18.6.2.4.1.3), hands new repetitions to the bus when it doesn't
     * send (applyMaxRetry()), then runs the BCU loop.
     */
    void loop() override;

    /// The bus repeats a frame at most 3 times: the receivers are made for the third repetition (KNX 03_02_02
    /// v01.03.03 2.4.2 note 15), and 3 is the default of the bus
    static constexpr uint8_t MAX_BUS_RETRIES = 3;

    /**
     * Master Reset of SYSTEM B, see SystemBServices::masterResetErase(): the function only checks the request and
     * remembers the Erase Code. The Resources are reset in softSystemReset(), when the restart is executed after the
     * response was sent (KNX 03_05_02 v02.01.02 3.7.1.2.2).
     */
    RestartPDUErrorcode masterResetErase(uint8_t eraseCode, uint8_t channelNumber) override;

    /**
     * Executes the Master Reset that masterResetErase() remembered (SystemBServices::afterResponseSent(), resets the
     * Resources, with 02h also the IA) and calls BcuDefault::softSystemReset(), which writes the user EEPROM to the
     * flash.
     */
    void softSystemReset() override;

    /// The interface objects 0 to 5 of the System B core with their handler
    [[nodiscard]] SystemBProperties& systemBProperties() { return coreProperties; }

    /// The list of the interface objects, PropertiesSYSTEMB hands the property services to it
    [[nodiscard]] const PropertyObjectList& propertyObjects() const { return objectList; }

    /**
     * BCU2::userMemoryWriteFailed(): every load state machine in Loading goes to Error. Before, each of the objects 1
     * to 5 in Loading gets the error code 1 (PID_ERROR_CODE, KNX 03_05_01 v01.10.01 4.2.28, see
     * SystemBProperties::setWriteFailedErrorCode()). The objects in Loaded, Unloaded or Error keep their code.
     */
    void userMemoryWriteFailed() const override;

protected:
    /**
     * The load state of @p objectIdx went to Error in BCU2::storeLoadState() because the user memory couldn't be
     * written: the object gets the error code 1 (PID_ERROR_CODE, KNX 03_05_01 v01.10.01 4.2.28, see
     * SystemBProperties::setWriteFailedErrorCode()).
     */
    void loadStateWriteFailed(uint8_t objectIdx) const override;

    /**
     * Hands the request to the services of the System B core first (SystemBServices::processApci(): memory, device
     * descriptor, restart, authorize, key write, the property services, the user memory and the user manufacturer
     * information) with the APDU of @p telegram, which fills the response in @p sendBuffer. The other services are
     * processed by MASK0701::processApci().
     */
    bool processApci(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength,
                     uint8_t* sendBuffer) override;

    /** The SYSTEMB address table holds only group addresses, see AddrTablesSYSTEMB. */
    bool ownAddressInAddrTable() const override { return false; }

private:
    /**
     * Reads or writes the memory in pieces: the user EEPROM and the user RAM directly, every other piece through
     * BCU2 (extension, MemMapper, see processApciMemoryReadPDU()). Only used with a MemMapper.
     */
    bool memoryOperation(uint32_t address, uint8_t* data, uint32_t count, bool readMem);

    /// The memory of the user EEPROM or the user RAM at @p address, nullptr if it is neither; @p piece is the length
    /// of the access up to the end of that memory, or up to the start of the next one
    Memory* coreMemoryPiece(uint32_t address, uint32_t count, uint32_t& piece) const;

    /// Reads or writes @p count octets of @p core; a failed write of the user EEPROM is an error of the load
    bool coreMemoryOperation(Memory& core, uint32_t address, uint8_t* data, uint32_t count, bool readMem);

    /**
     * Hands the repetitions of Host::setMaxRetry() to the bus if it doesn't send a frame, so a frame that is being
     * sent keeps the repetitions it started with; otherwise loop() tries again. The bus starts a frame only from the
     * foreground, so no frame starts between the check and the setters.
     */
    void applyMaxRetry();

    /** Set by begin(), the reads of "Value Read on initialisation" are requested once in the next loop() */
    bool valueReadInitPending = false;

    bool maxRetryPending = false;   //!< Host::setMaxRetry() set repetitions that the bus doesn't have yet
    uint8_t pendingBusyRetries = 0; //!< repetitions after a BUSY for the bus, see maxRetryPending
    uint8_t pendingNakRetries = 0;  //!< repetitions after a NACK or no acknowledge for the bus

    /**
     * The @ref SystemBHost of the System B core: it reaches the load states, the programming mode, the restart, the
     * user RAM and the tables through the methods of BcuBase, BCU2 and SYSTEMB. A member and not a base class of
     * SYSTEMB, so the class keeps a single inheritance (a second base class costs RTTI code for multiple
     * inheritance on platforms with RTTI).
     */
    class Host final : public SystemBHost
    {
    public:
        explicit Host(SYSTEMB& owner) :
            owner(owner)
        {}

        [[nodiscard]] uint8_t loadState(uint8_t objectIdx) const override;
        uint8_t storeLoadState(uint8_t objectIdx, uint8_t state) override;
        [[nodiscard]] bool applicationLoaded() const override;
        void userMemoryWriteFailed() const override;
        [[nodiscard]] bool programmingMode() override;
        bool setProgrammingMode(bool newMode) override;
        void requestRestart(RestartType type) override;
        [[nodiscard]] uint8_t ramValue(SystemBRamValue value) const override;
        void setRamValue(SystemBRamValue value, uint8_t octet) override;
        [[nodiscard]] bool readTable(uint8_t objectIdx, uint32_t offset, uint8_t* buffer, uint32_t length) override;

        /// The memory of the BCU: the extension, the user EEPROM, the user RAM and the mapper
        /// (SYSTEMB::processApciMemoryReadPDU(), without the load state machine of the mask 0701h)
        [[nodiscard]] bool readMemory(uint32_t address, uint8_t* dst, uint32_t count) override;
        /// See readMemory(), SYSTEMB::processApciMemoryWritePDU()
        bool writeMemory(uint32_t address, const uint8_t* src, uint32_t count) override;
#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
        /**
         * The memory that readMemory() and writeMemory() reach, and not more: no address above FFFFh, as A_Memory_Read
         * and A_Memory_Write have a 16 bit address. The extension, the user EEPROM, the user RAM (with the status
         * address alone) and the mapper allow a read and a write alike, no range of the BCU is read only or write
         * only, so the answer is Success or AddressVoid. A range that is not there in whole is AddressVoid, so a
         * write doesn't change a part of it.
         */
        [[nodiscard]] SystemBReturnCode memoryAccess(uint32_t address, uint32_t count,
                                                     SystemBMemoryAccess access) override;
#endif
        void setOwnAddress(uint16_t address) override;
        /// The manufacturing data of the user EEPROM (UserEeprom::manuDataH(), UserEeprom::manuDataL(), the octets
        /// 1 and 2 of the BCU memory map)
        [[nodiscard]] uint16_t manufacturerSpecificInfo() const override;
        /// Each value at most MAX_BUS_RETRIES for the bus, which takes them in applyMaxRetry()
        void setMaxRetry(uint8_t busy, uint8_t nak) override;

    private:
#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
        /**
         * Finds the memory of the BCU that holds @p start: the mapper, the user EEPROM, the user RAM or the extension.
         * The order has no influence: all of them allow a read and a write alike. A_Memory_Read and A_Memory_Write
         * ask the extension first (BCU2::processApciMemoryReadPDU()), the others in
         * BcuDefault::processApciMemoryOperation().
         * @param last      the last address of the request
         * @param pieceLast the last address of the piece that the memory holds, at most @p last
         * @return false if no memory holds @p start
         */
        [[nodiscard]] bool memoryPiece(uint32_t start, uint32_t last, uint32_t& pieceLast);
#endif
        SYSTEMB& owner;
    };

    Host host{*this}; //!< the services reach the device through it

    /// see systemBProperties(), on the store of the user EEPROM
    SystemBProperties coreProperties{static_cast<UserEepromSYSTEMB*>(userEeprom)->store(), host,
                                     PropertiesSYSTEMB::VALUE_OFFSETS};

    PropertyObjectList objectList{coreProperties.objects(), SystemBProperties::OBJECT_COUNT}; //!< see propertyObjects()

    /// the services of the System B core, see processApci()
    SystemBServices services{static_cast<UserEepromSYSTEMB*>(userEeprom)->store(), objectList, host, MASK_VERSION};
};

#endif /* SBLIB_KNX_SYSTEMB_H_ */
