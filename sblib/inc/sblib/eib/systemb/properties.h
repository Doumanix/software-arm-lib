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
 * @file   properties.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_PROPERTIES_H_
#define SBLIB_EIB_SYSTEMB_PROPERTIES_H_

#include "sblib/eib/systemb/host.h"
#include "sblib/eib/systemb/layout.h"
#include "sblib/eib/systemb/property_object_list.h"
#include "sblib/eib/systemb/store.h"
#include "sblib/eib/typesSYSTEMB.h"
#include "sblib/libconfig.h"
#include "sblib/version.h"
#include <cstdint>

/**
 * @brief Values of the interface objects 0 to 5 that lie in the store at a place the @ref SystemBLayout doesn't
 *        know, see @ref SystemBValueOffsets.
 */
enum class SystemBValue : uint8_t
{
    ManufacturerId,    //!< PID_MANUFACTURER_ID of the device object
    PortConfiguration, //!< PID_PORT_CONFIGURATION of the device object
    RoutingCount,      //!< stored octet of PID_ROUTING_COUNT of the device object
    MaxRetryCount,     //!< stored octet of PID_MAX_RETRY_COUNT of the device object
    ServiceControl,    //!< PID_SERVICE_CONTROL of the device object
    SerialNumber,      //!< PID_SERIAL_NUMBER of the device object
    HardwareType,      //!< PID_HARDWARE_TYPE of the device object
    OrderInfo,         //!< PID_ORDER_INFO of the device object
    Program1Version,   //!< PID_PROGRAM_VERSION of the application program 1
    Program1PeiType,   //!< PID_PEI_TYPE of the application program 1
    Program2Version,   //!< PID_PROGRAM_VERSION of the application program 2
    Program2PeiType,   //!< PID_PEI_TYPE of the application program 2
    Count              //!< number of values
};

/**
 * @brief Offsets of the @ref SystemBValue in the store, relative to @ref SystemBLayout::start; each device defines
 *        them as a constant next to its layout.
 */
struct SystemBValueOffsets
{
    uint32_t offsets[static_cast<uint8_t>(SystemBValue::Count)]; //!< offset of each value, in the order of the enum

    /// @return the offset of @p value
    [[nodiscard]] constexpr uint32_t offset(const SystemBValue value) const
    {
        return offsets[static_cast<uint8_t>(value)];
    }
};

/**
 * @brief Where a property of the interface objects 0 to 5 has its value, the PropertyEntry::handlerControl() of
 *        the entries of @ref SystemBProperties.
 */
enum class SystemBSource : uint8_t
{
    Constant, //!< PropertyEntry::value is the value
    Store,    //!< PropertyEntry::value is a @ref SystemBValue
    Ram,      //!< PropertyEntry::value is a @ref SystemBRamValue
    Object    //!< the value follows from the object and the property, see @ref SystemBProperties
};

/**
 * @brief The interface objects 0 to 5 of a System B device (mask 07B0h, KNX 03_05_03 v02.01.01 3.9.3.3) and the handler
 *        of their values.
 * @details The objects are the device object, the address table, the association table, the group object table and
 *          the application programs 1 and 2, at fixed indexes; the ETS addresses them without checking the object
 *          type. Their property tables are constant (@ref OBJECTS). The values lie in the @ref SystemBStore; the
 *          volatile values, the load states, the programming mode, the restart and the tables of the group
 *          communication come from the @ref SystemBHost. The handler implements:
 *          - the load state machine of realisation type 1 with the data relative allocation (KNX 03_05_01 v01.10.01
 *            4.23.2.3.3 Table 94, 03_05_03 v02.01.01 3.5), see loadEvent(),
 *          - PID_MCB_TABLE (03_05_01 v01.10.01 4.2.27) with the CRC of the subsegments on the transition to Loaded,
 *          - PID_TABLE of the table objects, read from the tables (4.16.8.2.4, 4.17.5.2.5, 4.18.6.2.4.1.1),
 *          - PID_RUN_STATE_CONTROL: run state events of the application program 1 (4.24.2.3.2), the minimum
 *            implementation for the application program 2 (4.24.2.1),
 *          - PID_ERROR_CODE (4.2.28) and the device properties PID_ROUTING_COUNT, PID_MAX_RETRY_COUNT (stored in
 *            the format of a BCU) and PID_PROGMODE (4.3.2, 4.3.3, 4.3.5).
 *          A user builds a @ref PropertyObjectList from objects() and may append own objects.
 */
