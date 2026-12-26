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
 * @file   systemb_properties.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/systemb/properties.h"
#include "sblib/utils.h"
#include <algorithm>
#include <cstring>

namespace
{
    // PID_ERROR_CODE, DPT_ErrorClass_System (KNX 03_07_02 v02.02.01 20.011)
    constexpr uint8_t ERROR_CLASS_NO_FAULT = 0;
    constexpr uint8_t ERROR_CLASS_GENERAL_DEVICE_FAULT = 1;
    constexpr uint8_t ERROR_CLASS_INSUFFICIENT_NON_VOLATILE_MEMORY = 6;
    constexpr uint8_t ERROR_CLASS_MEMORY_ALLOCATION_SIZE_ZERO = 8;
    constexpr uint8_t ERROR_CLASS_UNDEFINED_LOAD_COMMAND = 14;

    // load states (KNX 03_05_01 v01.10.01 4.23.2.3.1 Table 92), LoadCompleting is the internal value of an Additional
    // Load Control in Loading that loadEvent() evaluates
    constexpr uint8_t LOAD_STATE_UNLOADED = 0;
    constexpr uint8_t LOAD_STATE_LOADED = 1;
    constexpr uint8_t LOAD_STATE_LOADING = 2;
    constexpr uint8_t LOAD_STATE_ERROR = 3;
    constexpr uint8_t LOAD_STATE_LOAD_COMPLETING = 5;

    // load events, the first octet of the Load Control as a whole (KNX 03_05_01 v01.10.01 4.23.2.3.2 Table 93,
    // 03_05_02 v02.01.02 3.31.3); any other value is an unknown event
    constexpr uint32_t LOAD_EVENT_INDEX = 0;
    constexpr uint8_t LOAD_EVENT_NO_OPERATION = 0;
    constexpr uint8_t LOAD_EVENT_START_LOADING = 1;
    constexpr uint8_t LOAD_EVENT_LOAD_COMPLETED = 2;
    constexpr uint8_t LOAD_EVENT_ADDITIONAL_LOAD_CONTROLS = 3;
    constexpr uint8_t LOAD_EVENT_UNLOAD = 4;

    // the segment type of the Additional Load Controls is the second octet (KNX 03_05_02 v02.01.02 3.31.3)
    constexpr uint32_t LOAD_CONTROL_SEGMENT_TYPE_INDEX = 1;
    // segment type (KNX 03_05_02 v02.01.02 3.31.3): the data relative allocation is the only one of System B (03_05_03
    // v02.01.01 3.5.1.2 Table 4)
    constexpr uint8_t SEGMENT_DATA_RELATIVE_ALLOCATION = 0x0B;

    // DMP_LoadStateMachineWrite_RCo_IO has 10 octets (PID_LOAD_STATE_CONTROL, KNX 03_05_01 v01.10.01 4.2.5, 03_05_02
    // v02.01.02 3.31.3); the payload of the Additional Load Controls starts behind the load event and the segment type
    constexpr uint8_t LOAD_CONTROL_IO_LENGTH = 10;
    constexpr uint8_t LOAD_CONTROL_IO_PAYLOAD_OFFSET = 2;

    // payload of the data relative allocation (KNX 03_05_03 v02.01.01 3.5.1.2): requested size (4 octets, big endian),
    // mode, fill octet
    constexpr uint32_t ALLOCATION_SIZE_LENGTH = 4;
    constexpr uint32_t ALLOCATION_MODE_INDEX = 4;
    constexpr uint32_t ALLOCATION_FILL_INDEX = 5;
    /// bit 0 of the mode fills the allocated memory, bit 1 to 7 are reserved (KNX 03_05_02 v02.01.02 3.31.3.4 p. 142)
    constexpr uint8_t ALLOCATION_MODE_FILL_Msk = 0x01;

    // run states (KNX 03_05_01 v01.10.01 4.24.2.3.1 Table 95) and run state events (4.24.2.3.2 Table 96)
    constexpr uint8_t RUN_STATE_HALTED = 0;
    constexpr uint8_t RUN_STATE_TERMINATED = 3;
    constexpr uint8_t RUN_EVENT_RESTART = 1;
    constexpr uint8_t RUN_EVENT_STOP = 2;
    constexpr uint32_t RUN_EVENT_INDEX = 0; //!< a write holds the run state event in its first octet (4.24.2.1)

    // PID_PROGMODE: bit 0 is the programming mode, the other bits are reserved and 0 (KNX 03_05_01 v01.10.01 4.3.5)
    constexpr uint8_t PROGMODE_Msk = 0x01;
    // PID_ROUTING_COUNT: routing counter in bit 4..6, the other bits are reserved (KNX 03_05_01 v01.10.01 4.3.2 Table
    // 14). A BCU holds the routing count in the same bits, so the stored octet is the property value with the reserved
    // bits kept.
    constexpr uint8_t ROUTING_COUNT_Msk = 0x70;
    // PID_MAX_RETRY_COUNT (SystemBProperties::MAX_RETRY_BUSY_Msk, MAX_RETRY_NAK_Msk): a BCU holds busy_retry and
    // nak_retry in bit 7..5 and 2..0, so busy_retry is stored one bit higher.
    constexpr uint8_t MAX_RETRY_STORED_Msk = 0xE7;
    constexpr uint8_t MAX_RETRY_BUSY_STORED_SHIFT = 1;

