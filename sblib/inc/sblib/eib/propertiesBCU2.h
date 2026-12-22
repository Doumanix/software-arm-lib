/*
 *  properties.h - BCU 2 properties of EIB objects.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_PROPERTIES_BCU2_H_
#define SBLIB_KNX_PROPERTIES_BCU2_H_

#include <sblib/eib/userEepromBCU2.h>
#include <sblib/eib/userRamBCU2.h>
#include <sblib/version.h>
#include <sblib/libconfig.h>

#include <sblib/eib/property_types.h>
#include <sblib/eib/bcu_const.h>
#ifdef DUMP_PROPERTIES
#   include <sblib/serial.h>
#endif

// Documentation:
// see KNX 6/6 Profiles, p. 94+
// see KNX 3/7/3 Standardized Identifier Tables, p. 11+

/** 
 * Length of load state control data.
 * @note KNX Spec 3.0 3/5/1 4.2.5 p.30
 */
constexpr uint8_t PID_LOAD_STATE_CONTROL_LENGTH = 10;

#define DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_LENGTH  10           //!> Data length of a valid DMP_LoadStateMachineWrite_RCo_IO telegram
#define DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_LENGTH  11          //!> Data length of a valid DMP_LoadStateMachineWrite_RCo_Mem telegram (deprecated)

#define DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET 2     //!> offset for RCo_IO mode, where the real data for Additional Load Controls starts
#define DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_PAYLOAD_OFFSET 3    //!> offset for RCo_Mem mode, where the real data for Additional Load Controls starts

#define DMP_LOADSTATE_MACHINE_WRITE_RCO_PAYLOAD_LENGTH 7        //!> the length of the payload for both implementations

/**
 * Largest property value of an A_PropertyValue_Response or A_PropertyValue_Write in octets: the APDU holds 5 octets
 * before the value (KNX 3/3/7 3.4.4), so the maximum APDU length - 5, which also fits into the telegram buffer.
 * 10 with the default SBLIB_MAX_APDU_LENGTH 15.
 */
#define PROPERTY_MAX_VALUE_LENGTH (SBLIB_MAX_APDU_LENGTH - 5)

/**
 * Octets of the property services, counted from the TPCI octet (telegramTpciIndex()): the APCI takes the octets 0 and
 * 1, the object index octet 2. KNX 03_03_07 v02.01.01: A_PropertyValue_Read 3.4.4.1 Figure 46,
 * A_PropertyValue_Response 3.4.4.1 Figure 47, A_PropertyValue_Write 3.4.4.2 Figure 48 (the value starts at octet 12),
 * A_PropertyDescription_Response 3.4.3.1 Figure 43.
 */
constexpr uint8_t PROPERTY_ID_OFFSET = 3;                  //!< property_id of all property services
constexpr uint8_t PROPERTY_INDEX_OFFSET = 4;               //!< property_index of A_PropertyDescription_Read
constexpr uint8_t PROPERTY_NR_OF_ELEM_OFFSET = 4;          //!< nr_of_elem, upper 4 bits of start_index (values)
constexpr uint8_t PROPERTY_TYPE_OFFSET = 5;                //!< write_enable and type of A_PropertyDescription_Response
constexpr uint8_t PROPERTY_VALUE_OFFSET = 6;               //!< first octet of the value (value services)
constexpr uint8_t PROPERTY_VALUE_LOW_OFFSET = 7;           //!< second octet of the value, low octet of a 16 bit value
constexpr uint8_t PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET = 6; //!< upper octet of max_nr_of_elem (description)
constexpr uint8_t PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET = 7;  //!< lower octet of max_nr_of_elem (description)
constexpr uint8_t PROPERTY_ACCESS_OFFSET = 8;              //!< read_level and write_level (description)


/** Number of interface/property objects */
#define NUM_PROP_OBJECTS 6

/** Define a PropertyDef pointer to variable v in the userRam */
#define PD_USER_RAM_OFFSET(v) (UserRamBCU2::v + PPT_USER_RAM)