class SystemBProperties final : public PropertyHandler
{
public:
    static constexpr uint8_t OBJECT_COUNT = 6; //!< the interface objects 0 to 5

    static constexpr uint8_t SBLIB_VERSION_MAJOR_Pos = 8;     //!< high byte of SBLIB_VERSION
    static constexpr uint16_t SBLIB_VERSION_MINOR_Msk = 0xFF; //!< low byte of SBLIB_VERSION
    static constexpr uint8_t DPT217_VERSION_Pos = 6;          //!< the version number lies above the revision number
    static constexpr uint16_t DPT217_VERSION_MAX = 31;        //!< the version number has 5 bit
    static constexpr uint16_t DPT217_REVISION_MAX = 63;       //!< the revision number has 6 bit

    // PID_MAX_RETRY_COUNT: busy_retry in bit 6..4 and nak_retry in bit 2..0, bit 7 and bit 3 are 0 (KNX 03_05_01
    // v01.10.01 4.3.3)
    static constexpr uint8_t MAX_RETRY_BUSY_Pos = 4; //!< busy_retry, repetitions after a BUSY
    static constexpr uint8_t MAX_RETRY_BUSY_Msk = 0x07 << MAX_RETRY_BUSY_Pos;
    static constexpr uint8_t MAX_RETRY_NAK_Pos = 0; //!< nak_retry, repetitions after a NACK or no acknowledge
    static constexpr uint8_t MAX_RETRY_NAK_Msk = 0x07 << MAX_RETRY_NAK_Pos;

    /**
     * PID_VERSION of the device object: sblib version as DPT_Version (217.001, U5U5U6, KNX Spec 03_07_02 v02.02.01
     * 3.42), magic number 0, version number = high byte and revision number = low byte of SBLIB_VERSION
     */
    static constexpr uint16_t VERSION_DPT217 =
        ((SBLIB_VERSION >> SBLIB_VERSION_MAJOR_Pos) << DPT217_VERSION_Pos) | (SBLIB_VERSION & SBLIB_VERSION_MINOR_Msk);
    static_assert((SBLIB_VERSION >> SBLIB_VERSION_MAJOR_Pos) <= DPT217_VERSION_MAX,
                  "the high byte of SBLIB_VERSION must fit into the 5 bit version number");
    static_assert((SBLIB_VERSION & SBLIB_VERSION_MINOR_Msk) <= DPT217_REVISION_MAX,
                  "the low byte of SBLIB_VERSION must fit into the 6 bit revision number");

    /**
     * @param store         the store of the device, must outlive the properties
     * @param host          the host of the device, must outlive the properties
     * @param valueOffsets  places of the values in the store, must outlive the properties
     */
    SystemBProperties(SystemBStore& store, SystemBHost& host, const SystemBValueOffsets& valueOffsets);

    /// @return the interface objects 0 to 5 with this handler, OBJECT_COUNT entries for a @ref PropertyObjectList
    [[nodiscard]] const PropertyObject* objects() const { return systemObjects; }

    /**
     * @brief A load event of DMP_LoadStateMachineWrite (KNX 03_05_02 v02.01.02 3.31) for the interface object
     *        @p objectIdx.
     * @details @p data holds the 10 octets of DMP_LoadStateMachineWrite_RCo_IO (3.31.3, PID_LOAD_STATE_CONTROL).
     *          Other lengths leave the state unchanged; the form of a memory write (DMP_LoadStateMachineWrite_RCo_Mem,
     *          3.31.2) is for the mask 070nh only and not taken. The new state is not stored, see
     *          @ref SystemBHost::storeLoadState.
     * @return the new load state
     */
    uint8_t loadEvent(uint8_t objectIdx, const uint8_t* data, int32_t length);

    /**
     * @brief Sets PID_ERROR_CODE of the interface object @p objectIdx (1 to 5) to 1, "general device fault"
     *        (KNX 03_07_02 v02.02.01 20.011), when a failed write of the non-volatile memory takes its load state to
     *        Error.
     * @details KNX 03_05_01 v01.10.01 4.2.28 assigns no code to a cause, so this is an interpretation. The device
     *          object and other indexes have no error code and are ignored.
     */
    void setWriteFailedErrorCode(uint8_t objectIdx) const;