    // CRC16-CCITT of the MCB (KNX 03_05_01 v01.10.01 4.2.27.1.2 p. 40), the store is read in chunks of
    // CRC16_CHUNK_SIZE octets. The spec contradicts itself on the start value: its parameters name the initial value
    // FFFFh, its example ("123456789" gives E5CCh) results only from the start value 1D0Fh, FFFFh gives 29B1h. The
    // core follows the example, the one value of the spec that can be checked; the former SYSTEM B code of the lib
    // started with 1D0Fh as well.
    constexpr uint16_t CRC16_START = 0x1D0F;
    constexpr uint16_t CRC16_POLYNOMIAL = 0x1021;
    constexpr uint16_t CRC16_TOP_BIT_Msk = 0x8000;
    constexpr uint32_t CRC16_CHUNK_SIZE = 16;

    constexpr uint32_t BITS_PER_OCTET = 8;
    /// largest element of a property type (PDT_GENERIC_20, KNX 03_07_03 v01.04.01 4)
    constexpr uint32_t MAX_VALUE_SIZE = 20;

    /** Continues the CRC16-CCITT @p crc over @p length octets at @p data */
    uint16_t crc16Update(uint16_t crc, const uint8_t* data, const uint32_t length)
    {
        for (uint32_t idx = 0; idx < length; idx++)
        {
            crc = static_cast<uint16_t>(crc ^ (data[idx] << BITS_PER_OCTET));
            for (uint32_t bit = 0; bit < BITS_PER_OCTET; bit++)
            {
                const bool topBit = (crc & CRC16_TOP_BIT_Msk) != 0;
                crc = static_cast<uint16_t>(crc << 1);
                if (topBit)
                {
                    crc ^= CRC16_POLYNOMIAL;
                }
            }
        }
        return crc;
    }

    /**
     * Copies @p length octets of a value between the store (numbers with the least significant octet first) and a
     * telegram: numbers reversed, byte arrays in the same order.
     */
    void copyValue(const PropertyDataType type, uint8_t* dst, const uint8_t* src, const uint32_t length)
    {
        if (type < PDT_CHAR_BLOCK)
        {
            reverseCopy(dst, src, static_cast<int>(length));
        }
        else
        {
            memcpy(dst, src, length);
        }
    }

    /**
     * @return true for the properties of the device object that are not stored in the format of the property
     *         (KNX 03_05_01 v01.10.01 4.3.2 PID_ROUTING_COUNT, 4.3.3 PID_MAX_RETRY_COUNT, 4.3.5 PID_PROGMODE)
     */
    bool isConvertedDeviceProperty(const uint8_t objectIdx, const PropertyID id)
    {
        return (objectIdx == static_cast<uint8_t>(InterfaceObjectType::Device)) &&
               ((id == PID_ROUTING_COUNT) || (id == PID_MAX_RETRY_COUNT) || (id == PID_PROGMODE));
    }
} // namespace

SystemBProperties::SystemBProperties(SystemBStore& store, SystemBHost& host, const SystemBValueOffsets& valueOffsets) :
    store(store),
    host(host),
    valueOffsets(valueOffsets)
{
    for (uint8_t objectIdx = 0; objectIdx < OBJECT_COUNT; objectIdx++)
    {
        systemObjects[objectIdx] = OBJECTS[objectIdx];
        systemObjects[objectIdx].handler = this;
    }
}

uint32_t SystemBProperties::tableIndex(const uint8_t objectIdx)
{
    // the store numbers the tables of the interface objects 1 to 5 from 0, the device object has none (the index
    // wraps around to an invalid one)
    return static_cast<uint32_t>(objectIdx) - 1;
}

uint32_t SystemBProperties::tableEntrySize(const uint8_t objectIdx)
{
    switch (objectIdx)
    {
        case OBJECT_IDX_ADDRESS_TABLE:
            return ADDRESS_TABLE_ENTRY_SIZE;

        case OBJECT_IDX_ASSOCIATION_TABLE:
            return ASSOCIATION_TABLE_ENTRY_SIZE;

        case OBJECT_IDX_GROUP_OBJECT_TABLE:
            return GROUP_OBJECT_TABLE_ENTRY_SIZE;

        default:
            return 0;
    }
}

uint32_t SystemBProperties::valueAddress(const SystemBValue value) const
{
    return store.memoryLayout().start + valueOffsets.offset(value);
}

uint16_t SystemBProperties::crc16(const uint8_t* data, const uint32_t length)
{
    return crc16Update(CRC16_START, data, length);
}

void SystemBProperties::setWriteFailedErrorCode(const uint8_t objectIdx) const
{
    // the last error before the transition to Error counts (03_05_01 v01.10.01 4.2.28), the code replaces one the load
    // event set before; the store ignores the device object
    store.setErrorCode(tableIndex(objectIdx), ERROR_CLASS_GENERAL_DEVICE_FAULT);
}

uint8_t SystemBProperties::downloadWriteFailed()
{
    host.userMemoryWriteFailed(); // in Loading: Error and PID_ERROR_CODE 1
    failHardInDebug();
    return LOAD_STATE_ERROR;
}