/** Define a PropertyDef pointer to variable v in the userEeprom */
#define PD_USER_EEPROM_OFFSET(v) (UserEepromBCU2::v + PPT_USER_EEPROM)

/**
 * Define a PropertyDef pointer to the field v of the system interface objects in the userEeprom, its offset follows
 * the fieldsShift of the userEeprom class
 */
#define PD_USER_EEPROM_FIELD_OFFSET(v) (UserEepromBCU2::v + PPT_USER_EEPROM_FIELD)

/**
 * Interface object type ID / Identifiers for System Interface Object Types
 * <b>See KNX Spec 3/7/3 2.2 Overview System Interface Objects</b>
 *
 * <b>changes in ObjectType must also be represented in *objectType_str[] (properties_dump.cpp)</b>
 */
enum ObjectType
{
    /** Device object. */
    OT_DEVICE = 0,

    /** Address table object. */
    OT_ADDR_TABLE = 1,

    /** Association table object. */
    OT_ASSOC_TABLE = 2,

    /** Application program object. */
    OT_APPLICATION = 3,

    /** Interface program object. */
    OT_INTERFACE_PROGRAM = 4,

    /** KNX object association table object */
    OT_KNX_OBJECT_ASSOCIATATION_TABLE = 5,

    /** Router object */
    OT_ROUTER = 6,

    /** LTE Address routing table object */
    OT_LTE_ADDRESS_ROUTING_TABLE = 7,

    /** Common External Message (cEMI) server object */
    OT_CEMI_SERVER = 8,

    /** Group object table object */
    OT_GROUP_OBJECT_TABLE = 9,

    /** Polling master object */
    OT_POLLING_MASTER = 10,

    /** KNXnet/IP parameter object */
    OT_KNXNET_IP_PARAMETER = 11,

    /** Application controller object */
    OT_APPLICATION_CONTROLLER = 12,

    /** File server object */
    OT_FILE_SERVER = 13,

    /** Security object */
    OT_SECURITY = 17,

    /** Radio frequency (RF) medium object */
    OT_RF_MEDIUM = 19
};

/**
 * Load states
 * <b>See KNX Spec 3/5/1 4.17.2.3.1 p. 200</b>
 *
 * <b>changes in LoadState must also be represented in *loadState_str[] (properties_dump.cpp)</b>
 */
enum LoadState
{
    /** No data is loaded */
    LS_UNLOADED = 0,

    /** Valid data is loaded */
    LS_LOADED = 1,

    /** Load process is active */
    LS_LOADING = 2,

    /** Error in data detected or error during load process */
    LS_ERROR = 3,

    /** Optional state: Unload process is active */
    LS_UNLOADING = 4,

    /** Optional state: Intermediate state between Loading and Loaded */
    LS_LOADCOMPLETING = 5
};

/**
 * Load controls
 * <b>See KNX Spec 3/5/1 4.17.2.3.1 p. 201</b>
 */
enum LoadControl
{
    /** No Operation */
    LC_NO_OPERATION = 0,

    /** start the loading of the loadable part */
    LC_START_LOADING = 1,

    /** complete the Loading of the loadable part */
    LC_LOAD_COMPLETED = 2,

    /**
     * used to transfer additional load information
     * like memory allocation (absolute or relative),
     * application entry points or special run conditions.
     * See clause 3.27 “DM_LoadStateMachineWrite”
     */
    LC_ADDITIONAL_LOAD_CONTROLS = 3,

    /** request to unload the loadable part */
    LC_UNLOAD = 4
};

/**
 * Segment types for Load controls
 * <b>See  KNX Spec 2/3/1 p.8 and KNX 3/5/2 p.84 </b>
 *
 * <b>changes in SegmentType must also be represented in *segmentType_str[] (properties_dump.cpp)</b>
 */
enum SegmentType
{
    /** allocate absolute data or code */
    ST_ALLOC_ABS_DATA_SEG = 0,

    /** allocates a stack */
    ST_ALLOC_ABS_STACK_SEG = 1,

    /** sets the Resource start address or the AP’s main function entry address, PEI type, AP ID = Manufacturer ID, Device Type, AP Version */
    ST_ALLOC_ABS_TASK_SEG = 2,