    /// @return the CRC16-CCITT of @p length octets (KNX 03_05_01 v01.10.01 4.2.27.1.2), start value 1D0Fh as in the
    ///         example of the spec, not FFFFh as in its parameters (see CRC16_START)
    [[nodiscard]] static uint16_t crc16(const uint8_t* data, uint32_t length);

    /**
     * @brief Maximum number of elements of PID_TABLE of a table with entries of @p entrySize octets: the entries
     *        that fit into the whole allocation range of @p layout behind the length field (KNX 03_05_01 v01.10.01
     *        4.16.8.2.4, 4.17.5.2.5, 4.18.6.2.4.1.1), independent of the segment allocated at the moment.
     */
    [[nodiscard]] static constexpr uint32_t tableMaxElements(const SystemBLayout& layout, const uint32_t entrySize)
    {
        return (layout.allocationEnd - layout.allocationStart - TABLE_LENGTH_FIELD_SIZE) / entrySize;
    }

    /**
     * @brief Maximum number of elements: the elements of the MCB for PID_MCB_TABLE of the objects 1 to 5, the entries
     *        that fit into the allocation range for PID_TABLE of the table objects (tableMaxElements()), 1 for all
     *        other properties.
     */
    [[nodiscard]] uint16_t maxElements(uint8_t objectIdx, const PropertyEntry& property) override;

    /// @brief Current number of elements: the number of entries for PID_TABLE of the table objects, maxElements()
    ///        for all other properties
    [[nodiscard]] uint16_t currentElements(uint8_t objectIdx, const PropertyEntry& property) override;

    /// @copydoc PropertyHandler::read
    bool read(uint8_t objectIdx, const PropertyEntry& property, uint8_t count, uint16_t start,
              PropertyResponse& response) override;

    /**
     * @copydoc PropertyHandler::write
     * @details A write of PID_LOAD_STATE_CONTROL is a load event (loadEvent()), the host stores the new state and
     *          the response holds the stored state. A write of PID_RUN_STATE_CONTROL of the application program 1
     *          is a run state event in its first octet (KNX 03_05_01 v01.10.01 4.24.2.3.2 Table 96): Restart restarts a
     *          loaded application, Stop terminates it, unknown events are ignored; the response holds the run state
     *          read back. A failed write of the store during the load process takes the load state machines in Loading
     *          to Error (@ref SystemBHost::userMemoryWriteFailed, 4.23.2.3.2).
     */
    bool write(uint8_t objectIdx, const PropertyEntry& property, uint8_t count, uint16_t start, const uint8_t* data,
               int dataLength, PropertyResponse& response) override;

private:
    /// @return the index of the table of the interface object @p objectIdx in the store, invalid for the device object
    [[nodiscard]] static uint32_t tableIndex(uint8_t objectIdx);
    /// @return the octets of an entry of PID_TABLE of the table object @p objectIdx, 0 if it has none
    [[nodiscard]] static uint32_t tableEntrySize(uint8_t objectIdx);
    /// @return the absolute address of the value @p value in the store
    [[nodiscard]] uint32_t valueAddress(SystemBValue value) const;

    /// @return the load state machine of realisation type 1 for the load event @p data (03_05_01 v01.10.01 Table 94)
    uint8_t loadStateMachine(uint8_t objectIdx, const uint8_t* data, int32_t length);
    /// @return the load state after the data relative allocation @p payload (03_05_03 v02.01.01 3.5.1.2)
    uint8_t dataRelativeAllocation(uint8_t objectIdx, const uint8_t* payload);
    /// Allocation of a table: table address, allocation size, size of the MCB element 1 and the default MCB access
    bool setAllocation(uint32_t tableIdx, uint16_t address, uint32_t size);
    /// Sets the CRC of each MCB element of the table on the transition to Loaded (03_05_01 v01.10.01 4.2.27.1.2)
    void setSubsegmentCrcs(uint32_t tableIdx);
    /// @return the CRC16 of @p size octets of the store from @p address, 0 if they are not all in the store
    [[nodiscard]] uint16_t memoryCrc16(uint32_t address, uint32_t size) const;
    /// A write of the store failed during the load process, @return the load state Error
    uint8_t downloadWriteFailed();
    /// A write of a property value failed, @return false
    bool propertyWriteFailed();