bool SystemBProperties::propertyWriteFailed()
{
    // the elements are checked before, so the memory failed: every load state machine in Loading goes to Error
    // with PID_ERROR_CODE 1 (KNX 03_05_01 v01.10.01 4.23.2.3.2); the response has no elements (03_03_07 v02.01.01
    // 3.4.4.2)
    host.userMemoryWriteFailed();
    failHardInDebug();
    return false;
}

/*
 * Load State Machine of SYSTEM B, Realisation Type 1 (property based), KNX 03_05_01 v01.10.01 4.23.2.3.3 Table 94 and
 * 03_05_03 v02.01.01 3.5 Table 4. Next state by load event (rows) and current state (columns). The states Unloading and
 * LoadCompleting are never stored, a stored value above Error is treated like Error.
 *
 *                        Unloaded  Loaded   Loading  Error
 *  No Operation (00h)    Unloaded  Loaded   Loading  Error
 *  Start Loading (01h)   Loading   Loading  Loading  Error
 *  Load Completed (02h)  Unloaded  Loaded   Loaded   Error
 *  Additional (03h)      Unloaded  Error    Loading  Error    (Loading, if the segment is accepted)
 *  Unload (04h)          Unloaded  Unloaded Unloaded Unloaded
 *
 * A Data Relative Allocation (Additional, segment type 0Bh) in Loaded is ignored and the state stays Loaded (03_05_03
 * v02.01.01 3.5.1.2). Unknown load events (03_05_01 v01.10.01 4.23.2.3.2) and too short data leave the state unchanged.
 * Additional Load Controls in Loading return LoadCompleting, loadEvent() evaluates the segment.
 */
uint8_t SystemBProperties::loadStateMachine(const uint8_t objectIdx, const uint8_t* data, const int32_t length)
{
    uint8_t currentState = LOAD_STATE_ERROR;
    const uint8_t storedState = host.loadState(objectIdx);
    if (storedState <= LOAD_STATE_ERROR)
    {
        currentState = storedState;
    }

    if (length < LOAD_CONTROL_IO_LENGTH)
    {
        return currentState;
    }

    uint8_t newState = currentState;
    switch (data[LOAD_EVENT_INDEX])
    {
        case LOAD_EVENT_NO_OPERATION:
            break;

        case LOAD_EVENT_START_LOADING:
            if (currentState != LOAD_STATE_ERROR)
            {
                newState = LOAD_STATE_LOADING;
            }
            break;

        case LOAD_EVENT_LOAD_COMPLETED:
            if (currentState == LOAD_STATE_LOADING)
            {
                newState = LOAD_STATE_LOADED;
            }
            break;

        case LOAD_EVENT_ADDITIONAL_LOAD_CONTROLS:
        {
            // KNX 03_05_03 v02.01.01 3.5.1.2: an allocation occurs in Loading only, "In all other states the memory
            // allocation shall be ignored": state, table reference and error code stay. This rule of System B goes
            // before the transition to Error of 03_05_01 v01.10.01 Table 94.
            const bool allocation = (data[LOAD_CONTROL_SEGMENT_TYPE_INDEX] == SEGMENT_DATA_RELATIVE_ALLOCATION);
            if (currentState == LOAD_STATE_LOADING)
            {
                newState = LOAD_STATE_LOAD_COMPLETING;
            }
            else if ((currentState == LOAD_STATE_LOADED) && !allocation)
            {
                // Interpretation: 03_05_01 v01.10.01 Table 94 lets the other Additional Load Controls in Loaded end in
                // Error, the spec names no code. The command is not defined in this state, so code 14 (undefined load
                // command received). Not 3: the data of the command are not the problem.
                newState = LOAD_STATE_ERROR;
                store.setErrorCode(tableIndex(objectIdx), ERROR_CLASS_UNDEFINED_LOAD_COMMAND);
            }
            break;
        }

        case LOAD_EVENT_UNLOAD:
            newState = LOAD_STATE_UNLOADED;
            break;

        default:
            break;
    }
    return newState;
}

bool SystemBProperties::setAllocation(const uint32_t tableIdx, const uint16_t address, const uint32_t size)
{
    // all fields are written, also if one of the writes fails; the MCB element 1 starts with the size of the segment
    bool written = store.setTableAddr(tableIdx, address);
    written = store.setAllocationSize(tableIdx, size) && written;
    written = store.setMcbSize(tableIdx, size, 1) && written;
    written = store.setDefaultMcbAccess(tableIdx) && written;
    return written;
}

