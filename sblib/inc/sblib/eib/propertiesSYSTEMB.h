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
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>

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

/**
 * @brief Checks that a property table of the BCU (@p defs, ends with PROPERTY_DEF_TABLE_END) lists the properties of
 *        the interface object @p object of the System B core in the same order, with the same write enable flag and,
 *        for a value of the store, at the same offset.
 */
constexpr bool sameSystemBProperties(const PropertyDef* defs, const PropertyObject& object,
                                     const SystemBValueOffsets& offsets)
{
    for (uint8_t idx = 0; idx < object.propertyCount; idx++)
    {
        const PropertyEntry& entry = object.properties[idx];
        const bool sameId = (defs[idx].id == static_cast<uint8_t>(entry.id));
        const bool sameWritable = (((defs[idx].control & PC_WRITABLE) != 0) == entry.writable());
        bool sameOffset = true;
        if (entry.handlerControl() == static_cast<uint8_t>(SystemBSource::Store))
        {
            sameOffset = ((defs[idx].valAddr & PPT_OFFSET_MASK) ==
                          offsets.offset(static_cast<SystemBValue>(entry.value)));
        }
        if (!sameId || !sameWritable || !sameOffset)
        {
            return false;
        }
    }
    return defs[object.propertyCount].id == 0;
}

/**
 * The properties of SYSTEM B in the BCU hierarchy: the interface objects 0 to 5 are those of the System B core
 * (@ref SystemBProperties), the property services go to its list (SYSTEMB::propertyObjects()).
 */
class PropertiesSYSTEMB : public PropertiesMASK0701
{
public:
    explicit PropertiesSYSTEMB(SYSTEMB* bcuInstance) : PropertiesMASK0701((MASK0701*)bcuInstance), bcu(bcuInstance) {}

    /**
     * A load event of DMP_LoadStateMachineWrite_RCo_IO or _RCo_Mem (KNX 03_05_02 3.28.2, 3.28.3), see
     * SystemBProperties::loadEvent().
     */
    int loadProperty(int objectIdx, const uint8_t* data, int len) override;

    /// CRC16-CCITT (KNX 03_05_01 4.2.27.1.2), see SystemBProperties::crc16()
    virtual uint16_t crc16(const uint8_t* ptr, int len);

    /// A_PropertyDescription_Read through the list of the core, see PropertyObjectList::descriptionRead()
    bool propertyDescReadTelegram(int objectIdx, PropertyID propertyId, int index, uint8_t* sendBuffer) override;