    /// @return the current number of entries of PID_TABLE of the table object, 0 if it is not loaded
    [[nodiscard]] uint32_t tableEntryCount(uint8_t objectIdx);
    /// @return the elements of PID_TABLE from @p start (at least 1) on in @p response
    bool readTableElements(uint8_t objectIdx, uint8_t count, uint16_t start, PropertyResponse& response);
    /// @return true if the @p count elements of PID_MCB_TABLE from the 1-based element @p first on are read
    bool readMcbElements(uint8_t objectIdx, uint32_t first, uint32_t count, uint8_t* dst);
    /// @return true if @p length octets of the value of @p property from @p offset on are read to @p dst
    bool readValue(uint8_t objectIdx, const PropertyEntry& property, uint32_t offset, uint32_t length, uint8_t* dst);
    /// @return the run state of the application program 1, Halted while it is not loaded (03_05_01 v01.10.01
    /// 4.24.2.3.3)
    [[nodiscard]] uint8_t applicationRunState() const;
    /// @return the value of a device property stored in another format (4.3.2, 4.3.3, 4.3.5) in @p value
    bool readConvertedValue(const PropertyEntry& property, uint8_t& value);
    /// @return true if the one octet value of a device property stored in another format is written
    bool writeConvertedValue(const PropertyEntry& property, uint8_t value);

    bool writeRunState(uint8_t count, uint16_t start, const uint8_t* data, int dataLength, PropertyResponse& response);
    bool writeMcb(uint8_t objectIdx, uint8_t count, uint16_t start, const uint8_t* data, uint32_t length,
                  int dataLength, PropertyResponse& response);
    bool writeValue(uint8_t objectIdx, const PropertyEntry& property, uint32_t offset, const uint8_t* data,
                    uint32_t length, PropertyResponse& response);

    SystemBStore& store;
    SystemBHost& host;
    const SystemBValueOffsets& valueOffsets;
    PropertyObject systemObjects[OBJECT_COUNT];

    // access octet of the property description: read level in bit 7..4, write level in bit 3..0 (KNX 03_04_01 v02.01.01
    // 4.3.2.2 Table 1: level 3 for runtime and adjustable parameters). The levels follow KNX 06 Profiles v02.01.01 A.2,
    // column 07B0h: "3/n" and "3/(n)" give the write level n, "3/x" (read only) the write level 0.
    static constexpr uint8_t ACCESS_3_X = 0x30; //!< read level 3, read only
    static constexpr uint8_t ACCESS_3_3 = 0x33; //!< read level 3, write level 3
    static constexpr uint8_t ACCESS_3_1 = 0x31; //!< read level 3, write level 1

    static constexpr uint8_t WRITABLE = PropertyEntry::WRITABLE_Msk;
    static constexpr uint8_t CONSTANT = static_cast<uint8_t>(SystemBSource::Constant);
    static constexpr uint8_t STORE = static_cast<uint8_t>(SystemBSource::Store);
    static constexpr uint8_t RAM = static_cast<uint8_t>(SystemBSource::Ram);
    static constexpr uint8_t OBJECT = static_cast<uint8_t>(SystemBSource::Object);