/*
 * Additional Load Control: Data Relative Allocation (segment type 0Bh), KNX 03_05_03 v02.01.01 3.5.1.2.
 *
 * The segment is allocated ascending in the allocation range of the layout, the first one at the start, the following
 * ones behind the segments in use. A table with a segment is allocated again at its base if the new size fits up to
 * the next segment or up to the end of the range; otherwise the allocation fails, the segment is never moved. A table
 * without a segment (never loaded or unloaded) gets the lowest gap between the segments of the other tables that is
 * large enough (SystemBStore::lowestFreeAddress()), so that the segment of a partial download returns to its base. If
 * the segment does not fit (error code 6), the table address, the allocation size and the MCB size are set to 0 and
 * the load state is Error. Bit 0 of the mode fills the new segment with the fill octet, the reserved bits 1 to 7 are
 * not evaluated.
 *
 * Interpretation: 03_05_03 v02.01.01 3.5.1.2 does not say what a size of 0 is. It is taken as an error: the load state
 * is Error with the error code 8 "memory allocation command with size 0 received" (KNX 03_07_02 v02.02.01 20.011 p. 55,
 * set on the transition to Error, 03_05_01 v01.10.01 4.2.28 p. 40). No memory is allocated, so the table address is 0
 * ("In any other case the reference pointer shall be set to zero", 03_05_03 v02.01.01 3.5.1.2 p. 39), the allocation
 * size and the MCB size are 0 as well.
 *
 * If a write of the allocation or of the fill octet fails, the load state is Error: an error during the load process
 * (KNX 03_05_01 v01.10.01 4.23.2.3.2), see downloadWriteFailed(). Its code 1 replaces the code 8 or 6 set before, the
 * last error before the transition to Error counts (4.2.28).
 */
uint8_t SystemBProperties::dataRelativeAllocation(const uint8_t objectIdx, const uint8_t* payload)
{
    uint32_t requestedSize = 0;
    for (uint32_t idx = 0; idx < ALLOCATION_SIZE_LENGTH; idx++)
    {
        requestedSize = (requestedSize << BITS_PER_OCTET) | payload[idx]; // big endian
    }

    const uint32_t tableIdx = tableIndex(objectIdx);
    if (tableIdx >= SystemBLayout::TABLE_COUNT)
    {
        // no error code: the object (e.g. the device object) has no PID_ERROR_CODE and no place in the store for it
        return LOAD_STATE_ERROR;
    }

    if (requestedSize == 0)
    {
        store.setErrorCode(tableIdx, ERROR_CLASS_MEMORY_ALLOCATION_SIZE_ZERO);
        // no memory is allocated, the table has no address
        if (!setAllocation(tableIdx, 0, 0))
        {
            return downloadWriteFailed();
        }
        return LOAD_STATE_ERROR;
    }

    const SystemBLayout& layout = store.memoryLayout();
    uint32_t newAddress = store.tableAddr(tableIdx);
    bool fits;
    if ((newAddress >= layout.allocationStart) && (newAddress < layout.allocationEnd))
    {
        // KNX 03_05_03 v02.01.01 3.5.1.2: a segment that has a base is allocated again at the original base. The new
        // size fits up to the next segment of another table or up to the end of the range. The segment is not moved:
        // the load procedures of the ETS for 07B0h unload the object before they allocate it, so only a client that
        // allocates again without an Unload gets here.
        fits = (requestedSize <= store.nextSegmentStart(newAddress, tableIdx) - newAddress);
    }
    else
    {
        // An Unload sets the table reference to 0 (03_05_03 v02.01.01 3.5.1.2), the old base is not known any more. The
        // partial download unloads and allocates only the application program and the ETS requires the same base
        // pointer afterwards (03_05_03 v02.01.01 3.9.3.6, remarks on differences (p. 81)). Interpretation: the lowest
        // gap that is large enough is the place the segment had, as long as the segments of the other tables did not
        // move.
        newAddress = store.lowestFreeAddress(tableIdx, requestedSize);
        fits = (newAddress <= layout.allocationEnd) && (requestedSize <= layout.allocationEnd - newAddress);
    }

    if (!fits)
    {
        // error code 6: insufficient non volatile memory (DPT_ErrorClass_System), see KNX 03_05_01 v01.10.01 4.2.28
        store.setErrorCode(tableIdx, ERROR_CLASS_INSUFFICIENT_NON_VOLATILE_MEMORY);
        if (!setAllocation(tableIdx, 0, 0))
        {
            return downloadWriteFailed();
        }
        return LOAD_STATE_ERROR;
    }

    // the allocation size is the segment of the table, the MCB element 1 starts with it (the Management Client may
    // overwrite the element with the size of a subsegment in Loading)
    bool written = setAllocation(tableIdx, static_cast<uint16_t>(newAddress), requestedSize);
    if ((payload[ALLOCATION_MODE_INDEX] & ALLOCATION_MODE_FILL_Msk) != 0)
    {
        written = store.fill(newAddress, requestedSize, payload[ALLOCATION_FILL_INDEX]) && written;
    }

    if (!written)
    {
        return downloadWriteFailed();
    }
    return LOAD_STATE_LOADING;
}

uint16_t SystemBProperties::memoryCrc16(const uint32_t address, const uint32_t size) const
{
    if ((address == 0) || (size == 0))
    {
        return 0;
    }

    uint16_t crc = CRC16_START;
    uint8_t chunk[CRC16_CHUNK_SIZE];
    for (uint32_t offset = 0; offset < size; offset += CRC16_CHUNK_SIZE)
    {
        const uint32_t count = std::min(CRC16_CHUNK_SIZE, size - offset);
        if (!store.read(address + offset, chunk, count))
        {
            return 0; // not all octets are in the store
        }
        crc = crc16Update(crc, chunk, count);
    }
    return crc;
}

