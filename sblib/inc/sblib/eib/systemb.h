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

    uint16_t getMaskVersion() const override { return 0x7B0; }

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

    using MASK0701::begin;

    /**
     * Start of the application, BCU2::begin() does not call the virtual _begin(), so the reset of the application
     * is marked here for the reads of "Value Read on initialisation".
     */
    void begin(int manufacturer, int deviceType, int version, uint16_t readOnlyCommObjectTableAddress) override;

    /**
     * Requests the reads of the group objects with "Value Read on initialisation" once after the start of the
     * application (Spec: 03_05_01 Resources 4.18.6.2.4.1.3), then runs the BCU loop.
     */
    void loop() override;

    /**
     * Master Reset of SYSTEM B (KNX Spec 03_05_02 3.7.1.2.3.1 Table 4). Vol 6 Profiles 4.2 (row 11c) makes the Master
     * Reset optional for System B. The Erase Codes that SYSTEM B supports (an implementation decision) are:
     *  - 01h Confirmed Restart: no Resource is reset (like the base class).
     *  - 07h Factory Reset without IA: see resetToDefaultState().
     *  - 02h Factory Reset: like 07h, in addition the IA is reset to the default IA 15.15.255 (Table 6).
     * The function only checks the request and remembers the Erase Code. The Resources are reset in
     * softSystemReset(), when the restart is executed after the response was sent (3.7.1.2.2).
     * 02h and 07h allow a Channel Number (@p channelNumber, Table 4), SYSTEM B has no application channels, so a
     * Channel Number other than 00h is answered with the Error Code 03h (Table 5, exception handling (4)) and nothing
     * is reset.
     * The Erase Codes 03h (ResetIA), 04h (ResetAP), 05h (ResetParam, there are no default values of the parameters),
     * 06h (ResetLinks), 08h and the reserved ones are answered with the Error Code 02h. Vol 6 9.1.2.5.1 (the table of
     * the KNX Secure profile) lists 01h, 02h, 07h as mandatory and serves only as orientation.
     */
    RestartPDUErrorcode masterResetErase(uint8_t eraseCode, uint8_t channelNumber) override;

    /**
     * Executes the Master Reset that masterResetErase() remembered (resets the Resources, with 02h also the IA) and
     * calls BcuDefault::softSystemReset(), which writes the user EEPROM to the flash.
     */
    void softSystemReset() override;

    /// The @ref SystemBHost of the System B core, see Host
    [[nodiscard]] SystemBHost& systemBHost() { return host; }

    /// The interface objects 0 to 5 of the System B core with their handler
    [[nodiscard]] SystemBProperties& systemBProperties() { return coreProperties; }

    /// The list of the interface objects, PropertiesSYSTEMB hands the property services to it
    [[nodiscard]] const PropertyObjectList& propertyObjects() const { return objectList; }

    /**
     * BCU2::userMemoryWriteFailed(): every load state machine in Loading goes to Error. Before, each of the objects 1
     * to 5 in Loading gets the error code 1 (PID_ERROR_CODE, KNX 03_05_01 4.2.28, see
     * SystemBProperties::setWriteFailedErrorCode()). The objects in Loaded, Unloaded or Error keep their code.
     */
    void userMemoryWriteFailed() const override;

protected:
    /**
     * The load state of @p objectIdx went to Error in BCU2::storeLoadState() because the user memory couldn't be
     * written: the object gets the error code 1 (PID_ERROR_CODE, KNX 03_05_01 4.2.28, see
     * SystemBProperties::setWriteFailedErrorCode()).
     */
    void loadStateWriteFailed(uint8_t objectIdx) const override;

    /**
     * Processes @ref APCI_KEY_WRITE_PDU, all other telegrams are processed by BCU2::processApci().
     *
     * An A_PropertyValue_Write hands its request to the properties first (PropertiesSYSTEMB::setWriteRequest()), so
     * the property write takes the value out of the request and not out of the receive buffer of the bus.
     *
     * A_Key_Write stores the key of the level in the key table (03_03_07 3.5.8, see keyWrite()). The device has no
     * access protected areas, so it grants the access level 0 whatever key is used (Vol 6 Profiles 4.2 note 10, see
     * A_Authorize_Request in BcuDefault::processApci()); the stored keys don't change that.
     */
    bool processApci(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength,
                     uint8_t* sendBuffer) override;

    /** The SYSTEMB address table holds only group addresses, see AddrTablesSYSTEMB. */
    bool ownAddressInAddrTable() const override { return false; }

private:
    /**
     * Reset to default state: all five interface objects get the load state Unloaded (the application is reset to the
     * default application, which is none) and the error code 0. The size and the CRC in the MCB are cleared. The
     * address table and the association table (GrAT and GrOAT, 03_05_01 4.16.1 and 4.17.1) are set to the empty
     * default state, that is Unloaded and length 0. The table addresses of all five objects are set to 0 like after an
     * Unload, no memory is allocated (03_05_03 3.5.1.2 p. 40, 03_05_01 4.20.3.3.6). So the whole memory of the
     * allocation [UserEepromSYSTEMB::ALLOCATION_START, UserEepromSYSTEMB::ALLOCATION_END) is unused and set to 00h
     * (03_05_02 3.7.1.2.3.2.2), whichever table held the data and also after an Unload. All Authorisation Keys get
     * their default FFFFFFFFh (03_05_02 3.7.1.2.3.2.3, see keyWrite()). The Erase Codes 02h and 07h
     * reset the device to its ex-factory state, which Resources are reset is implementation dependent (03_05_02
     * 3.7.1.2.3.1 Table 4 p. 82).
     */
    void resetToDefaultState();

    /**
     * A_Key_Write (KNX 03_03_07 3.5.8): stores @p key as the key of the access level @p level in the key table of the
     * user EEPROM (UserEepromSYSTEMB::setAccessKey()), FFFFFFFFh sets the entry invalid.
     *
     * @return the level for the A_Key_Response-PDU, FFh if the level has no key or the key can't be written
     */
    uint8_t keyWrite(uint8_t level, uint32_t key) const;

    /** Erase Code 02h or 07h remembered by masterResetErase(), executed in softSystemReset(), 0 for none */
    uint8_t pendingEraseCode = 0;

    /** Set by begin(), the reads of "Value Read on initialisation" are requested once in the next loop() */
    bool valueReadInitPending = false;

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

    private:
        SYSTEMB& owner;
    };

    Host host{*this}; //!< see systemBHost()

    /// see systemBProperties(), on the store of the user EEPROM
    SystemBProperties coreProperties{static_cast<UserEepromSYSTEMB*>(userEeprom)->store(), host,
                                     PropertiesSYSTEMB::VALUE_OFFSETS};

    PropertyObjectList objectList{coreProperties.objects(), SystemBProperties::OBJECT_COUNT}; //!< see propertyObjects()
};

#endif /* SBLIB_KNX_SYSTEMB_H_ */