    /// A_PropertyValue_Read through the list of the core, see PropertyObjectList::valueRead()
    bool propertyValueReadTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer) override;

    /**
     * A_PropertyValue_Write through the list of the core with the value of the request (setWriteRequest()), see
     * PropertyObjectList::valueWrite() and SystemBProperties::write(). A successful write of a property in the user
     * EEPROM marks the user EEPROM as modified, like PropertiesBCU2::propertyValueWriteTelegram().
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

    /// Places of the values of the interface objects 0 to 5 in the user EEPROM, for SystemBProperties
    static constexpr SystemBValueOffsets VALUE_OFFSETS = {{
        UserEepromBCU2::manufacturerHOffset,
        UserEepromBCU2::portADDROffset,
        UserEepromSYSTEMB::routeCntOffset,
        UserEepromSYSTEMB::maxRetransmitOffset,
        UserEepromBCU2::serviceControlOffset,
        UserEepromBCU2::serialOffset,
        UserEepromBCU2::orderOffset,
        UserEepromBCU2::orderInfoOffset,
        UserEepromSYSTEMB::eibObjVerOffset,
        UserEepromBCU2::appPeiTypeOffset,
        UserEepromSYSTEMB::commsSeg0VerOffset,
        UserEepromSYSTEMB::COMMS_SEG0_PEI_TYPE_OFFSET,
    }};

protected:
    const PropertyDef* const* propertiesTab() const override { return PROPERTIES_TAB_SYSTEMB; }

private:
    SYSTEMB* bcu;
    const uint8_t* writeData = nullptr; //!< value of the A_PropertyValue_Write, see setWriteRequest()
    int writeDataLength = 0;            //!< octets of writeData

    // max_nr_of_elem of PID_TABLE has 12 bit (KNX 03_03_07 3.4.3.2)
    static constexpr uint32_t MAX_NR_OF_ELEM_LIMIT = 0xFFF;
    static_assert(SystemBProperties::tableMaxElements(UserEepromSYSTEMB::LAYOUT, ADDRESS_TABLE_ENTRY_SIZE) <=
                          MAX_NR_OF_ELEM_LIMIT,
                  "max_nr_of_elem of PID_TABLE has 12 bit");
    static_assert(SystemBProperties::tableMaxElements(UserEepromSYSTEMB::LAYOUT, ASSOCIATION_TABLE_ENTRY_SIZE) <=
                          MAX_NR_OF_ELEM_LIMIT,
                  "max_nr_of_elem of PID_TABLE has 12 bit");
    static_assert(SystemBProperties::tableMaxElements(UserEepromSYSTEMB::LAYOUT, GROUP_OBJECT_TABLE_ENTRY_SIZE) <=
                          MAX_NR_OF_ELEM_LIMIT,
                  "max_nr_of_elem of PID_TABLE has 12 bit");

    /*
     * The property tables below are the view of the BCU on the interface objects 0 to 5: propertyDef() finds the
     * value of a property in the user EEPROM or the user RAM through them. The values and the property services come
     * from the System B core, the static_asserts behind the tables bind both to the same properties.
     */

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
        {PID_VERSION, PDT_GENERIC_02,
         ((SystemBProperties::VERSION_DPT217 & 0xFF) << 8) | (SystemBProperties::VERSION_DPT217 >> 8)},
        // stored at 010Eh and 010Fh like in a BCU, the property format differs from the stored one for
        // PID_MAX_RETRY_COUNT, see SystemBProperties
        {PID_ROUTING_COUNT, PDT_UNSIGNED_CHAR | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::routeCntOffset)},
        {PID_MAX_RETRY_COUNT, PDT_GENERIC_01 | PC_WRITABLE | PC_POINTER,
         userEepromSystembOffset(UserEepromSYSTEMB::maxRetransmitOffset)},
        // not stored, bit 0 is the programming mode of the BCU, see SystemBProperties. PDT_BITSET8 does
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
     * only holds the 16 bit address, see SystemBProperties::read().
     *
     * PID_TABLE (3/(3), 06 Profiles A.2.4, column 07B0h) is read only. Its PDT_UNSIGNED_INT holds a group address
     * (KNX 03_05_01 4.16.8.2.4, Table 77 and Table 78). The value is read from the table at the table reference, see
     * SystemBProperties::read(). The maximum number of elements is fixed, see SystemBProperties::maxElements().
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
     * the table reference, see SystemBProperties::read(). The maximum number of elements is fixed, see
     * SystemBProperties::maxElements().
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
     * at the table reference, see SystemBProperties::read(). The maximum number of elements is fixed, see
     * SystemBProperties::maxElements().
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
     * writable. A write is a run state event (KNX 03_05_01 4.24.2.3.2), see SystemBProperties::write().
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
     * load state of the object, see SystemBProperties::read().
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

    static_assert(sameSystemBProperties(DEVICE_OBJECT_PROPS, SystemBProperties::OBJECTS[OT_DEVICE], VALUE_OFFSETS),
                  "the device object of the BCU and of the core differ");
    static_assert(sameSystemBProperties(ADDR_TAB_PROPS, SystemBProperties::OBJECTS[OBJECT_IDX_ADDRESS_TABLE],
                                        VALUE_OFFSETS),
                  "the address table object of the BCU and of the core differ");
    static_assert(sameSystemBProperties(ASSOC_TAB_PROPS, SystemBProperties::OBJECTS[OBJECT_IDX_ASSOCIATION_TABLE],
                                        VALUE_OFFSETS),
                  "the association table object of the BCU and of the core differ");
    static_assert(sameSystemBProperties(GROUP_OBJECT_TAB_PROPS,
                                        SystemBProperties::OBJECTS[OBJECT_IDX_GROUP_OBJECT_TABLE], VALUE_OFFSETS),
                  "the group object table object of the BCU and of the core differ");
    static_assert(sameSystemBProperties(APP_PROGRAM1_PROPS,
                                        SystemBProperties::OBJECTS[OBJECT_IDX_APPLICATION_PROGRAM1], VALUE_OFFSETS),
                  "the application program 1 object of the BCU and of the core differ");
    static_assert(sameSystemBProperties(APP_PROGRAM2_PROPS,
                                        SystemBProperties::OBJECTS[OBJECT_IDX_APPLICATION_PROGRAM2], VALUE_OFFSETS),
                  "the application program 2 object of the BCU and of the core differ");
};
#endif /* SBLIB_KNX_PROPERTIES_SYSTEMB_H_ */