/*
 * The elements of the MCB divide the segment into subsegments and carry the checksum of their subsegment (KNX
 * 03_05_01 v01.10.01 4.18.6.2.5, 4.20.3.3.7). Size, CRC control byte and access of the elements are not changed, the
 * allocation wrote the size of the segment into the element 1 and the Management Client may have overwritten it in
 * Loading. Interpretation: the spec names neither the start of a subsegment nor the CRC of an empty one. The
 * subsegments follow each other in the order of the elements from the table reference on. An element with the size 0 or
 * a subsegment that does not end within the allocated segment gets the CRC 0, like a segment outside of the store.
 */
void SystemBProperties::setSubsegmentCrcs(const uint32_t tableIdx)
{
    const uint32_t segmentAddr = store.tableAddr(tableIdx);
    const uint64_t segmentEnd = static_cast<uint64_t>(segmentAddr) + store.allocationSize(tableIdx);
    uint64_t subsegmentAddr = segmentAddr;
    for (uint32_t element = 1; element <= store.mcbElements(tableIdx); element++)
    {
        const uint32_t size = store.mcbSize(tableIdx, element);
        uint16_t crc = 0;
        if ((subsegmentAddr <= segmentEnd) && (size <= segmentEnd - subsegmentAddr))
        {
            crc = memoryCrc16(static_cast<uint32_t>(subsegmentAddr), size);
        }
        store.setMcbCrc(tableIdx, crc, element);
        subsegmentAddr += size;
    }
}

uint8_t SystemBProperties::loadEvent(const uint8_t objectIdx, const uint8_t* data, const int32_t length)
{
    if (length != LOAD_CONTROL_IO_LENGTH)
    {
        // an illegal event, the state stays unchanged (03_05_01 v01.10.01 4.23.2.3.2)
        return loadStateMachine(objectIdx, data, 0);
    }

    // The actions below belong to the transition or to the event, not to the resulting state: the CRC to the
    // transition from Loading to Loaded (KNX 03_05_01 v01.10.01 4.2.27.1.2 p. 39, Table 94), so No Operation or Load
    // Completed in Loaded keep the CRC and a later change of the memory stays visible; the free segment and the
    // table reference 0 to the event Unload, also in Unloaded (03_05_03 v02.01.01 3.5.1.2 Table 4 p. 39), and not to
    // another event that leaves Unloaded unloaded.
    const uint8_t stateBefore = host.loadState(objectIdx);
    const uint8_t newState = loadStateMachine(objectIdx, data, length);
    const bool unload = (data[LOAD_EVENT_INDEX] == LOAD_EVENT_UNLOAD);
    if ((newState == stateBefore) && !unload)
    {
        return newState;
    }

    const uint32_t tableIdx = tableIndex(objectIdx);
    if (newState == LOAD_STATE_LOADED)
    {
        // on the transition from Loading to Loaded the CRC of each subsegment of the table goes into its MCB element
        setSubsegmentCrcs(tableIdx);
        return newState;
    }

    if (newState == LOAD_STATE_UNLOADED)
    {
        // table reference, allocation size and all MCB elements are cleared on unload, the segment is free again and
        // the sizes of old subsegments do not count for the next download
        store.setTableAddr(tableIdx, 0);
        store.setAllocationSize(tableIdx, 0);
        store.clearMcb(tableIdx);
        store.setDefaultMcbAccess(tableIdx);
        // the error code is set to 0 (no error) when the load state changes from Error to a different state, the
        // only way out of Error is Unload (KNX 03_05_01 v01.10.01 4.2.28 and Table 94)
        store.setErrorCode(tableIdx, ERROR_CLASS_NO_FAULT);
        if (objectIdx == OBJECT_IDX_APPLICATION_PROGRAM1)
        {
            // Unload takes a Terminated application to Halted, so it runs again when it is loaded (KNX 03_05_01
            // v01.10.01 Table 97, Figure 65). Halted is read from the load state, see applicationRunState().
            host.setRamValue(SystemBRamValue::RunState, RUN_STATE_RUNNING);
        }
        return newState;
    }

    if (newState != LOAD_STATE_LOAD_COMPLETING)
    {
        return newState;
    }

    // Additional Load Control in Loading: the segment type is the second octet
    switch (data[LOAD_CONTROL_SEGMENT_TYPE_INDEX])
    {
        case SEGMENT_DATA_RELATIVE_ALLOCATION:
            return dataRelativeAllocation(objectIdx, data + LOAD_CONTROL_IO_PAYLOAD_OFFSET);

        default:
            // KNX 03_05_03 v02.01.01 3.5.1.2 Table 4 defines only the data relative allocation (0Bh) for System B.
            // Interpretation: the spec names no code, so every other segment type is an undefined load command, code
            // 14 (KNX 03_07_02 v02.02.01 20.011): the segment control record
            // (absolute data segment 00h, absolute task segment 02h), the stack segment (01h), the task pointer (03h)
            // and the relative allocation (0Ah) too.
            store.setErrorCode(tableIdx, ERROR_CLASS_UNDEFINED_LOAD_COMMAND);
            IF_DEBUG(fatalError());
            return LOAD_STATE_ERROR;
    }
}