    /** sets the initialization function entry address, the save function entry address and the Serial PEI handler function entry address */
    ST_TASK_PTR = 3,

    /** sets the user KNX object table start address and the number of user KNX objects */
    ST_TASK_CTRL_1 = 4,

    /** sets the start address of the AP’s callback procedure, CO table start address, address of CO segment #0, address of CO segment #2 */
    ST_TASK_CTRL_2 = 5,

    /** relative allocation */
    ST_RELATIVE_ALLOCATION = 0x0A,

    /** data relative allocation */
    ST_DATA_RELATIVE_ALLOCATION = 0x0B
};

/**
 * Memory types send in Additional Load Control: LoadEvent: AllocAbsDataSeg (segment type 0)
 * <b>See  KNX Spec 3/5/2 p.111</b>
 */
enum MemoryType
{
    /**
     * Zero page RAM, mostly found in product databases using <.../LoadProcedure/LdCtrlAbsSegment> with
     * MaskVersions 0x0020, 0x0021, 0x0025 in two variants:
     * start 0xBD (189) length 0x18 (24) or start 0xC8 (200) length 0x23 (35)
     */
    MT_ZERO_PAGE_RAM = 1,
    MT_RAM = 2,   //!> RAM
    MT_EEPROM = 3 //!> EEPROM
    // these memory types there found in 38 product databases (all Siemens HVAC) with MaskVersion MV-0300-01000000000000000000
    // and interface object ID OT_INTERFACE_PROGRAM = 4
    // MT_SPECIAL_6 = 6,
    // MT_SPECIAL_8 = 8
};

class BCU2;

class PropertiesBCU2
{
public:
    explicit PropertiesBCU2(BCU2* bcuInstance) : bcu(bcuInstance) {}
    virtual ~PropertiesBCU2() = default;

    /**
     * Load / configure a property of a interface object. Called when a "load control" property-write telegram is received.
     *
     * e.g.
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3 p.115
     *
     * @param objectIdx - the interface object type ID.
     * @param data - the telegram data bytes
     * @param len - the length of the
     *
     * @return The new load state.
     */
    virtual int loadProperty(int objectIdx, const uint8_t* data, int len);

    /**
     * Find a property definition in a properties table.
     *
     * @param propertyId - the ID of the property to find.
     * @param table - the properties table. The last table element must be PROPERTY_DEF_TABLE_END
     *
     * @return Pointer to the property definition, 0 if not found.
     */
    virtual const PropertyDef* findProperty(PropertyID propertyId, const PropertyDef* table);

    /**
     * Get a property definition of an interface object.
     *
     * @param objectIdx - the index of the interface object.
     * @param propertyId - the property ID.
     *
     * @return The property definition, or 0 if not found.
     */
    virtual const PropertyDef* propertyDef(int objectIdx, PropertyID propertyId);

    /**
     * handles load controls for a interface object (not really implemented)
     *
     * DM_LoadStateMachineWrite KNX Spec. 3/5/2 3.28 p.108
     * also See KNX 6/6 Profiles, p. 101 for load states
     * See BCU2 help System Architecture > Load Procedure
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param data - the telegram data bytes
     * @param len - the length of the data
     * @return the new LoadState of the interface object
     */
    virtual LoadState handleLoadStateMachine(const int objectIdx, const uint8_t* data, const int len);