    /**
     * The properties of the device object (index 0), KNX 06 Profiles v02.01.01 A.2.3 (07B0h): read level 3, write level
     * 3 for the writable ones except PID_HARDWARE_TYPE (3/1). PID_ROUTING_COUNT and PID_MAX_RETRY_COUNT are stored like
     * in a BCU, PID_PROGMODE is the programming mode of the host (KNX 03_05_01 v01.10.01 4.3.2, 4.3.3, 4.3.5).
     */
    static constexpr PropertyEntry DEVICE_OBJECT_PROPS[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, 0},
        {Pid::DeviceControl, Pdt::Generic01, ACCESS_3_3, WRITABLE | RAM,
         static_cast<uint16_t>(SystemBRamValue::DeviceControl)},
        {Pid::LoadStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::ServiceControl, Pdt::UnsignedInt, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::ServiceControl)},
        {Pid::FirmwareRevision, Pdt::UnsignedChar, ACCESS_3_X, CONSTANT, SBLIB_VERSION},
        {Pid::SerialNumber, Pdt::Generic06, ACCESS_3_X, STORE, static_cast<uint16_t>(SystemBValue::SerialNumber)},
        {Pid::ManufacturerId, Pdt::Generic02, ACCESS_3_X, STORE, static_cast<uint16_t>(SystemBValue::ManufacturerId)},
        // the last two bytes represent the sblib version in hex
        {Pid::OrderInfo, Pdt::Generic10, ACCESS_3_X, STORE, static_cast<uint16_t>(SystemBValue::OrderInfo)},
        {Pid::PeiType, Pdt::UnsignedChar, ACCESS_3_X, RAM, static_cast<uint16_t>(SystemBRamValue::PeiType)},
        // "(3/3)" (p. 138): optional, if implemented it must be writable (Table 3, p. 134)
        {Pid::PortConfiguration, Pdt::UnsignedChar, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::PortConfiguration)},
        {Pid::HardwareType, Pdt::Generic06, ACCESS_3_1, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::HardwareType)},
        // 2 bytes, 15..254 (KNX 03_05_01 v01.10.01 4.3.7)
        {Pid::MaxApduLength, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, SBLIB_MAX_APDU_LENGTH},
        {Pid::Version, Pdt::Version, ACCESS_3_X, CONSTANT, VERSION_DPT217},
        {Pid::RoutingCount, Pdt::UnsignedChar, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::RoutingCount)},
        {Pid::MaxRetryCount, Pdt::Generic01, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::MaxRetryCount)},
        {Pid::Progmode, Pdt::Bitset8, ACCESS_3_3, WRITABLE | OBJECT, 0},
    };

    /**
     * The properties of the address table object (index 1), KNX 03_05_03 v02.01.01 3.9.3.3 and 06 Profiles v02.01.01
     * A.2.4 (p. 143). PID_TABLE_REFERENCE is a PDT_UNSIGNED_LONG (20 bit address, upper bits 0, KNX 03_05_01 v01.10.01
     * 4.2.7) of the 16 bit table address of the store. PID_TABLE (3/(3)) is read only here, it holds a group address
     * (4.16.8.2.4, Table 77 and Table 78). PID_ERROR_CODE (3/x) is a PDT_ENUM8 (4.2.28).
     */
    static constexpr PropertyEntry ADDR_TAB_PROPS[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, 0},
        {Pid::LoadStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::TableReference, Pdt::UnsignedLong, ACCESS_3_X, OBJECT, 0},
        {Pid::Table, Pdt::UnsignedInt, ACCESS_3_3, OBJECT, 0},
        {Pid::McbTable, Pdt::Generic08, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::ErrorCode, Pdt::Enum8, ACCESS_3_X, OBJECT, 0},
    };

    /**
     * The properties of the association table object (index 2), 06 Profiles v02.01.01 A.2.5 (p. 145). PID_TABLE (3/(3))
     * is read only here, its PDT_GENERIC_04 shows the format 1 of the table (KNX 03_05_01 v01.10.01 4.17.5.2.5, Table
     * 82).
     */
    static constexpr PropertyEntry ASSOC_TAB_PROPS[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, 0},
        {Pid::LoadStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::TableReference, Pdt::UnsignedLong, ACCESS_3_X, OBJECT, 0},
        {Pid::Table, Pdt::Generic04, ACCESS_3_3, OBJECT, 0},
        {Pid::McbTable, Pdt::Generic08, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::ErrorCode, Pdt::Enum8, ACCESS_3_X, OBJECT, 0},
    };

    /**
     * The properties of the group object table object (index 3), 06 Profiles v02.01.01 A.2.8 (p. 149). PID_TABLE
     * (3/(3)) is read only here, its PDT_GENERIC_02 holds a group object descriptor of the format 1 (KNX 03_05_01
     * v01.10.01 4.18.6.2.4.1.1, Table 85 to Table 87).
     */
    static constexpr PropertyEntry GROUP_OBJECT_TAB_PROPS[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, 0},
        {Pid::LoadStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::TableReference, Pdt::UnsignedLong, ACCESS_3_X, OBJECT, 0},
        {Pid::Table, Pdt::Generic02, ACCESS_3_3, OBJECT, 0},
        {Pid::McbTable, Pdt::Generic08, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::ErrorCode, Pdt::Enum8, ACCESS_3_X, OBJECT, 0},
    };

    /**
     * The properties of the application program 1 object (index 4), 06 Profiles v02.01.01 A.2.6 (p. 146).
     * PID_RUN_STATE_CONTROL is "(3/3)": optional, if implemented it must be writable; its type is PDT_CONTROL (KNX
     * 03_05_01 v01.10.01 4.24.2.1, note 94).
     */
    static constexpr PropertyEntry APP_PROGRAM1_PROPS[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, 0},
        {Pid::LoadStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::RunStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | RAM,
         static_cast<uint16_t>(SystemBRamValue::RunState)},
        {Pid::TableReference, Pdt::UnsignedLong, ACCESS_3_X, OBJECT, 0},
        {Pid::ProgramVersion, Pdt::Generic05, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::Program1Version)},
        {Pid::PeiType, Pdt::UnsignedChar, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::Program1PeiType)},
        {Pid::McbTable, Pdt::Generic08, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::ErrorCode, Pdt::Enum8, ACCESS_3_X, OBJECT, 0},
    };

    /**
     * The properties of the application program 2 (interface program) object (index 5), 06 Profiles v02.01.01 A.2.7
     * (p. 148). Interpretation: note 67 of A.2.6 makes the table of A.2.6 valid for both application programs of
     * SYSTEM B, there PID_RUN_STATE_CONTROL would be "(3/3)" and writable. The object has the object type of the
     * interface program (4) here, so A.2.7 applies: PID_RUN_STATE_CONTROL is "3/(3)", read only in the minimum
     * implementation of KNX 03_05_01 v01.10.01 4.24.2.1, the run state follows from the load state of the object.
     */
    static constexpr PropertyEntry APP_PROGRAM2_PROPS[] =
    {
        {Pid::ObjectType, Pdt::UnsignedInt, ACCESS_3_X, CONSTANT, 0},
        {Pid::LoadStateControl, Pdt::Control, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::RunStateControl, Pdt::Control, ACCESS_3_3, OBJECT, 0},
        {Pid::TableReference, Pdt::UnsignedLong, ACCESS_3_X, OBJECT, 0},
        {Pid::ProgramVersion, Pdt::Generic05, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::Program2Version)},
        {Pid::PeiType, Pdt::UnsignedChar, ACCESS_3_3, WRITABLE | STORE,
         static_cast<uint16_t>(SystemBValue::Program2PeiType)},
        {Pid::McbTable, Pdt::Generic08, ACCESS_3_3, WRITABLE | OBJECT, 0},
        {Pid::ErrorCode, Pdt::Enum8, ACCESS_3_X, OBJECT, 0},
    };