uint16_t SystemBProperties::maxElements(const uint8_t objectIdx, const PropertyEntry& property)
{
    if ((property.id == PID_MCB_TABLE) && (objectIdx > static_cast<uint8_t>(InterfaceObjectType::Device)))
    {
        return static_cast<uint16_t>(store.mcbElements(tableIndex(objectIdx)));
    }

    const uint32_t entrySize = tableEntrySize(objectIdx);
    if ((property.id == PID_TABLE) && (entrySize != 0))
    {
        // also without an allocated segment, the management client reads it before the unload (KNX 03_05_01 v01.10.01
        // 4.17.5.3.1) and 0 indicates a problem (KNX 03_03_07 v02.01.01 3.4.3.1)
        return static_cast<uint16_t>(tableMaxElements(store.memoryLayout(), entrySize));
    }
    return 1;
}

uint16_t SystemBProperties::currentElements(const uint8_t objectIdx, const PropertyEntry& property)
{
    if ((property.id == PID_TABLE) && (tableEntrySize(objectIdx) != 0))
    {
        return static_cast<uint16_t>(tableEntryCount(objectIdx));
    }
    return maxElements(objectIdx, property);
}

uint32_t SystemBProperties::tableEntryCount(const uint8_t objectIdx)
{
    // the content is valid in the load state Loaded only (KNX 03_05_01 v01.10.01 4.16.8.2.4, 4.17.5.2.5,
    // 4.18.6.2.4.1.1). Interpretation: outside of Loaded PID_TABLE has 0 elements, the spec does not say what it
    // reports then.
    const uint32_t tableIdx = tableIndex(objectIdx);
    uint8_t length[TABLE_LENGTH_FIELD_SIZE];
    if ((host.loadState(objectIdx) != LOAD_STATE_LOADED) || (store.tableAddr(tableIdx) == 0) ||
        !host.readTable(objectIdx, 0, length, TABLE_LENGTH_FIELD_SIZE))
    {
        return 0;
    }

    // a length beyond the allocated segment does not let PID_TABLE read behind the segment
    const uint32_t size = store.allocationSize(tableIdx);
    const uint32_t entrySize = tableEntrySize(objectIdx);
    uint32_t allocatedEntries = 0;
    if (size >= TABLE_LENGTH_FIELD_SIZE)
    {
        allocatedEntries = (size - TABLE_LENGTH_FIELD_SIZE) / entrySize;
    }
    const uint32_t entries = (static_cast<uint32_t>(length[0]) << BITS_PER_OCTET) | length[1]; // big endian
    return std::min(entries, allocatedEntries);
}

bool SystemBProperties::readTableElements(const uint8_t objectIdx, const uint8_t count, const uint16_t start,
                                          PropertyResponse& response)
{
    // the element n is the n-th entry of the table (KNX 03_05_01 v01.10.01 4.16.8.2.4, 4.17.5.2.5, 4.18.6.2.4.1.1)
    const uint32_t entries = tableEntryCount(objectIdx);
    const uint32_t entrySize = tableEntrySize(objectIdx);
    const uint32_t length = count * entrySize;
    if ((count < 1) || (static_cast<uint32_t>(start + count - 1) > entries) || (length > response.capacity))
    {
        return false; // elements out of range or length error
    }

    const uint32_t offset = TABLE_LENGTH_FIELD_SIZE + (start - 1) * entrySize;
    if (!host.readTable(objectIdx, offset, response.data, length))
    {
        return false;
    }
    response.length = static_cast<uint8_t>(length);
    return true;
}

bool SystemBProperties::readMcbElements(const uint8_t objectIdx, const uint32_t first, const uint32_t count,
                                        uint8_t* dst)
{
    // the elements in the order of KNX 03_05_01 v01.10.01 Table 12
    const uint32_t tableIdx = tableIndex(objectIdx);
    const uint32_t address = store.mcbElementAddress(tableIdx, first);
    if ((address == 0) || (count < 1) || (first + count - 1 > store.mcbElements(tableIdx)))
    {
        return false;
    }
    return store.read(address, dst, count * SystemBLayout::MCB_ELEMENT_SIZE);
}

uint8_t SystemBProperties::applicationRunState() const
{
    if (!host.applicationLoaded())
    {
        return RUN_STATE_HALTED; // KNX 03_05_01 v01.10.01 4.24.2.3.3 e
    }
    // Interpretation: the run state Ready (Table 95) is never reported, also if the application program 1 is loaded
    // and a table is not; the run state follows the application program 1 only
    return host.ramValue(SystemBRamValue::RunState);
}

bool SystemBProperties::readConvertedValue(const PropertyEntry& property, uint8_t& value)
{
    if (property.id == PID_PROGMODE)
    {
        value = 0;
        if (host.programmingMode())
        {
            value = PROGMODE_Msk;
        }
        return true;
    }

    uint8_t stored;
    if (!store.read(valueAddress(static_cast<SystemBValue>(property.value)), &stored, 1))
    {
        return false;
    }

    value = stored & ROUTING_COUNT_Msk;
    if (property.id == PID_MAX_RETRY_COUNT)
    {
        value = ((stored >> MAX_RETRY_BUSY_STORED_SHIFT) & MAX_RETRY_BUSY_Msk) | (stored & MAX_RETRY_NAK_Msk);
    }
    return true;
}

