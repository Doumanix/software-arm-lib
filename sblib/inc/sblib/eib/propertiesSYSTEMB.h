/*
 *  properties.h - BCU 2 properties of EIB objects.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_PROPERTIES_SYSTEMB_H_
#define SBLIB_KNX_PROPERTIES_SYSTEMB_H_

#include <sblib/eib/propertiesMASK0701.h>
#include <sblib/eib/userEepromSYSTEMB.h>

class MASK0701;
class SYSTEMB;

/**
 * Value address of a PropertyDef that points to the offset in the userEeprom of SYSTEMB.
 *
 * @param offset  offset in the userEeprom, e.g. UserEepromSYSTEMB::addrTabAddrOffset
 * @return the address with the pointer flag PPT_USER_EEPROM
 */
constexpr uint16_t userEepromSystembOffset(const uint32_t offset)
{
    return static_cast<uint16_t>(offset + PPT_USER_EEPROM);
}

class PropertiesSYSTEMB : public PropertiesMASK0701
{
public:
    explicit PropertiesSYSTEMB(SYSTEMB* bcuInstance) : PropertiesMASK0701((MASK0701*)bcuInstance), bcu(bcuInstance) {}

    LoadState handleDataRelativeAllocation(const int objectIdx, const uint8_t* payLoad, const int len) override;
    LoadState handleLoadStateMachine(const int objectIdx, const uint8_t* data, const int len) override;
    virtual uint16_t crc16(const uint8_t* ptr, int len);
    int loadProperty(int objectIdx, const uint8_t* data, int len) override;
    bool propertyDescReadTelegram(int objectIdx, PropertyID propertyId, int index, uint8_t* sendBuffer) override;
    bool propertyValueReadTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer) override;

    /**
     * Processes an A_PropertyValue_Write like PropertiesBCU2::propertyValueWriteTelegram().
     *
     * @details A write of PID_LOAD_STATE_CONTROL is a load event of DMP_LoadStateMachineWrite_RCo_IO (KNX 03_05_02
     *          3.28.3). Like a load event of DMP_LoadStateMachineWrite_RCo_Mem (3.28.2,
     *          MASK0701::processApciMemoryWritePDU()) it is stored by BCU2::storeLoadState(): MemMapper and extension
     *          of the user memory first, Error and PID_ERROR_CODE 1 (KNX 03_05_01 4.2.28,
     *          SYSTEMB::loadStateWriteFailed()) if the user memory can't be written. The response holds the stored load
     *          state. SYSTEMB keeps no RAM copy of the group addresses except with a MemMapper, for a table outside of
     *          the user EEPROM and the user RAM (AddrTablesBCU2::memMapperUnreadableInInterrupt());
     *          AddrTablesSYSTEMB::indexOfAddr() reads the user memory otherwise.
     *          A write of PID_RUN_STATE_CONTROL of the application program 1 is a run state event (KNX 03_05_01
     *          4.24.2.3.2 Table 96, transitions Table 97). The property has the type PDT_CONTROL (4.24.2.1), it
     *          is read as the run state of one octet (Table 95), a write holds the event in its first octet:
     *          - 00h No Operation and unknown events (4.24.2.3.3): no change.
     *          - 01h Restart: if the object is loaded, the device restarts after the response like with A_Restart
     *            (BcuBase::scheduleRestart()), so the application starts again over Halted and Ready to Running.
     *            Not loaded, it stays Halted and starts when it is loaded.
     *          - 02h Stop: Terminated if the object is loaded (Figure 65 note c), SYSTEMB::applicationRunning() is
     *            false until a Restart, an Unload or a reset. Not loaded, it stays Halted.
     *          The response holds the run state read back, Halted while the object is not loaded.
     */
    bool propertyValueWriteTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer) override;

    /**
     * @brief Sets the A_PropertyValue_Write that propertyValueWriteTelegram() processes next.
     * @details The write takes its value from the request, SYSTEMB::processApci() sets it in front of the write and
     *          clears it behind it. Without a request the write has no data.
     * @param telegram        the received standard or extended frame, nullptr for none
     * @param telegramLength  the length of the frame including the checksum
     */
    void setWriteRequest(const uint8_t* telegram, int telegramLength);

    /**
     * Sets PID_ERROR_CODE of the interface object @p objectIdx (1 to 5) when a failed write of the user memory takes
     * its load state to Error: SYSTEMB::userMemoryWriteFailed() for the objects in Loading,
     * SYSTEMB::loadStateWriteFailed() for the object BCU2::storeLoadState() couldn't store.
     *
     * @details The code is 1, "general device fault (e.g. RAM, EEPROM, UI, watchdog, ...)" of DPT_ErrorClass_System
     *          (KNX 03_07_02 20.011): writing the non-volatile memory failed, not its size (that is 6). KNX 03_05_01
     *          4.2.28 assigns no code to a cause, so this is an interpretation. The property holds "the last error
     *          that occurred before the load state 'Error' is set" (4.2.28): a write failure while the load event
     *          cleans up (e.g. after the code 6 or 8 of the data relative allocation) replaces the code of the load
     *          event. Both callers only reach objects that change to Error with this load event, an object that is in
     *          Error already keeps its code. The code is in the user EEPROM like the load state: if the flush fails, it
     *          stays in the RAM mirror until the next flush. Unload sets it to 0. The device object and other indexes
     *          have no error code and are ignored.
     */
    void setWriteFailedErrorCode(int objectIdx) const;