    /**
     * handles Additional Load Control: LoadEvent: AllocAbsTaskSeg (segment type 2) of a
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.115
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleAllocAbsTaskSegment(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * NOT IMPLEMENTED!
     * should handle Additional Load Control: LoadEvent: AllocAbsDataSeg (segment type 0) <LdCtrlAbsSegment>
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.114
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleAllocAbsDataSegment(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * NOT IMPLEMENTED!
     * should handle Additional Load Control: LoadEvent: AllocAbsStackSeg (segment type 1) of a
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.115
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleAllocAbsStackSeg(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * NOT IMPLEMENTED!
     * should handle Additional Load Control: LoadEvent: TaskPtr (segment type 3)
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.116
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleTaskPtr(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * NOT IMPLEMENTED!
     * for more information https://www.auto.tuwien.ac.at/~mkoegler/eib/doc/Bcu2Help_v12.chm
     * "System Architecture->Interface Objects->User Interface Objects->BCU2 User EIB Objects"
     *
     * should handle Additional Load Control: LoadEvent: TaskCtrl1 (segment type 4)
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.116
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleTaskCtrl1(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * ONLY PARTLY IMPLEMENTED!
     * should handle Additional Load Control: LoadEvent: TaskCtrl2 (segment type 5)
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.116
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleTaskCtrl2(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * NOT IMPLEMENTED!
     * should handle Additional Load Control: LoadEvent: RelativeAllocation (segment type 0x0A)
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.116
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleRelativeAllocation(const int objectIdx, const uint8_t* payLoad, const int len);

    /**
     * PARTIALLY IMPLEMENTED for System_B !
     * should handle Additional Load Control: LoadEvent: DataRelativeAllocation (segment type 0x0B)
     *
     * DMP_LoadStateMachineWrite_RCo_Mem (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated) or
     * DMP_LoadStateMachineWrite_RCo_IO (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3.4 p.116
     *
     * @param objectIdx - interface object index (ObjectType)
     * @param payLoad - the telegram data bytes
     * @param len - the length of the payLoad
     *
     * @return new LoadState of the interface object objectIdx
     */
    virtual LoadState handleDataRelativeAllocation(const int objectIdx, const uint8_t* payLoad, const int len);

    virtual bool propertyValueReadTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer);

    /**
     * Processes an A_PropertyValue_Write: writes the value and answers with the value stored now. A write of
     * PID_LOAD_STATE_CONTROL is a load event (@ref loadProperty), the response holds the new load state.
     *
     * @return false if the property was not found, is not writable or was not written (response with 0 elements)
     */
    virtual bool propertyValueWriteTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer);

    virtual bool propertyDescReadTelegram(int objectIdx, PropertyID propertyId, int index, uint8_t* sendBuffer);

#ifdef DUMP_PROPERTIES

    /**
     * Prints the value (in hex) of objectIdx and its clear name
     *
     * @param objectIdx - object index to print
     */
    virtual void printObjectIdx(int objectIdx);

    /**
     * Prints a loadstate (in hex) and its clear name
     *
     * @param loadstate - loadstate to print
     */
    virtual void printLoadState(int loadstate);

    /**
     * Prints a segmenttype (in hex) and its clear name
     *
     * @param segmenttype - segmenttype to print
     */
    virtual void printSegmentType(int segmenttype);

    /**
     * Prints a propertyid (in hex) and its clear name
     *
     * @param propertyid - property id to print
     */
    virtual void printPropertyID(int propertyid);

    /**
     * Prints the data
     * @param data - pointer to data to print
     * @param len - length of data
     */
    virtual void printData(const uint8_t* data, int len);

#endif /*DUMP_PROPERTIES*/

protected:
    virtual const PropertyDef* const* propertiesTab() const;

private:
    BCU2* bcu;