bool SystemBProperties::writeConvertedValue(const PropertyEntry& property, const uint8_t value)
{
    if (property.id == PID_PROGMODE)
    {
        return host.setProgrammingMode((value & PROGMODE_Msk) != 0); // like the programming button
    }

    // reserved bits of the value are ignored, the reserved bits of the stored octet are kept
    const uint32_t address = valueAddress(static_cast<SystemBValue>(property.value));
    uint8_t stored;
    if (!store.read(address, &stored, 1))
    {
        return false;
    }

    if (property.id == PID_MAX_RETRY_COUNT)
    {
        stored = (stored & ~MAX_RETRY_STORED_Msk) | ((value & MAX_RETRY_BUSY_Msk) << MAX_RETRY_BUSY_STORED_SHIFT) |
                 (value & MAX_RETRY_NAK_Msk);
    }
    else
    {
        stored = (stored & ~ROUTING_COUNT_Msk) | (value & ROUTING_COUNT_Msk);
    }

    if (!store.write(address, &stored, 1))
    {
        return propertyWriteFailed();
    }
    return true;
}

bool SystemBProperties::readValue(const uint8_t objectIdx, const PropertyEntry& property, const uint32_t offset,
                                  const uint32_t length, uint8_t* dst)
{
    const uint32_t size = propertyTypeSize(property.type);
    switch (static_cast<SystemBSource>(property.handlerControl()))
    {
        case SystemBSource::Constant:
        {
            // the value with the most significant octet first; a constant has at most the octets of
            // PropertyEntry::value, and the octets read lie inside the value
            uint8_t value[sizeof(property.value)];
            if ((size > sizeof(value)) || (offset + length > size))
            {
                return false;
            }
            for (uint32_t idx = 0; idx < size; idx++)
            {
                value[idx] = static_cast<uint8_t>(property.value >> ((size - 1 - idx) * BITS_PER_OCTET));
            }
            memcpy(dst, value + offset, length);
            return true;
        }

        case SystemBSource::Store:
        {
            uint8_t value[MAX_VALUE_SIZE];
            const uint32_t address = valueAddress(static_cast<SystemBValue>(property.value));
            if ((length > sizeof(value)) || !store.read(address + offset, value, length))
            {
                return false;
            }
            copyValue(property.type, dst, value, length);
            return true;
        }

        case SystemBSource::Ram:
            if (length == 0)
            {
                return true; // no element, nothing to read (count 0)
            }
            if (property.value == static_cast<uint16_t>(SystemBRamValue::RunState))
            {
                dst[0] = applicationRunState();
                return true;
            }
            dst[0] = host.ramValue(static_cast<SystemBRamValue>(property.value));
            return true;

        case SystemBSource::Object:
            break;
    }

    switch (property.id)
    {
        case PID_LOAD_STATE_CONTROL:
            dst[0] = host.loadState(objectIdx); // also Error that the host keeps in RAM
            return true;

        case PID_ERROR_CODE:
            dst[0] = store.errorCode(tableIndex(objectIdx));
            return true;

        case PID_RUN_STATE_CONTROL:
        {
            // the application program 2 in the minimum implementation (KNX 03_05_01 v01.10.01 4.24.2.1): the executable
            // part can only run if its load state is Loaded (4.24.2.3.4), so the run state is Running in Loaded and
            // Halted, "halted or not loaded" (Table 95), in every other load state
            dst[0] = RUN_STATE_HALTED;
            if (host.loadState(objectIdx) == LOAD_STATE_LOADED)
            {
                dst[0] = RUN_STATE_RUNNING;
            }
            return true;
        }

        default:
            return false;
    }
}

bool SystemBProperties::read(const uint8_t objectIdx, const PropertyEntry& property, const uint8_t count,
                             const uint16_t start, PropertyResponse& response)
{
    if ((property.id == PID_TABLE) && (tableEntrySize(objectIdx) != 0))
    {
        return readTableElements(objectIdx, count, start, response); // read from the table
    }

    if (start + count - 1 > maxElements(objectIdx, property))
    {
        return false; // elements out of range
    }

    const uint32_t size = propertyTypeSize(property.type);
    const uint32_t length = count * size;
    if (length > response.capacity)
    {
        return false; // length error
    }

    const uint32_t first = start - 1u;
    bool done;
    if (isConvertedDeviceProperty(objectIdx, property.id))
    {
        done = readConvertedValue(property, response.data[0]);
    }
    else if (property.id == PID_MCB_TABLE)
    {
        done = readMcbElements(objectIdx, start, count, response.data);
    }
    else if (property.type == PDT_UNSIGNED_LONG)
    {
        // PID_TABLE_REFERENCE: the 4 octet value holds the 16 bit table address of the store, the upper 16 bit are 0
        // (KNX 03_05_01 v01.10.01 4.2.7); one element only
        const uint32_t address = store.tableAddr(tableIndex(objectIdx));
        done = (first == 0) && (count == 1);
        for (uint32_t idx = 0; idx < length; idx++)
        {
            response.data[idx] = static_cast<uint8_t>(address >> ((length - 1 - idx) * BITS_PER_OCTET));
        }
    }
    else
    {
        done = readValue(objectIdx, property, first * size, length, response.data);
    }

    if (!done)
    {
        return false;
    }
    response.length = static_cast<uint8_t>(length);
    return true;
}