protected:
    const PropertyDef* const* propertiesTab() const override { return PROPERTIES_TAB_SYSTEMB; }

private:
    SYSTEMB* bcu;
    const uint8_t* writeData = nullptr; //!< value of the A_PropertyValue_Write, see setWriteRequest()
    int writeDataLength = 0;            //!< octets of writeData

    /**
     * A write of the user memory failed during the load process: like the failed write of a property in
     * PropertiesBCU2::propertyValueWriteTelegram(), every load state machine in Loading goes to Error with
     * PID_ERROR_CODE 1 (KNX 03_05_01 4.23.2.3.2, SYSTEMB::userMemoryWriteFailed()). A debug build stops then
     * (failHardInDebug()).
     *
     * @return LS_ERROR, the result of the load event
     */
    LoadState downloadWriteFailed() const;

    /**
     * Maximum number of elements of a property of the property tables: the elements of the MCB for PID_MCB_TABLE of
     * the interface objects 1 to 5 (UserEepromSYSTEMB::mcbElements()), the entries that fit into the whole range of
     * the data relative allocation [UserEepromSYSTEMB::ALLOCATION_START, UserEepromSYSTEMB::ALLOCATION_END) for
     * PID_TABLE of the table objects (see tableEntrySize()), 1 for all other properties. The maximum of PID_TABLE is
     * fixed in the device and does not depend on the allocated segment, so it is never 0. The other arrays have a
     * fixed length, so the current number is the maximum number.
     *
     * @return the number of elements
     */
    int propertyElements(int objectIdx, PropertyID propertyId) const;

    /**
     * Size of an entry of PID_TABLE of the table object @p objectIdx: a group address of the address table (KNX
     * 03_05_01 4.16.8.2.4, Table 78), an association of the association table (4.17.5.2.5, Table 82), a group
     * object descriptor of the group object table (4.18.6.2.4.1.1, Table 86).
     *
     * @return the size in octets, 0 if the object has no PID_TABLE
     */
    [[nodiscard]] static uint32_t tableEntrySize(int objectIdx);

    /**
     * Read a part of the table of PID_TABLE of the table object @p objectIdx: AddrTables::readAddrTable() for the
     * address table, AddrTables::readAssocTable() for the association table, ComObjects::readObjectConfigTable() for
     * the group object table.
     *
     * @param offset  offset of the first octet, 0 is the length field
     * @return false if the octets are not readable or the object has no PID_TABLE
     */
    [[nodiscard]] bool readTable(int objectIdx, uint32_t offset, uint8_t* buffer, uint32_t length) const;

    /**
     * Number of entries that fit into the segment allocated for the table object @p objectIdx at the moment
     * (UserEepromSYSTEMB::allocationSize()), 0 without an allocation. It limits the reading of PID_TABLE to the
     * segment.
     *
     * @return the number of entries
     */
    [[nodiscard]] uint32_t allocatedTableEntries(int objectIdx) const;

    /**
     * Current number of entries of PID_TABLE of the table object @p objectIdx, the length at the start of the table
     * (see readTable()). The content is valid in the load state Loaded only (KNX 03_05_01 4.16.8.2.4, 4.17.5.2.5,
     * 4.18.6.2.4.1.1), so the number is 0 in the other load states and without a table. It is at most the number of
     * entries in the allocated segment (see allocatedTableEntries()).
     */
    [[nodiscard]] uint32_t tableEntryCount(int objectIdx) const;

    /**
     * Response to A_PropertyValue_Read of PID_TABLE of the table object @p objectIdx (KNX 03_05_01 4.16.8.2.4,
     * 4.17.5.2.5, 4.18.6.2.4.1.1): element 0 holds the current number of entries, the element n the n-th entry of
     * tableEntrySize() octets, read through readTable().
     *
     * @return false if the elements are not readable or do not fit into the response
     */
    bool tableReadTelegram(int objectIdx, int count, int start, uint8_t* sendBuffer);

    /**
     * Read @p count elements of PID_MCB_TABLE of the interface object @p objectIdx through the Memory API.
     *
     * @param first  first element, 1 to UserEepromSYSTEMB::mcbElements()
     * @param dst    buffer for count * 8 octets
     * @return false if the elements are not readable
     */
    bool readMcbElements(int objectIdx, int first, int count, uint8_t* dst) const;

    /**
     * A_PropertyValue_Write of PID_MCB_TABLE of the interface object @p objectIdx: @p len octets of the elements from
     * the 1-based element @p first on, @p dataLen is the number of octets the telegram holds behind the value octet.
     * The response holds the value read back.
     *
     * @return false if the load state is not Loading, @p len does not match @p dataLen, or the write failed
     */
    bool mcbWriteTelegram(int objectIdx, int count, int first, const uint8_t* data, int len, int dataLen,
                          uint8_t* sendBuffer);

    static constexpr int SBLIB_VERSION_MAJOR_Pos = 8;         //!< high byte of SBLIB_VERSION
    static constexpr uint16_t SBLIB_VERSION_MINOR_Msk = 0xFF; //!< low byte of SBLIB_VERSION
    static constexpr int DPT217_VERSION_Pos = 6;              //!< the version number lies above the revision number
    static constexpr uint16_t DPT217_VERSION_MAX = 31;        //!< the version number has 5 bit
    static constexpr uint16_t DPT217_REVISION_MAX = 63;       //!< the revision number has 6 bit

    /**
     * PID_VERSION of the device object: sblib version as DPT_Version (217.001, U5U5U6, KNX Spec 03_07_02 3.42),
     * magic number 0, version number = high byte and revision number = low byte of SBLIB_VERSION
     */
    static constexpr uint16_t VERSION_DPT217 =
        ((SBLIB_VERSION >> SBLIB_VERSION_MAJOR_Pos) << DPT217_VERSION_Pos) | (SBLIB_VERSION & SBLIB_VERSION_MINOR_Msk);
    static_assert((SBLIB_VERSION >> SBLIB_VERSION_MAJOR_Pos) <= DPT217_VERSION_MAX,
                  "the high byte of SBLIB_VERSION must fit into the 5 bit version number");
    static_assert((SBLIB_VERSION & SBLIB_VERSION_MINOR_Msk) <= DPT217_REVISION_MAX,
                  "the low byte of SBLIB_VERSION must fit into the 6 bit revision number");

    /**
     * The properties of the device object (index 0)
     * See KNX Spec 06 Profiles/Annex A.2 (07B0h)
     */
    static constexpr PropertyDef DEVICE_OBJECT_PROPS[17] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_DEVICE},
        {PID_DEVICE_CONTROL, PDT_GENERIC_01 | PC_WRITABLE | PC_POINTER,
         PPT_USER_RAM_SHADOW + UserRam::DeviceControlShadowIndex},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_DEVICE)},
        {PID_SERVICE_CONTROL, PDT_UNSIGNED_INT | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(serviceControlOffset)},
        {PID_FIRMWARE_REVISION, PDT_UNSIGNED_CHAR, SBLIB_VERSION},
        {PID_SERIAL_NUMBER, PDT_GENERIC_06 | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(serialOffset)},
        // PDT_GENERIC_02 and not PDT_UNSIGNED_INT to avoid swapping the byte order
        {PID_MANUFACTURER_ID, PDT_GENERIC_02 | PC_POINTER, PD_USER_EEPROM_OFFSET(manufacturerHOffset)},
        // the last two bytes represent the sblib version in hex
        {PID_ORDER_INFO, PDT_GENERIC_10 | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(orderInfoOffset)},
        {PID_PEI_TYPE, PDT_UNSIGNED_CHAR | PC_POINTER, PPT_USER_RAM_SHADOW + UserRam::PeiTypeShadowIndex},
        {PID_PORT_CONFIGURATION, PDT_UNSIGNED_CHAR | PC_POINTER, PD_USER_EEPROM_OFFSET(portADDROffset)},
        {PID_HARDWARE_TYPE, PDT_GENERIC_06 | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(orderOffset)},
        // 2 bytes, 15..254 (KNX 03_05_01 4.3.7)
        {PID_MAX_APDULENGTH, PDT_UNSIGNED_INT, SBLIB_MAX_APDU_LENGTH},
        // PDT_VERSION does not fit into PropertyDef::control (bit 5 is PC_POINTER), so PDT_GENERIC_02 is used (alt. in
        // 03_05_01 4.2.25). Bytes of PDT_GENERIC_02 are sent as stored, so the constant is stored byte swapped.
        {PID_VERSION, PDT_GENERIC_02, ((VERSION_DPT217 & 0xFF) << 8) | (VERSION_DPT217 >> 8)},
        // stored at 010Eh and 010Fh like in a BCU, the property format differs from the stored one for
        // PID_MAX_RETRY_COUNT, see propertyValueReadTelegram() and propertyValueWriteTelegram()
        {PID_ROUTING_COUNT, PDT_UNSIGNED_CHAR | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::routeCntOffset)},
        {PID_MAX_RETRY_COUNT, PDT_GENERIC_01 | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::maxRetransmitOffset)},
        // not stored, bit 0 is the programming mode of the BCU, see propertyValueReadTelegram(). PDT_BITSET8 does
        // not fit into PropertyDef::control (bit 5 is PC_POINTER), so PDT_GENERIC_01 is used.
        {PID_PROGMODE, PDT_GENERIC_01 | PC_WRITABLE, 0},
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the address table object (index 1)
     * See KNX Spec 03_05_03 3.9.3.3 and 06 Profiles/Annex A.2 (07B0h)
     *
     * PID_ERROR_CODE (28) of the objects 1 to 5 is read-only (3/x in A.2.4 to A.2.8). It is a PDT_ENUM8 (alt.
     * PDT_UNSIGNED_CHAR, KNX 03_05_01 4.2.28), which does not fit into PropertyDef::control, so PDT_UNSIGNED_CHAR is
     * used. The value is the DPT_ErrorClass_System (20.011) stored in the EEPROM, see UserEepromSYSTEMB::errorCode().
     *
     * PID_TABLE_REFERENCE is a PDT_UNSIGNED_LONG (20 bit address, upper bits 0, KNX 03_05_01 4.2.7), but the EEPROM
     * only holds the 16 bit address, see propertyValueReadTelegram().
     *
     * PID_TABLE (3/(3), 06 Profiles A.2.4, column 07B0h) is read only. Its PDT_UNSIGNED_INT holds a group address
     * (KNX 03_05_01 4.16.8.2.4, Table 77 and Table 78). The value is read from the table at the table reference, see
     * tableReadTelegram(). The maximum number of elements is fixed, see propertyElements().
     */
    static constexpr PropertyDef ADDR_TAB_PROPS[7] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_ADDR_TABLE},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_ADDR_TABLE)},
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_LONG | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::addrTabAddrOffset)},
        {PID_TABLE, PDT_UNSIGNED_INT, 0},
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE,
         userEepromSystembOffset(UserEepromSYSTEMB::addrTabMcbOffset)},
        {PID_ERROR_CODE, PDT_UNSIGNED_CHAR | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::ERROR_CODE_OFFSET + 0)},
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the association table object (index 2)
     *
     * PID_TABLE (3/(3), 06 Profiles A.2.5, column 07B0h) is read only. Its PDT_GENERIC_04 shows the format 1 of the
     * table (KNX 03_05_01 4.17.5.2.5, Table 82). The value is not stored at a fixed place but read from the table at
     * the table reference, see tableReadTelegram(). The maximum number of elements is fixed, see
     * propertyElements().
     */
    static constexpr PropertyDef ASSOC_TAB_PROPS[7] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_ASSOC_TABLE},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_ASSOC_TABLE)},
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_LONG | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::assocTabAddrOffset)},
        {PID_TABLE, PDT_GENERIC_04, 0},
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE,
         userEepromSystembOffset(UserEepromSYSTEMB::assocTabMcbOffset)},
        {PID_ERROR_CODE, PDT_UNSIGNED_CHAR | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::ERROR_CODE_OFFSET + 1)},
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the group object table object (index 3)
     *
     * PID_TABLE (3/(3), 06 Profiles A.2.8, column 07B0h) is read only. Its PDT_GENERIC_02 holds a group object
     * descriptor of the format 1 (KNX 03_05_01 4.18.6.2.4.1.1, Table 85 to Table 87). The value is read from the table
     * at the table reference, see tableReadTelegram(). The maximum number of elements is fixed, see
     * propertyElements().
     */
    static constexpr PropertyDef GROUP_OBJECT_TAB_PROPS[7] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_GROUP_OBJECT_TABLE},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + 3)},
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_LONG | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(commsTabAddrOffset)},
        {PID_TABLE, PDT_GENERIC_02, 0},
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE,
         userEepromSystembOffset(UserEepromSYSTEMB::commsTabMcbOffset)},
        {PID_ERROR_CODE, PDT_UNSIGNED_CHAR | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::ERROR_CODE_OFFSET + 2)},
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the application program 1 object (index 4)
     *
     * PID_RUN_STATE_CONTROL is "(3/3)" (06 Profiles A.2.6, column 07B0h): optional, if implemented it must be
     * writable. A write is a run state event (KNX 03_05_01 4.24.2.3.2), see propertyValueWriteTelegram().
     * The type is PDT_CONTROL, PDT_UNSIGNED_CHAR is for the masks 0020h and 0701h only (KNX 03_05_01 note 94).
     */
    static constexpr PropertyDef APP_PROGRAM1_PROPS[9] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_APPLICATION},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + 4)},
        {PID_RUN_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PPT_USER_RAM_SHADOW + UserRam::RunStateShadowIndex},
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_LONG | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(eibObjAddrOffset)},
        {PID_PROGRAM_VERSION, PDT_GENERIC_05 | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::eibObjVerOffset)},
        {PID_PEI_TYPE, PDT_UNSIGNED_CHAR | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_OFFSET(appPeiTypeOffset)},
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE,
         userEepromSystembOffset(UserEepromSYSTEMB::eibObjMcbOffset)},
        {PID_ERROR_CODE, PDT_UNSIGNED_CHAR | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::ERROR_CODE_OFFSET + 3)},
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the application program 2 (interface program) object (index 5)
     *
     * PID_RUN_STATE_CONTROL is "3/(3)" (06 Profiles A.2.7, column 07B0h). It has the minimum implementation of KNX
     * 03_05_01 4.24.2.1: read only, it shows the current state only. The run state is not stored but read from the
     * load state of the object, see propertyValueReadTelegram().
     */
    static constexpr PropertyDef APP_PROGRAM2_PROPS[9] =
    {
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_INTERFACE_PROGRAM},
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER,
         PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + 5)},
        {PID_RUN_STATE_CONTROL, PDT_CONTROL, 0},
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_LONG | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(commsSeg0AddrOffset)},
        {PID_PROGRAM_VERSION, PDT_GENERIC_05 | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::commsSeg0VerOffset)},
        {PID_PEI_TYPE, PDT_UNSIGNED_CHAR | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::COMMS_SEG0_PEI_TYPE_OFFSET)},
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE,
         userEepromSystembOffset(UserEepromSYSTEMB::commsSeg0McbOffset)},
        {PID_ERROR_CODE, PDT_UNSIGNED_CHAR | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::ERROR_CODE_OFFSET + 4)},
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The interface objects of SYSTEM B (mask 07B0h). ETS addresses them by fixed index without checking the
     * object type, see KNX Spec 03_05_03 3.9.3.3.
     */
    static constexpr const PropertyDef* PROPERTIES_TAB_SYSTEMB[NUM_PROP_OBJECTS] =
    {
        DEVICE_OBJECT_PROPS,    //!> Interface Object 0, device (own table, hides the one of PropertiesBCU2)
        ADDR_TAB_PROPS,         //!> Interface Object 1, address table
        ASSOC_TAB_PROPS,        //!> Interface Object 2, association table
        GROUP_OBJECT_TAB_PROPS, //!> Interface Object 3, group object table
        APP_PROGRAM1_PROPS,     //!> Interface Object 4, application program 1
        APP_PROGRAM2_PROPS      //!> Interface Object 5, application program 2
    };
};
#endif /* SBLIB_KNX_PROPERTIES_SYSTEMB_H_ */