protected:
    /**
     * The properties of the device object
     * See KNX Spec 06 Profiles/Annex A p.103 and 9/4/1 p.50
     */
    static constexpr PropertyDef deviceObjectProps[13] =
    {
        /** Interface object type: 2 bytes */
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_DEVICE},

        /** Device control */
        {PID_DEVICE_CONTROL, PDT_GENERIC_01 | PC_WRITABLE | PC_POINTER, PPT_USER_RAM_SHADOW + UserRam::DeviceControlShadowIndex},

        /** Load state control */
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_DEVICE)},

        /** Service control: 2 bytes stored in userEeprom.serviceControl */
        {PID_SERVICE_CONTROL, PDT_UNSIGNED_INT | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(serviceControlOffset)},

        /** Firmware revision: 1 byte */
        {PID_FIRMWARE_REVISION, PDT_UNSIGNED_CHAR, SBLIB_VERSION},

        /** Serial number: 6 byte data, stored in userEeprom.serial */
        {PID_SERIAL_NUMBER, PDT_GENERIC_06 | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(serialOffset)},

        /** Manufacturer ID: unsigned int, stored in userEeprom.manufacturerH (and manufacturerL)
         *  Configured as PDT_GENERIC_02 and not as PDT_UNSIGNED_INT to avoid swapping the byte order
         */
        {PID_MANUFACTURER_ID, PDT_GENERIC_02 | PC_POINTER, PD_USER_EEPROM_OFFSET(manufacturerHOffset)},

        /** Order number: 10 byte data, stored in userEeprom->orderInfo(), last two bytes represent sblib version in hex */
        {PID_ORDER_INFO, PDT_GENERIC_10 | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(orderInfoOffset)},

        /** PEI type: 1 byte */
        {PID_PEI_TYPE, PDT_UNSIGNED_CHAR | PC_POINTER, PPT_USER_RAM_SHADOW + UserRam::PeiTypeShadowIndex},

        /** Port A configuration: 1 byte, stored in userEeprom.portADDR */
        {PID_PORT_CONFIGURATION, PDT_UNSIGNED_CHAR | PC_POINTER, PD_USER_EEPROM_OFFSET(portADDROffset)},

        /** Hardware type: 6 byte data */
        {PID_HARDWARE_TYPE, PDT_GENERIC_06 | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(orderOffset)},

        /** Maximum APDU length for management: 2 bytes, 15..254 (KNX 3/5/1 4.3.7) */
        {PID_MAX_APDULENGTH, PDT_UNSIGNED_INT, SBLIB_MAX_APDU_LENGTH},

        /** End of table */
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the address table object
     * See KNX Spec 06 Profiles/Annex A p.103 and 9/4/1 p.51
     */
    static constexpr PropertyDef addrTabObjectProps[5] =
    {
        /** Interface object type: 2 bytes */
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_ADDR_TABLE},

        /** Load state control */
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_ADDR_TABLE)},

        /** Pointer to the address table */
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_INT | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(addrTabAddrOffset)},

        /** Pointer to the memory control block */
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE, PD_USER_EEPROM_FIELD_OFFSET(addrTabMcbOffset)},

        /** End of table */
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the association table object,
     * See KNX Spec 06 Profiles/Annex A p.103 and 9/4/1 p.51
     */
    static constexpr PropertyDef assocTabObjectProps[6] =
    {
        /** Interface object type: 2 bytes */
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_ASSOC_TABLE},

        /** Load state control */
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_ASSOC_TABLE)},

        /** Pointer to the association table */
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_INT | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(assocTabAddrOffset)},

        /** */
        {PID_TABLE, PDT_GENERIC_04 | PC_WRITABLE, 0x00FF},

        /** Pointer to the memory control block */
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE, PD_USER_EEPROM_FIELD_OFFSET(assocTabMcbOffset)},

        /** End of table */
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the application program object,
     * See KNX Spec 9/4/1 p.52
     */
    static constexpr PropertyDef appObjectProps[8] =
    {
        /** Interface object type: 2 bytes */
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_APPLICATION},

        /** Load state control */
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_APPLICATION)},

        /** Run state control */
        {PID_RUN_STATE_CONTROL, PDT_UNSIGNED_CHAR | PC_POINTER, PPT_USER_RAM_SHADOW + UserRam::RunStateShadowIndex},

        /** Program version */
        {PID_PROGRAM_VERSION, PDT_GENERIC_05 | PC_POINTER, PD_USER_EEPROM_OFFSET(manufacturerHOffset)},

        /** Pointer to the communication objects table */
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_INT | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(commsTabAddrOffset)},

        /** Pointer to the memory control block */
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE, PD_USER_EEPROM_FIELD_OFFSET(commsTabMcbOffset)},

        /** ABB_CUSTOM */
        {PID_ABB_CUSTOM, PDT_GENERIC_10 | PC_POINTER | PC_WRITABLE, PD_USER_RAM_OFFSET(_user2Offset)},

        /** End of table */
        PROPERTY_DEF_TABLE_END
    };

    static constexpr PropertyDef interfaceObjectProps[6] =
    {
        /** Interface object type: 2 bytes */
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_INTERFACE_PROGRAM},

        /** Load state control */
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_INTERFACE_PROGRAM)},

        /** Pointer to the interface objects table */
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_INT | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(eibObjAddrOffset)},

        /** */
        {PID_PROGRAM_VERSION, PDT_GENERIC_05 | PC_WRITABLE | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(eibObjVerOffset)},

        /** Pointer to the memory control block */
        {PID_MCB_TABLE, PDT_GENERIC_08 | PC_POINTER | PC_WRITABLE, PD_USER_EEPROM_FIELD_OFFSET(eibObjMcbOffset)},

        /** Error code */
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The properties of the KNX object association table object, could not find the specification in KNX Spec 2.1
     */
    static constexpr PropertyDef knxAssocTabObjectProps[6] =
    {
        // XXX check correct properties for object OT_KNX_OBJECT_ASSOCIATION_TABLE
        /** Interface object type: 2 bytes */
        {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, OT_KNX_OBJECT_ASSOCIATATION_TABLE},

        /** Load state control */
        {PID_LOAD_STATE_CONTROL, PDT_CONTROL | PC_WRITABLE | PC_POINTER, PD_USER_EEPROM_FIELD_OFFSET(loadStateOffset + OT_KNX_OBJECT_ASSOCIATATION_TABLE)},

        /** Pointer to the communication objects table */
        {PID_TABLE_REFERENCE, PDT_UNSIGNED_INT | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(commsSeg0AddrOffset)},

        /** */
        {PID_PROGRAM_VERSION, PDT_GENERIC_05 | PC_WRITABLE | PC_ARRAY_POINTER, PD_USER_EEPROM_FIELD_OFFSET(commsSeg0VerOffset)},

        /** Error code */
        {PID_ERROR_CODE, PDT_GENERIC_01, 0}, // XXX implement PID_ERROR_CODE handling

        // XXX implement properties PID_TABLE, PID_MCB_TABLE and maybe more

        /** End of table */
        PROPERTY_DEF_TABLE_END
    };

    /**
     * The interface objects for
     * BCU2     (MASK_VERSIONs 0x0020, 0x0021, 0x0025)
     * BIM112   (MASK_VERSIONs 0x0701, 0x0705)
     * SYSTEM_B (MASK_VERSIONs 0x07B0)
     */
    static constexpr const PropertyDef* propertiesTabInstance[NUM_PROP_OBJECTS] =
    {
        deviceObjectProps,     //!> Interface Object 0, mandatory
        addrTabObjectProps,    //!> Interface Object 1, mandatory
        assocTabObjectProps,   //!> Interface Object 2, mandatory
        appObjectProps,        //!> Interface Object 3, mandatory
        interfaceObjectProps,  //!> Interface Object 4, required for SYSTEM_B
        knxAssocTabObjectProps //!> Interface Object 5, some newer MASK_VERSIONs (>= 0x0701) use this to set the address of the communication object table
    };