bool SystemBProperties::writeRunState(const uint8_t count, const uint16_t start, const uint8_t* data,
                                      const int dataLength, PropertyResponse& response)
{
    // exactly one element at the start index 1 with data (standard error handling, KNX 03_05_01 v01.10.01 4.24.2.4 and
    // 03_03_07 v02.01.01 3.4.4.2)
    if ((count != 1) || (start != 1) || (dataLength < 1))
    {
        return false;
    }

    const bool loaded = host.applicationLoaded();
    switch (data[RUN_EVENT_INDEX])
    {
        case RUN_EVENT_RESTART:
            // Interpretation: the Restart of a loaded object restarts the whole device after the response like
            // A_Restart, so the application starts again over Halted and Ready to Running; not loaded, it stays
            // Halted and starts when it is loaded
            host.setRamValue(SystemBRamValue::RunState, RUN_STATE_RUNNING);
            if (loaded)
            {
                host.requestRestart(RestartType::Basic);
            }
            break;

        case RUN_EVENT_STOP:
            // Terminated if the object is loaded (03_05_01 v01.10.01 Figure 65 note c), not loaded it stays Halted
            if (loaded)
            {
                host.setRamValue(SystemBRamValue::RunState, RUN_STATE_TERMINATED);
            }
            break;

        default: // No Operation, unknown events are ignored (4.24.2.3.3)
            break;
    }

    response.data[0] = applicationRunState(); // the run state read back
    response.length = 1;
    return true;
}

bool SystemBProperties::writeMcb(const uint8_t objectIdx, const uint8_t count, const uint16_t start,
                                 const uint8_t* data, const uint32_t length, const int dataLength,
                                 PropertyResponse& response)
{
    // KNX 03_05_01 v01.10.01 4.2.27: writing the MCB has an effect in the load state Loading only. The data are exactly
    // the count elements of 8 octets (03_03_07 v02.01.01 3.4.4.2), other lengths are rejected.
    if ((host.loadState(objectIdx) != LOAD_STATE_LOADING) || (count < 1) ||
        (static_cast<int>(length) != dataLength))
    {
        return false;
    }

    if (!store.write(store.mcbElementAddress(tableIndex(objectIdx), start), data, length))
    {
        return propertyWriteFailed();
    }
    return readMcbElements(objectIdx, start, count, response.data); // the value read back (03_03_07 v02.01.01 3.4.4.2)
}

bool SystemBProperties::writeValue(const uint8_t objectIdx, const PropertyEntry& property, const uint32_t offset,
                                   const uint8_t* data, const uint32_t length, PropertyResponse& response)
{
    switch (static_cast<SystemBSource>(property.handlerControl()))
    {
        case SystemBSource::Store:
        {
            // numbers are stored reversed, byte arrays in telegram order
            uint8_t value[MAX_VALUE_SIZE];
            if (length > sizeof(value))
            {
                return false;
            }
            copyValue(property.type, value, data, length);
            if (!store.write(valueAddress(static_cast<SystemBValue>(property.value)) + offset, value, length))
            {
                return propertyWriteFailed();
            }
            break;
        }

        case SystemBSource::Ram:
            // a write of 0 elements (count 0) has no data and changes nothing, like a write of 0 octets before
            if (length >= 1)
            {
                host.setRamValue(static_cast<SystemBRamValue>(property.value), data[0]);
            }
            break;

        default:
            return false; // no other property is written as a value
    }

    // the response holds the value read back (03_03_07 v02.01.01 3.4.4.2)
    return readValue(objectIdx, property, offset, length, response.data);
}

bool SystemBProperties::write(const uint8_t objectIdx, const PropertyEntry& property, const uint8_t count,
                              const uint16_t start, const uint8_t* data, const int dataLength,
                              PropertyResponse& response)
{
    // PID_RUN_STATE_CONTROL is PDT_CONTROL too, its write is a run state event and not a load event
    if (property.id == PID_RUN_STATE_CONTROL)
    {
        return writeRunState(count, start, data, dataLength, response);
    }

    if (property.type == PDT_CONTROL)
    {
        // the host stores the new state, the response holds the stored state, Error if the memory can't be written
        response.data[0] = host.storeLoadState(objectIdx, loadEvent(objectIdx, data, dataLength));
        response.length = 1;
        return true;
    }

    if ((start == 0) || (start + count - 1 > maxElements(objectIdx, property)))
    {
        return false; // writing element 0 would reset the number of elements, or the elements are out of range
    }

    const uint32_t size = propertyTypeSize(property.type);
    const uint32_t length = count * size;
    if ((length > response.capacity) || (static_cast<int>(length) > dataLength))
    {
        return false; // the data does not fit into the telegram
    }

    bool written;
    if (isConvertedDeviceProperty(objectIdx, property.id))
    {
        // the properties hold one octet, there is no data to write for count 0; the response holds the value read
        // back
        written = (count == 1) && writeConvertedValue(property, data[0]) &&
                  readConvertedValue(property, response.data[0]);
    }
    else if (property.id == PID_MCB_TABLE)
    {
        written = writeMcb(objectIdx, count, start, data, length, dataLength, response);
    }
    else
    {
        written = writeValue(objectIdx, property, (start - 1u) * size, data, length, response);
    }

    if (!written)
    {
        return false;
    }
    response.length = static_cast<uint8_t>(length);
    return true;
}
/** @}*/