public:
    /**
     * The interface objects 0 to 5 of SYSTEM B (mask 07B0h) without a handler. The ETS addresses them by fixed index
     * without checking the object type, see KNX Spec 03_05_03 v02.01.01 3.9.3.3.
     */
    static constexpr PropertyObject OBJECTS[OBJECT_COUNT] =
    {
        {InterfaceObjectType::Device, DEVICE_OBJECT_PROPS,
         sizeof(DEVICE_OBJECT_PROPS) / sizeof(PropertyEntry), nullptr},
        {InterfaceObjectType::AddressTable, ADDR_TAB_PROPS,
         sizeof(ADDR_TAB_PROPS) / sizeof(PropertyEntry), nullptr},
        {InterfaceObjectType::AssociationTable, ASSOC_TAB_PROPS,
         sizeof(ASSOC_TAB_PROPS) / sizeof(PropertyEntry), nullptr},
        {InterfaceObjectType::GroupObjectTable, GROUP_OBJECT_TAB_PROPS,
         sizeof(GROUP_OBJECT_TAB_PROPS) / sizeof(PropertyEntry), nullptr},
        {InterfaceObjectType::ApplicationProgram, APP_PROGRAM1_PROPS,
         sizeof(APP_PROGRAM1_PROPS) / sizeof(PropertyEntry), nullptr},
        {InterfaceObjectType::InterfaceProgram, APP_PROGRAM2_PROPS,
         sizeof(APP_PROGRAM2_PROPS) / sizeof(PropertyEntry), nullptr},
    };
};

#endif /* SBLIB_EIB_SYSTEMB_PROPERTIES_H_ */
/** @}*/