#ifdef DUMP_PROPERTIES
    const char *objectType_str[20] =
    {
        "DEVICE", "ADDR_TABLE", "ASSOC_TABLE", "APPLICATION", "INTERFACE_PROGRAM", "KNX_OBJECT_ASSOCIATATION_TABLE",
        "ROUTER", "LTE_ADDRESS_ROUTING_TABLE", "CEMI_SERVER", "GROUP_OBJECT_TABLE", "POLLING_MASTER", "KNXNET_IP_PARAMETER",
        "APPLICATION_CONTROLLER", "FILE_SERVER", "UNKNOWN_14", "UNKNOWN_15", "UNKNOWN_16", "SECURITY", "UNKNOWN_18", "RF_MEDIUM"
    };

    const char *loadState_str[6] =
    {
        "UNLOADED", "LOADED", "LOADING", "ERROR", "UNLOADING", "LOADCOMPLETING"
    };

    const char *segmentType_str[12] =
    {
        "ALLOC_ABS_DATA_SEG", "ALLOC_ABS_STACK_SEG", "ALLOC_ABS_TASK_SEG", "TASK_PTR", "TASK_CTRL_1", "TASK_CTRL_2",
        "UNKNOWN", "UNKNOWN", "UNKNOWN", "UNKNOWN", "RELATIVE_ALLOCATION", "DATA_RELATIVE_ALLOCATION"
    };


    const char *propertyID_str[133] =
    {
        "0",
        "OBJECT_TYPE", "OBJECT_NAME", "SEMAPHOR", "GROUP_OBJECT_REFERENCE", "LOAD_STATE_CONTROL", "RUN_STATE_CONTROL",
        "TABLE_REFERENCE", "SERVICE_CONTROL", "FIRMWARE_REVISION", "SERVICES_SUPPORTED", "SERIAL_NUMBER", "MANUFACTURER_ID",
        "PROG_VERSION", "DEVICE_CONTROL", "ORDER_INFO", "PEI_TYPE", "PORT_CONFIGURATION", "POLL_GROUP_SETTINGS", "MANUFACTURER_DATA",
        "ENABLE", "DESCRIPTION", "FILE", "TABLE", "ENROL", "VERSION", "GROUP_OBJECT_LINK", "MCB_TABLE", "ERROR_CODE",
        "OBJECT_INDEX",
        "30", "31", "32", "33", "34", "35", "36", "37", "38", "39", "40",
        "41", "42", "43", "44", "45", "46", "47", "48", "49", "50",
        "ROUTING_COUNT", "MAX_RETRY_COUNT", "ERROR_FLAGS",
        "PROGMODE", "PRODUCT_ID", "MAX_APDULENGTH", "SUBNET_ADDR", "DEVICE_ADDR", "PB_CONFIG", "ADDR_REPORT",
        "ADDR_CHECK", "OBJECT_VALUE", "OBJECTLINK", "APPLICATION", "PARAMETER", "OBJECTADDRESS", "PSU_TYPE", "PSU_STATUS",
        "PSU_ENABLE", "DOMAIN_ADDRESS", "IO_LIST", "MGT_DESCRIPTOR_01", "PL110_PARAM", "RF_REPEAT_COUNTER", "RECEIVE_BLOCK_TABLE",
        "RANDOM_PAUSE_TABLE", "RECEIVE_BLOCK_NR", "HARDWARE_TYPE", "RETRANSMITTER_NUMBER", "SERIAL_NR_TABLE", "BIBATMASTER_ADDRESS",
        "RF_DOMAIN_ADDRESS", "DEVICE_DESCRIPTOR", "METERING_FILTER_TABLE", "GROUP_TELEGR_RATE_LIMIT_TIME_BASE",
        "GROUP_TELEGR_RATE_LIMIT_NO_OF_TELEGR",
        "87", "88", "89", "90", "91", "92", "93", "94", "95", "96", "97", "98", "99", "100",
        "CH01_PAR", "CH02_PAR", "CH03_PAR", "CH04_PAR", "CH05_PAR",
        "CH06_PAR", "CH07_PAR", "CH08_PAR", "CH09_PAR", "CH10_PAR",
        "CH11_PAR", "CH12_PAR", "CH13_PAR", "CH14_PAR", "CH15_PAR",
        "CH16_PAR", "CH17_PAR", "CH18_PAR", "CH19_PAR", "CH20_PAR",
        "CH21_PAR", "CH22_PAR", "CH23_PAR", "CH24_PAR", "CH25_PAR",
        "CH26_PAR", "CH27_PAR", "CH28_PAR", "CH29_PAR", "CH30_PAR",
        "CH31_PAR", "CH32_PAR",

        // ABB_CUSTOM is 0xcc so there is a big gap between CHANNEL_32_PARAM (132) and ABB_CUSTOM
        // which is handled separately in printPropertyID(...)
    };
#endif
};

inline const PropertyDef* const* PropertiesBCU2::propertiesTab() const
{
    return propertiesTabInstance;
}

#endif /* SBLIB_KNX_PROPERTIES_BCU2_H_ */
