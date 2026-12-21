/*
 *  properties.cpp - properties of EIB objects for all BCUs except BCU 1
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/core.h>
#include <sblib/eib/bcu1.h>

#include <algorithm> // for std::min in memoryCrc16()
#include <cstring> // for memcpy in propertyValueReadTelegram()

#include <sblib/eib/propertiesSYSTEMB.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/bus.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/eib/typesSYSTEMB.h>

// PID_ERROR_CODE, DPT_ErrorClass_System (KNX 03_07_02 20.011)
static constexpr uint8_t ERROR_CLASS_NO_FAULT = 0;
static constexpr uint8_t ERROR_CLASS_GENERAL_DEVICE_FAULT = 1;
static constexpr uint8_t ERROR_CLASS_CONFIGURATION_FAULT = 3;
static constexpr uint8_t ERROR_CLASS_INSUFFICIENT_NON_VOLATILE_MEMORY = 6;
static constexpr uint8_t ERROR_CLASS_MEMORY_ALLOCATION_SIZE_ZERO = 8;
static constexpr uint8_t ERROR_CLASS_UNDEFINED_LOAD_COMMAND = 14;

// PID_RUN_STATE_CONTROL: run states (KNX 03_05_01 4.24.2.3.1 Table 95) and run state events (4.24.2.3.2 Table 96)
static constexpr uint8_t RUN_STATE_TERMINATED = 3;
static constexpr uint8_t RUN_EVENT_RESTART = 1;
static constexpr uint8_t RUN_EVENT_STOP = 2;

// PID_LOAD_STATE_CONTROL: the load command is in the lower nibble of the first octet (LoadControl)
static constexpr uint8_t LOAD_CONTROL_Msk = 0x0F;
// PID_LOAD_STATE_CONTROL: the segment type of the Additional Load Controls is the second octet (KNX 03_05_02 3.31.3)
static constexpr int LOAD_CONTROL_SEGMENT_TYPE_INDEX = 1;
// PID_PROGMODE: bit 0 is the programming mode (KNX 03_05_01 4.3.5)
static constexpr uint8_t PROGMODE_Msk = 0x01;

// segment control record (AllocAbsTaskSeg): start address, PEI type, application ID / table ID and version
static constexpr int SEGMENT_CONTROL_RECORD_LENGTH = 8;
static constexpr int SEGMENT_CONTROL_PEI_TYPE = 2;
static constexpr int SEGMENT_CONTROL_APPLICATION_ID = 3; //!< MM MM TT TT VV, the format of PID_PROGRAM_VERSION
static constexpr uint32_t SEGMENT_CONTROL_APPLICATION_ID_LENGTH = 5;

/**
 * Sets the error code (PID_ERROR_CODE) of the interface object when its load state changes to Error. The device object
 * (index 0) and an index above the five tables have no place in the EEPROM and no error code.
 */
static void setObjectErrorCode(SYSTEMB* bcu, const int objectIdx, const uint8_t code)
{
    static_cast<UserEepromSYSTEMB*>(bcu->userEeprom)->setErrorCode(objectIdx - 1, code);
}

void PropertiesSYSTEMB::setWriteFailedErrorCode(const int objectIdx) const
{
    const auto tableIdx = static_cast<uint32_t>(objectIdx - 1);
    UserEepromSYSTEMB* const userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
    if ((tableIdx >= UserEepromSYSTEMB::MCB_COUNT) || (userEeprom->errorCode(tableIdx) != ERROR_CLASS_NO_FAULT))
    {
        // No error code, or the cause of the load event that set Error: neither a write failure while that event
        // cleans up nor a later error in Error replaces it. Deliberate deviation (interpretation): 03_05_01 4.2.28
        // speaks of the last error before the transition to Error, here the first one stays, because a write failure
        // while cleaning up would hide the actual cause.
        return;
    }
    // interpretation: writing the non-volatile memory failed (03_05_01 4.2.28, 03_07_02 20.011)
    setObjectErrorCode(bcu, objectIdx, ERROR_CLASS_GENERAL_DEVICE_FAULT);
}

LoadState PropertiesSYSTEMB::downloadWriteFailed() const
{
    bcu->userMemoryWriteFailed(); // in Loading: Error and PID_ERROR_CODE 1
    failHardInDebug();
    return LS_ERROR;
}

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
LoadState PropertiesSYSTEMB::handleAllocAbsDataSegment(const int objectIdx, const uint8_t* payLoad,
    [[maybe_unused]] const int len)
{
    /*
     *  from KNX Spec. 06 Profiles 4.2.9 RAM cleared
     *  RAM to be cleared by the Management Client during download of an application program:
     *
     *  0x00CE-0x00DF   BCU1, RAM
     *
     *  0x00BD-0x00DF   BCU2, Zero-Page-RAM
     *  0x0972-0x0989   BCU2, High RAM
     *
     *  0x0700-0x????   BIM112, RAM
     *
     *  //XXX sblib ignores this
     */

    // payLoad[0..1] : start address        (SSSS)
    // payLoad[2..3] : length (LLLL)        (EEEE-SSSS+1) --> EEEE = SSSS+LLLL-1 // KNX Spec not really clear about that
    // payLoad[4]    : access attributes    (bit 0-3 write access, bit 4-7 read access level)
    // payLoad[5]    : memory type          (bit 0-2,  1=zero page RAM, 2=RAM, 3=EEPROM, bit 3-7 reserved)
    // payLoad[6]    : memory attributes    (bit 0-6 reserved, bit 7=0: checksum control disabled
    // payLoad[7]    : reserved
    LoadState newLoadState = LS_ERROR;
    const unsigned int absDataSegmentStartAddress = makeWord(payLoad[0], payLoad[1]);
    const unsigned int absDataSegmentLength = makeWord(payLoad[2], payLoad[3]);
    const unsigned int absDataSegmentEndAddress = absDataSegmentStartAddress + absDataSegmentLength - 1;
    const auto memType = MemoryType(payLoad[5] & 0x07); // take only bits 0..2

    DB_PROPERTIES(
        serial.print("handleAllocAbsDataSegment only partly implemented! ");
        printObjectIdx(objectIdx);
        serial.print(" ");
        printData(payLoad, len);
        serial.println();
        serial.print("  --> start: 0x", absDataSegmentStartAddress, HEX, 4);
        serial.print(" length: 0x", absDataSegmentLength, HEX, 4);
        serial.print(" end: 0x", absDataSegmentEndAddress, HEX, 4);
        serial.print(" access: 0x", payLoad[4], HEX, 2);
        serial.print(" memtype: 0x", payLoad[5], HEX, 2);
        serial.print(" checksum: ", (payLoad[6] & 0x80) >> 7, DEC, 1);
        serial.println(" attrib: 0x", (payLoad[6]), HEX, 2);
    );

    bool memStartValid = false;
    bool memEndValid = false;

    // FIXME this check should be done in class BCU, and if its not available it should be allocated
    switch (memType)
    {
        // there is no real reason to differentiate between memory types,
        // important is, that we can reach it.
        case MT_ZERO_PAGE_RAM:
        case MT_RAM:
        case MT_EEPROM:
        {
            // check against user ram
            memStartValid = bcu->userRam->inRange(absDataSegmentStartAddress);
            memEndValid = bcu->userRam->inRange(absDataSegmentEndAddress);
            // check against user EEPROM
            memStartValid |= bcu->userEeprom->inRange(absDataSegmentStartAddress);
            memEndValid |= bcu->userEeprom->inRange(absDataSegmentEndAddress);
            // check against MemMapper
            MemMapper* bcuMemMapper = bcu->getMemMapper();
            memStartValid |= (bcuMemMapper != nullptr) && (bcuMemMapper->isMapped(absDataSegmentStartAddress));
            memEndValid |= (bcuMemMapper != nullptr) && (bcuMemMapper->isMapped(absDataSegmentEndAddress));

            newLoadState = LS_LOADING;
            break;
        }
        default:
        {
            newLoadState = LS_ERROR;
            break;
        }
    }

    if (!memStartValid)
    {
        DB_PROPERTIES(serial.println("  ------> invalid start: 0x", absDataSegmentStartAddress, HEX, 4); serial.println(););
        newLoadState = LS_ERROR;
    }
    if (!memEndValid)
    {
        DB_PROPERTIES(serial.println("  ------> invalid end: 0x", absDataSegmentEndAddress, HEX, 4); serial.println(););
        newLoadState = LS_ERROR;
    }
    DB_PROPERTIES(serial.println(););
    if (newLoadState == LS_ERROR)
    {
        // Interpretation: the spec assigns no error code to this case (03_05_01 4.2.28, 03_07_02 20.011). The load
        // command is known, but its parameters name memory the device does not have (or a memory type it does not
        // support), so code 3 (configuration fault). Not 14 (the command itself is defined), not 6 or 7 (they say that
        // memory is too small, not that the address is invalid), not 12 (general protection fault is a fault of the
        // device while it runs, here a load command names an address the device does not have).
        setObjectErrorCode(bcu, objectIdx, ERROR_CLASS_CONFIGURATION_FAULT);
    }
    return newLoadState;
}

/**
 * Additional Load Control: LoadEvent: AllocAbsTaskSeg (segment type 02h), the segment control record
 * See KNX Spec 03_05_02 3.31.1 (Load State Machine types and their events, p. 134) and 3.31.2 / 3.31.3 (format,
 * p. 136 and p. 140 of v02.01.02)
 *
 * The record is defined for the state machines of the address table, the association table, the application program
 * and the PEI program. The base class compares the object index with object types, SYSTEM B has fixed object indexes
 * instead (03_05_03 3.9.3.3):
 *  - 1 address table, 2 association table: the start address is the table reference. The table ID and its version
 *    have no property in these objects and are ignored.
 *  - 4 application program 1, 5 application program 2 (the PEI program of 03_05_02): the start address is the table
 *    reference, the PEI type is PID_PEI_TYPE and application ID and version (MM MM TT TT VV) are PID_PROGRAM_VERSION
 *    of the object. The fields of the device object (PID_MANUFACTURER_ID) are not touched.
 *  - 3 group object table and any other index: 03_05_02 3.31.1 defines no state machine with this event for it, so
 *    the result is Error with the code 14 (interpretation), like for a record that is too short.
 * The MCB is not changed. The record has no size, so the allocation size of the table is set to 0 and taken from
 * the MCB on the transition to Loaded, see adoptMcbSegmentSize(). All fields are written before the result is
 * checked; if a write fails, the load state is Error (KNX 03_05_01 4.23.2.3.2, see downloadWriteFailed()).
 *
 * @return LS_LOADING if the record is accepted and written, LS_ERROR if not
 */
LoadState PropertiesSYSTEMB::handleAllocAbsTaskSegment(const int objectIdx, const uint8_t* payLoad, const int len)
{
    // payLoad[0..1] : start address        (SSSS)
    // payLoad[2]    : PEI type
    // payLoad[3..7] : application ID / table ID and version (MM MM TT TT VV)
    const bool tableObject = (objectIdx == OBJECT_IDX_ADDRESS_TABLE) || (objectIdx == OBJECT_IDX_ASSOCIATION_TABLE);
    const bool applicationObject =
            (objectIdx == OBJECT_IDX_APPLICATION_PROGRAM1) || (objectIdx == OBJECT_IDX_APPLICATION_PROGRAM2);
    if ((len < SEGMENT_CONTROL_RECORD_LENGTH) || (!tableObject && !applicationObject))
    {
        DB_PROPERTIES(serial.print("handleAllocAbsTaskSegment rejected "); printObjectIdx(objectIdx);
                      serial.println(););
        // Interpretation: the record is not defined for this object (03_05_02 3.31.1), so the code is 14 (undefined
        // load command), like for an unknown segment type.
        setObjectErrorCode(bcu, objectIdx, ERROR_CLASS_UNDEFINED_LOAD_COMMAND);
        return LS_ERROR;
    }

    // all fields are written before the result is checked, a failed write leaves no half written record without Error
    UserEepromSYSTEMB* userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
    const uint32_t tableIdx = objectIdx - 1;
    const uint8_t* applicationId = payLoad + SEGMENT_CONTROL_APPLICATION_ID;
    bool written = userEeprom->setTableAddr(tableIdx, makeWord(payLoad[0], payLoad[1]));
    if (objectIdx == OBJECT_IDX_APPLICATION_PROGRAM1)
    {
        written = userEeprom->setAppPeiType(payLoad[SEGMENT_CONTROL_PEI_TYPE]) && written;
        written = userEeprom->write(userEeprom->startAddr() + UserEepromSYSTEMB::eibObjVerOffset, applicationId,
                                    SEGMENT_CONTROL_APPLICATION_ID_LENGTH) && written;
    }
    else if (objectIdx == OBJECT_IDX_APPLICATION_PROGRAM2)
    {
        written = userEeprom->setUInt8(userEeprom->startAddr() + UserEepromSYSTEMB::COMMS_SEG0_PEI_TYPE_OFFSET,
                                       payLoad[SEGMENT_CONTROL_PEI_TYPE]) && written;
        written = userEeprom->write(userEeprom->startAddr() + UserEepromSYSTEMB::commsSeg0VerOffset, applicationId,
                                    SEGMENT_CONTROL_APPLICATION_ID_LENGTH) && written;
    }
    // the size of an earlier allocation does not belong to the segment at the new start address
    written = userEeprom->setAllocationSize(tableIdx, 0) && written;

    if (!written)
    {
        return downloadWriteFailed();
    }
    return LS_LOADING;
}

/**
 * Sets the allocation of a table: table address, allocation size and the size of the MCB element 1, the MCB access
 * gets the lowest level for the tables 0 to 2. All fields are written, also if one of the writes fails.
 *
 * @return true if all fields are written, false if a write failed
 */
static bool setAllocation(UserEepromSYSTEMB* userEeprom, const uint32_t tableIdx, const uint16_t address,
                          const uint32_t size)
{
    bool written = userEeprom->setTableAddr(tableIdx, address);
    written = userEeprom->setAllocationSize(tableIdx, size) && written;
    written = userEeprom->setMcbSize(tableIdx, size) && written;
    written = userEeprom->setDefaultMcbAccess(tableIdx) && written;
    return written;
}

/**
 * Additional Load Control: LoadEvent: DataRelativeAllocation (segment type 0x0B), KNX 03_05_03 3.5.1.2
 *
 * The segment is allocated ascending in [UserEepromSYSTEMB::ALLOCATION_START, UserEepromSYSTEMB::ALLOCATION_END),
 * the first one at the start, the following ones behind the segments in use. A table with a segment is allocated
 * again at its base (03_05_03 3.5.1.2) if the new size fits up to the next segment or up to ALLOCATION_END; otherwise
 * the allocation fails, the segment is never moved. A table without a segment (never loaded or unloaded) gets the
 * lowest gap between the segments of the other tables that is large enough (see
 * UserEepromSYSTEMB::lowestFreeAddress()), so that the segment of a partial download returns to its base. If the
 * segment does not fit (in both cases error code 6), the table address, the
 * allocation size and the MCB size are set to 0 and the load state is Error. The mode 01h fills the new segment with
 * the fill byte.
 *
 * A size of 0 is an error: the load state is Error with the error code 8 "memory allocation command with size 0
 * received" (KNX 03_07_02 20.011 p. 55, set on the transition to Error, 03_05_01 4.2.28 p. 40). No memory is allocated,
 * so the table address is 0 ("In any other case the reference pointer shall be set to zero", 03_05_03 3.5.1.2 p. 39),
 * the allocation size and the MCB size are 0 as well.
 *
 * If a write of the allocation or of the fill byte fails, the load state is Error: an error during the load process
 * (KNX 03_05_01 4.23.2.3.2), see downloadWriteFailed(). The code 8 or 6 is set before, it stays.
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
LoadState PropertiesSYSTEMB::handleDataRelativeAllocation(const int objectIdx, const uint8_t* payLoad,
    [[maybe_unused]] const int len)
{
    // payLoad[0..3] : requested memory size
    // payLoad[4]    : mode (0x00)
    // payLoad[5]    : fill (0x00)
    // payLoad[6..7] : reserved
    DB_PROPERTIES(
        serial.print("handleDataRelativeAllocation ");
        printObjectIdx(objectIdx);
        serial.print(" ");
        printData(payLoad, len);
        serial.println();
        serial.print("  --> requested memory size: 0x", (payLoad[0] << 24) | (payLoad[1] << 16) | (payLoad[2] << 8) | payLoad[3], HEX, 8);
        serial.print(" mode: 0x", payLoad[4], HEX, 2);
        serial.println(" fill: 0x", payLoad[5], HEX, 2);
        serial.println();
    );

    const uint32_t reqMemSize = (static_cast<uint32_t>(payLoad[0]) << 24) | (static_cast<uint32_t>(payLoad[1]) << 16) |
                                (static_cast<uint32_t>(payLoad[2]) << 8) | payLoad[3];
    UserEepromSYSTEMB* userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);

    const uint32_t tableIdx = objectIdx - 1;
    if (tableIdx >= UserEepromSYSTEMB::MCB_COUNT)
    {
        // no error code: the object (e.g. the device object) has no PID_ERROR_CODE and no place in the EEPROM for it
        return LS_ERROR;
    }

    if (reqMemSize == 0)
    {
        // error code 8: memory allocation command with size 0 received (DPT_ErrorClass_System), KNX 03_07_02 20.011
        userEeprom->setErrorCode(tableIdx, ERROR_CLASS_MEMORY_ALLOCATION_SIZE_ZERO);
        // no memory is allocated, the table has no address
        if (!setAllocation(userEeprom, tableIdx, 0, 0))
        {
            return downloadWriteFailed();
        }
        return LS_ERROR;
    }

    uint32_t newAddress;
    bool fits;
    const uint32_t oldAddress = userEeprom->tableAddr(tableIdx);
    if ((oldAddress >= UserEepromSYSTEMB::ALLOCATION_START) && (oldAddress < UserEepromSYSTEMB::ALLOCATION_END))
    {
        // KNX 03_05_03 3.5.1.2: a segment that has a base is allocated again at the original base. The new size fits
        // up to the next segment of another table or up to ALLOCATION_END, otherwise the allocation fails and the base
        // is set to 0. The segment is not moved: the load procedures of the ETS for 07B0h unload the object before
        // they allocate it, so only a client that allocates again without an Unload gets here.
        newAddress = oldAddress;
        fits = (reqMemSize <= userEeprom->nextSegmentStart(oldAddress, tableIdx) - oldAddress);
    }
    else
    {
        // An Unload sets the table reference to 0 (03_05_03 3.5.1.2), the old base is not known any more. The partial
        // download unloads and allocates only the application program and the ETS requires the same base pointer
        // afterwards (03_05_03 3.9.3.6, remarks on differences (p. 81)). Interpretation: the lowest gap that is large
        // enough is the place the segment had, as long as the segments of the other tables did not move. Without
        // other segments or gaps the result is the end of the topmost segment, like before.
        newAddress = userEeprom->lowestFreeAddress(tableIdx, reqMemSize);
        fits = (newAddress <= UserEepromSYSTEMB::ALLOCATION_END) &&
               (reqMemSize <= UserEepromSYSTEMB::ALLOCATION_END - newAddress);
    }

    if (!fits)
    {
        // error code 6: insufficient non volatile memory (DPT_ErrorClass_System), see KNX 03_05_01 4.2.28
        userEeprom->setErrorCode(tableIdx, ERROR_CLASS_INSUFFICIENT_NON_VOLATILE_MEMORY);
        // no room left, the table is not allocated
        if (!setAllocation(userEeprom, tableIdx, 0, 0))
        {
            return downloadWriteFailed();
        }
        return LS_ERROR;
    }

    // the allocation size is the segment of the table, the MCB element 1 starts with it (the Management Client may
    // overwrite the element with the size of a subsegment in Loading)
    bool written = setAllocation(userEeprom, tableIdx, newAddress, reqMemSize);

    // Mode = 0x01 => fill allocated memory
    if (payLoad[4] > 0)
    {
        const uint8_t fillByte = payLoad[5];
        written = userEeprom->fill(newAddress, reqMemSize, fillByte) && written;
    }

    if (!written)
    {
        return downloadWriteFailed();
    }
    return LS_LOADING;
}

/**
 * Load State Machine of SYSTEM B, Realisation Type 1 (property based)
 * See KNX Spec 03_05_01 4.23.2.3.3 Table 94 "Load State Machine transition table" and 03_05_03 3.5 Table 4
 *
 * Next state by load event (rows) and current state (columns). The states Unloading and LoadCompleting are never
 * stored, a stored value above Error is treated like Error.
 *
 *                        Unloaded  Loaded   Loading  Error
 *  No Operation (00h)    Unloaded  Loaded   Loading  Error
 *  Start Loading (01h)   Loading   Loading  Loading  Error
 *  Load Completed (02h)  Unloaded  Loaded   Loaded   Error
 *  Additional (03h)      Unloaded  Error    Loading  Error    (Loading, if the segment is accepted)
 *  Unload (04h)          Unloaded  Unloaded Unloaded Unloaded
 *
 * A Data Relative Allocation (Additional, segment type 0Bh) in Loaded is ignored and the state stays Loaded (03_05_03
 * 3.5.1.2). Unknown load events (03_05_01 4.23.2.3.2) and too short data leave the state unchanged, the response holds
 * the unchanged state. Additional Load Controls in the state Loading return LS_LOADCOMPLETING, loadProperty()
 * evaluates the segment.
 *
 * @param objectIdx - interface object index
 * @param data - the Load Control data, data[0] is the load event
 * @param len - the length of data
 *
 * @return new LoadState of the interface object objectIdx
 */
LoadState PropertiesSYSTEMB::handleLoadStateMachine(const int objectIdx, const uint8_t* data, const int len)
{
    LoadState currentState = LS_ERROR;
    const uint8_t storedState = bcu->userEeprom->loadState(objectIdx);
    if (storedState <= LS_ERROR)
    {
        currentState = LoadState(storedState);
    }

    if (len < PID_LOAD_STATE_CONTROL_LENGTH)
    {
        return currentState;
    }

    LoadState newLoadState = currentState;
    const auto loadControl = LoadControl(data[0] & LOAD_CONTROL_Msk);
    switch (loadControl)
    {
        case LC_NO_OPERATION:
        {
            break;
        }
        case LC_START_LOADING:
        {
            if (currentState != LS_ERROR)
            {
                newLoadState = LS_LOADING;
            }
            break;
        }
        case LC_LOAD_COMPLETED:
        {
            if (currentState == LS_LOADING)
            {
                newLoadState = LS_LOADED;
            }
            break;
        }
        case LC_ADDITIONAL_LOAD_CONTROLS:
        {
            // KNX 03_05_03 3.5.1.2: an allocation occurs in Loading only, "In all other states the memory allocation
            // shall be ignored": state, table reference and error code stay. This rule of System B goes before the
            // transition to Error of Table 94.
            const bool allocation = (data[LOAD_CONTROL_SEGMENT_TYPE_INDEX] == ST_DATA_RELATIVE_ALLOCATION);
            if (currentState == LS_LOADING)
            {
                newLoadState = LS_LOADCOMPLETING; // internal value for loadProperty(), the segment is evaluated there
            }
            else if ((currentState == LS_LOADED) && !allocation)
            {
                newLoadState = LS_ERROR;
                // Interpretation: Table 94 lets the other Additional Load Controls in the state Loaded end in Error,
                // the spec names no code. The command is not defined in this state, so code 14 (undefined load command
                // received). Not 3: the data of the command are not the problem.
                setObjectErrorCode(bcu, objectIdx, ERROR_CLASS_UNDEFINED_LOAD_COMMAND);
            }
            break;
        }
        case LC_UNLOAD:
        {
            newLoadState = LS_UNLOADED;
            break;
        }
        default:
        {
            DB_PROPERTIES(printObjectIdx(objectIdx); serial.println(" unknown loadcontrol=0x", data[0], HEX, 2);
                          serial.println(););
            break;
        }
    }

    DB_PROPERTIES(serial.print("handleLoadStateMachine: "); printObjectIdx(objectIdx); serial.print(" ");
                  printLoadState(newLoadState); serial.println(); serial.flush(););
    return newLoadState;
}

// CRC16-CCITT of the MCB (KNX 03_05_01 4.2.27.1.2): start value of crc16(), the segment is read in chunks of this size
static constexpr uint16_t CRC16_START = 0x1D0F;
static constexpr uint32_t CRC16_CHUNK_SIZE = 16;

/** Continue the CRC16-CCITT @p crc over @p len octets at @p ptr */
static uint16_t crc16Update(uint16_t crc, const uint8_t* ptr, int len)
{
    while (--len >= 0)
    {
        crc = crc ^ (uint16_t)*ptr++ << 8;
        char i = 8;
        do
        {
            if (crc & 0x8000)
                crc = crc << 1 ^ 0x1021;
            else
                crc = crc << 1;
        }
        while (--i);
    }
    return crc;
}

uint16_t PropertiesSYSTEMB::crc16(const uint8_t* ptr, int len)
{
    return crc16Update(CRC16_START, ptr, len);
}

/**
 * Sets the allocation size of a table without one on the transition to Loaded: the size of the segment is the sum of
 * the sizes of all elements of its MCB.
 * Interpretation: the segment control record (AllocAbsTaskSeg) sets the start address of a segment, but the spec names
 * no size for it (03_05_02 3.31). The Management Client writes the sizes of the subsegments into the MCB in Loading
 * (03_05_01 4.2.27), so their sum is the segment. The allocation and the CRC use this size like an allocated one.
 */
static void adoptMcbSegmentSize(UserEepromSYSTEMB* userEeprom, const uint32_t tableIdx)
{
    if ((userEeprom->tableAddr(tableIdx) == 0) || (userEeprom->allocationSize(tableIdx) != 0))
    {
        return;
    }

    uint64_t size = 0;
    for (uint32_t element = 1; element <= UserEepromSYSTEMB::mcbElements(tableIdx); element++)
    {
        size += userEeprom->mcbSize(tableIdx, element);
    }
    userEeprom->setAllocationSize(tableIdx, static_cast<uint32_t>(std::min<uint64_t>(size, UINT32_MAX)));
}

/**
 * CRC16-CCITT of @p size octets from @p address, read through the Memory API in chunks.
 *
 * @return the CRC, 0 if the size is 0, the range is not in the user EEPROM or a read fails
 */
static uint16_t memoryCrc16(UserEepromSYSTEMB* userEeprom, const uint32_t address, const uint32_t size)
{
    if ((address == 0) || (size == 0) || !userEeprom->inRange(address, address + size - 1))
    {
        return 0;
    }

    uint16_t crc = CRC16_START;
    uint8_t chunk[CRC16_CHUNK_SIZE];
    for (uint32_t offset = 0; offset < size; offset += CRC16_CHUNK_SIZE)
    {
        const uint32_t count = std::min(CRC16_CHUNK_SIZE, size - offset);
        if (!userEeprom->read(address + offset, chunk, count))
        {
            return 0;
        }
        crc = crc16Update(crc, chunk, static_cast<int>(count));
    }
    return crc;
}

/**
 * Sets the CRC of every element of the MCB of a table on the transition to Loaded (KNX 03_05_01 4.2.27.1.2). The
 * elements divide the segment into subsegments and carry the checksum of their subsegment (4.18.6.2.5, 4.20.3.3.7).
 * Size, CRC control byte and access of the elements are not changed, the allocation wrote the size of the segment into
 * the element 1 and the Management Client may have overwritten it in Loading.
 * Interpretation: the spec names neither the start of a subsegment nor the CRC of an empty one. The subsegments follow
 * each other in the order of the elements from the table reference on. An element with the size 0 or a subsegment that
 * does not end within the allocated segment gets the CRC 0, like a segment outside of the user EEPROM before.
 */
static void setSubsegmentCrcs(UserEepromSYSTEMB* userEeprom, const uint32_t tableIdx)
{
    const uint32_t segmentAddr = userEeprom->tableAddr(tableIdx);
    const uint64_t segmentEnd = static_cast<uint64_t>(segmentAddr) + userEeprom->allocationSize(tableIdx);
    uint64_t subsegmentAddr = segmentAddr;
    for (uint32_t element = 1; element <= UserEepromSYSTEMB::mcbElements(tableIdx); element++)
    {
        const uint32_t size = userEeprom->mcbSize(tableIdx, element);
        uint16_t crc = 0;
        if ((subsegmentAddr <= segmentEnd) && (size <= segmentEnd - subsegmentAddr))
        {
            crc = memoryCrc16(userEeprom, static_cast<uint32_t>(subsegmentAddr), size);
        }
        userEeprom->setMcbCrc(tableIdx, crc, element);
        subsegmentAddr += size;
    }
}

int PropertiesSYSTEMB::loadProperty(const int objectIdx, const uint8_t* data, int len)
{
    // See KNX 3/5/2, 3.27 DM_LoadStateMachineWrite
    // See KNX 6/6 Profiles, p. 101 for load states
    // See BCU2 help System Architecture > Load Procedure

    // DMP_LoadStateMachineWrite_RCo_IO length of data must be 10  (ApciPropertyValueWrite) See KNX Spec. 3/5/2 3.28.3 p.115
    // DMP_LoadStateMachineWrite_RCo_Mem length of data must be 11 (APCI_MEMORY_WRITE_PDU) See KNX Spec. 3/5/2 3.28.2 p.109  (deprecated)
    if ((len > DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_LENGTH) || (len < DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_LENGTH))
    {
        DB_PROPERTIES(serial.print("loadProperty: "); printObjectIdx(objectIdx); serial.print(" invalid "); printData(data, len););
        return handleLoadStateMachine(objectIdx, data, 0); // the state stays unchanged
    }

    const LoadState newLoadState = handleLoadStateMachine(objectIdx, data, len);

    // When memory load is complete, calculate the crc 16 over the subsegments of the table and store it in the mcb
    if (newLoadState == LS_LOADED)
    {
        UserEepromSYSTEMB* userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
        adoptMcbSegmentSize(userEeprom, objectIdx - 1);
        setSubsegmentCrcs(userEeprom, objectIdx - 1);
        return newLoadState;
    }

    if (newLoadState == LS_UNLOADED)
    {
        // clear table reference address, allocation size and all MCB elements on unload, the segment is free again and
        // the sizes of old subsegments do not count for the next download
        UserEepromSYSTEMB* userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
        userEeprom->setTableAddr(objectIdx - 1, 0);
        userEeprom->setAllocationSize(objectIdx - 1, 0);
        userEeprom->clearMcb(objectIdx - 1);
        userEeprom->setDefaultMcbAccess(objectIdx - 1); // the lowest access level for the tables 0 to 2
        // the error code is set to 0 (no error) when the load state changes from Error to a different state, the
        // only way out of Error is Unload (KNX 03_05_01 4.2.28 and Table 94)
        userEeprom->setErrorCode(objectIdx - 1, ERROR_CLASS_NO_FAULT);
        if (objectIdx == OBJECT_IDX_APPLICATION_PROGRAM1)
        {
            // Unload takes a Terminated application to Halted, so it runs again when it is loaded (KNX 03_05_01
            // Table 97, Figure 65). Halted is read from the load state, see PropertyDef::valuePointer().
            bcu->userRam->runState() = RUN_STATE_RUNNING;
        }
        return newLoadState;
    }

    if (newLoadState != LS_LOADCOMPLETING)
    {
        return newLoadState;
    }

    //
    // from here newLoadState == LS_LOADCOMPLETING
    //
    // Additional Load Control: LoadEvent: segmentType
    //
    const int segmentType = data[1]; // this is in both versions of DMP_LoadStateMachineWrite_RCo always the 2.octet

    uint8_t payloadOffset;
    const bool apciPropertyValueWrite = (len == DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_LENGTH); // determine the realization type of DMP_LoadStateMachineWrite_RCo
    if (apciPropertyValueWrite)
        payloadOffset = DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET; // offset for RCo_IO mode, where the real data for Additional Load Controls starts
    else
        payloadOffset = DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_PAYLOAD_OFFSET; // offset for RCo_Mem mode, where the real data for Additional Load Controls starts


    const uint8_t* payload = data + payloadOffset; // "move" to start of payload data
    len -= payloadOffset;                       // reduce len by payloadOffset

    switch (segmentType)
    {
        case ST_ALLOC_ABS_DATA_SEG: // Allocate absolute code/data segment (LdCtrlAbsSegment)
            return handleAllocAbsDataSegment(objectIdx, payload, len);

        case ST_ALLOC_ABS_STACK_SEG: // ignored, Allocate absolute stack segment
            return handleAllocAbsStackSeg(objectIdx, payload, len);

        case ST_ALLOC_ABS_TASK_SEG: // Segment control record (LdCtrlTaskSegment)
            return handleAllocAbsTaskSegment(objectIdx, payload, len);

        case ST_TASK_PTR: // Task pointer (ignored)
            return handleTaskPtr(objectIdx, payload, len);

        case ST_RELATIVE_ALLOCATION: // relative allocation
            return handleRelativeAllocation(objectIdx, payload, len);

        case ST_DATA_RELATIVE_ALLOCATION: // data relative allocation (ignored)
            return handleDataRelativeAllocation(objectIdx, payload, len);

        default:
            DB_PROPERTIES(serial.println(" FATAL ERROR."););
            // Interpretation: the segment type is not defined, so code 14 (undefined load command received)
            setObjectErrorCode(bcu, objectIdx, ERROR_CLASS_UNDEFINED_LOAD_COMMAND);
            IF_DEBUG(fatalError());
            return LS_ERROR; // reply: Error
    }
    return LS_LOADING;
}

/**
 * Properties of the device object that are not stored in the format of the property
 * (KNX Spec 03_05_01 4.3.2 PID_ROUTING_COUNT, 4.3.3 PID_MAX_RETRY_COUNT, 4.3.5 PID_PROGMODE).
 */
static bool isConvertedDeviceProperty(const int objectIdx, const PropertyID propertyId)
{
    return (objectIdx == OT_DEVICE) && ((propertyId == PID_ROUTING_COUNT) || (propertyId == PID_MAX_RETRY_COUNT) ||
                                        (propertyId == PID_PROGMODE));
}

// PID_ROUTING_COUNT: routing counter in bit 4..6, the other bits are reserved (Table 14). A BCU holds the routing
// count in the same bits of 010Eh, so the stored byte is the property value with the reserved bits kept.
static constexpr uint8_t ROUTING_COUNT_MASK = 0x70;

// PID_MAX_RETRY_COUNT: busy_retry in bit 4..6 and nak_retry in bit 0..2, bit 3 and bit 7 are 0 (Format in 4.3.3).
// A BCU holds them at 010Fh in bit 7..5 and 2..0, so busy_retry is shifted by one bit.
static constexpr uint8_t MAX_RETRY_BUSY_MASK = 0x70;
static constexpr uint8_t MAX_RETRY_NAK_MASK = 0x07;
static constexpr uint8_t MAX_RETRY_STORED_MASK = 0xE7;

/** Get the value of a converted property of the device object in the format of the property */
static uint8_t convertedDeviceValue(BcuBase* bcu, const PropertyID propertyId, const uint8_t stored)
{
    uint8_t value = 0;
    switch (propertyId)
    {
        case PID_ROUTING_COUNT:
            value = stored & ROUTING_COUNT_MASK;
            break;

        case PID_MAX_RETRY_COUNT:
            value = ((stored >> 1) & MAX_RETRY_BUSY_MASK) | (stored & MAX_RETRY_NAK_MASK);
            break;

        case PID_PROGMODE: // bit 0 is the programming mode, the other bits are reserved and 0 (4.3.5)
            if (bcu->programmingMode())
            {
                value = 1;
            }
            break;

        default:
            break;
    }
    return value;
}

/**
 * Writing a property value to @p memory failed. The elements are checked before, so in the user EEPROM the memory
 * failed: like PropertiesBCU2::propertyValueWriteTelegram() every load state machine in Loading goes to Error with
 * PID_ERROR_CODE 1 (KNX 03_05_01 4.23.2.3.2, SYSTEMB::userMemoryWriteFailed()).
 *
 * @return false, the response has no elements (nr_of_elem 0, KNX 03_03_07 3.4.4.2)
 */
static bool propertyWriteFailed(SYSTEMB* bcu, const Memory* memory)
{
    if (memory == bcu->userEeprom)
    {
        bcu->userMemoryWriteFailed();
        failHardInDebug();
    }
    return false;
}

/**
 * Write a converted property of the device object, reserved bits of the value are ignored and the reserved bits of
 * the stored byte are kept.
 *
 * @return true if written, false if not (PID_PROGMODE without a programming pin, or the write failed, see
 *         propertyWriteFailed())
 */
static bool writeConvertedDeviceValue(SYSTEMB* bcu, const PropertyDef* def, const uint8_t value)
{
    uint8_t stored;
    if (!def->readValue(bcu, 0, &stored, 1))
    {
        return false;
    }
    switch (def->id)
    {
        case PID_ROUTING_COUNT:
            stored = (stored & ~ROUTING_COUNT_MASK) | (value & ROUTING_COUNT_MASK);
            break;

        case PID_MAX_RETRY_COUNT:
            stored = (stored & ~MAX_RETRY_STORED_MASK) | ((value & MAX_RETRY_BUSY_MASK) << 1) |
                     (value & MAX_RETRY_NAK_MASK);
            break;

        case PID_PROGMODE: // same as the programming button, setting the parity bit and the LED
            return bcu->setProgrammingMode((value & PROGMODE_Msk) != 0);

        default:
            return false;
    }

    Memory* memory = def->valueMemory(bcu);
    if (!memory->setUInt8(def->valueAddress(bcu), stored))
    {
        return propertyWriteFailed(bcu, memory);
    }
    return true;
}

// Access byte of the property description: read level in bit 7..4, write level in bit 3..0 (KNX Spec 03_04_01 4.3.2.2,
// Table 1: level 3 read access for runtime, level 3 for adjustable parameters, level 2 for the ETS). The levels of the
// device object follow KNX Spec 06 Profiles A.2.3, column 07B0h: read level 3 for all properties, write level 3 for
// the writable ones except PID_HARDWARE_TYPE (3/1). Read only properties (3/x) get the write level 0.
static constexpr uint8_t ACCESS_READ_LEVEL_3 = 0x30;
static constexpr uint8_t ACCESS_WRITE_LEVEL_3 = 0x03;
static constexpr uint8_t ACCESS_WRITE_LEVEL_1 = 0x01;
static constexpr uint8_t PD_TYPE_WRITE_ENABLE = 0x80; // bit 7 of the type octet of the property description
static constexpr uint8_t MAX_NR_OF_ELEM_HIGH_MASK = 0x0F; // max_nr_of_elem has 12 bit, octet 6 holds the upper 4
static constexpr int NR_OF_ELEM_SHIFT = 4; // nr_of_elem is the upper nibble of the octet in front of the start index
static constexpr uint32_t MAX_NR_OF_ELEM_LIMIT = 0xFFF; // max_nr_of_elem of PID_TABLE has 12 bit

// PID_TABLE of the association table object in format 1 (KNX 03_05_01 4.17.5.2.5, Table 82), layout see
// TABLE_LENGTH_FIELD_SIZE and ASSOCIATION_TABLE_ENTRY_SIZE. The maximum length of PID_TABLE is fixed in the device
// (KNX 03_05_01 4.17.5.2.5): the associations that fit into the whole range of the data relative allocation,
// independent of the segment allocated at the moment
static constexpr uint32_t ASSOCIATION_MAX_ELEMENTS =
    (UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START - TABLE_LENGTH_FIELD_SIZE) /
    ASSOCIATION_TABLE_ENTRY_SIZE;
static_assert(ASSOCIATION_MAX_ELEMENTS <= MAX_NR_OF_ELEM_LIMIT, "max_nr_of_elem of PID_TABLE has 12 bit");

/**
 * Write access level of a property of the interface objects 1 to 5 (KNX Spec 06 Profiles A.2.4 to A.2.8, column 07B0h).
 * The read level is 3 for all of them. The write level is that of "3/n" and "3/(n)", 0 stands for "3/x" (read only,
 * the property may be writable at the levels 0 or 1 only). An optional property "(3/n)" has the same level.
 * Page numbers of Vol 6 Profiles v02.01.01.
 */
struct PropertyAccessLevel
{
    uint8_t pid;
    uint8_t writeLevel;
};

// A.2.4 address table (p. 143), A.2.5 association table (p. 145), A.2.8 group object table (p. 149)
static constexpr PropertyAccessLevel ACCESS_TABLE_OBJECTS[] =
{
    {PID_OBJECT_TYPE, 0},         // 3/x
    {PID_LOAD_STATE_CONTROL, 3},  // 3/(3)
    {PID_TABLE_REFERENCE, 0},     // 3/x
    {PID_TABLE, 3},               // 3/(3) in A.2.5, read only here
    {PID_MCB_TABLE, 3},           // (3/3)
    {PID_ERROR_CODE, 0},          // (3/x)
};

// A.2.6 application program (p. 146), valid for the application programs 1 and 2 of SYSTEM B (note 67)
static constexpr PropertyAccessLevel ACCESS_APPLICATION_OBJECTS[] =
{
    {PID_OBJECT_TYPE, 0},         // 3/x
    {PID_LOAD_STATE_CONTROL, 3},  // 3/3
    {PID_RUN_STATE_CONTROL, 3},   // (3/3)
    {PID_TABLE_REFERENCE, 0},     // 3/x
    {PID_PROGRAM_VERSION, 3},     // 3/3
    {PID_PEI_TYPE, 3},            // 3/3
    {PID_MCB_TABLE, 3},           // (3/3)
    {PID_ERROR_CODE, 0},          // (3/x)
};

/**
 * Corrects access and type in the property description of the interface objects 1 to 5. The base class sends the
 * access byte F1h or 50h for all properties instead of the levels of Vol 6 Profiles A.2, and the type only as far as
 * it fits into PropertyDef::control. A property that is not in the table keeps the values of the base class. The write
 * enable flag is kept, a property that is not write enabled gets the write level 0.
 */
static void correctTableObjectDescription(const int objectIdx, uint8_t* sendBuffer)
{
    const int tpciIndex = telegramTpciIndex(sendBuffer);
    uint8_t& typeOctet = sendBuffer[tpciIndex + PROPERTY_TYPE_OFFSET];
    uint8_t& accessOctet = sendBuffer[tpciIndex + PROPERTY_ACCESS_OFFSET];
    const uint8_t propertyId = sendBuffer[tpciIndex + PROPERTY_ID_OFFSET];
    const bool writable = (typeOctet & PD_TYPE_WRITE_ENABLE) != 0;

    const PropertyAccessLevel* levels = ACCESS_TABLE_OBJECTS;
    size_t count = sizeof(ACCESS_TABLE_OBJECTS) / sizeof(ACCESS_TABLE_OBJECTS[0]);
    if (objectIdx >= OBJECT_IDX_APPLICATION_PROGRAM1)
    {
        levels = ACCESS_APPLICATION_OBJECTS;
        count = sizeof(ACCESS_APPLICATION_OBJECTS) / sizeof(ACCESS_APPLICATION_OBJECTS[0]);
    }

    for (size_t i = 0; i < count; i++)
    {
        if (levels[i].pid == propertyId)
        {
            accessOctet = ACCESS_READ_LEVEL_3;
            if (writable)
            {
                accessOctet |= levels[i].writeLevel;
            }
            break;
        }
    }

    if (propertyId == PID_ERROR_CODE) // 03_05_01 4.2.28, PDT_ENUM8 does not fit into PropertyDef::control
    {
        typeOctet = (typeOctet & PD_TYPE_WRITE_ENABLE) | PDT_ENUM8;
    }
}

int PropertiesSYSTEMB::propertyElements(const int objectIdx, const PropertyID propertyId) const
{
    if ((propertyId == PID_MCB_TABLE) && (objectIdx > OT_DEVICE))
    {
        return static_cast<int>(UserEepromSYSTEMB::mcbElements(objectIdx - 1));
    }

    if ((propertyId == PID_TABLE) && (objectIdx == OBJECT_IDX_ASSOCIATION_TABLE))
    {
        // also without an allocated segment, the management client reads it before the unload (KNX 03_05_01
        // 4.17.5.3.1) and 0 indicates a problem (KNX 03_03_07 3.4.3.1)
        return static_cast<int>(ASSOCIATION_MAX_ELEMENTS);
    }
    return 1;
}

uint32_t PropertiesSYSTEMB::allocatedAssociations() const
{
    const UserEepromSYSTEMB* const userEeprom = static_cast<UserEepromSYSTEMB*>(bcu->userEeprom);
    const uint32_t size = userEeprom->allocationSize(OBJECT_IDX_ASSOCIATION_TABLE - 1);
    if (size < TABLE_LENGTH_FIELD_SIZE)
    {
        return 0;
    }
    return (size - TABLE_LENGTH_FIELD_SIZE) / ASSOCIATION_TABLE_ENTRY_SIZE;
}

uint32_t PropertiesSYSTEMB::associationCount() const
{
    uint8_t length[TABLE_LENGTH_FIELD_SIZE];
    if ((bcu->userEeprom->loadState(OBJECT_IDX_ASSOCIATION_TABLE) != LS_LOADED) ||
        (static_cast<UserEepromSYSTEMB*>(bcu->userEeprom)->tableAddr(OBJECT_IDX_ASSOCIATION_TABLE - 1) == 0) ||
        !bcu->addrTables->readAssocTable(0, length, TABLE_LENGTH_FIELD_SIZE))
    {
        return 0;
    }

    // a length beyond the allocated segment does not let PID_TABLE read behind the segment
    return std::min(static_cast<uint32_t>(makeWord(length[0], length[1])), allocatedAssociations());
}

bool PropertiesSYSTEMB::associationTableReadTelegram(const int count, const int start, uint8_t* sendBuffer)
{
    const int tpciIndex = telegramTpciIndex(sendBuffer);
    const uint32_t associations = associationCount();
    if (start == 0)
    {
        // element 0 holds the current number of elements, the response has 1 element for any count > 0
        // (KNX 03_03_07 3.4.4.1)
        if (count > 1)
        {
            sendBuffer[tpciIndex + PROPERTY_NR_OF_ELEM_OFFSET] = 1 << NR_OF_ELEM_SHIFT; // nr_of_elem 1, start index 0
        }
        sendBuffer[tpciIndex + PROPERTY_VALUE_OFFSET] = HIGH_BYTE(associations);
        sendBuffer[tpciIndex + PROPERTY_VALUE_LOW_OFFSET] = lowByte(associations);
        telegramAddApduLength(sendBuffer, 2);
        return true;
    }

    const int len = count * static_cast<int>(ASSOCIATION_TABLE_ENTRY_SIZE);
    if ((count < 1) || (static_cast<uint32_t>(start + count - 1) > associations) || (len > PROPERTY_MAX_VALUE_LENGTH))
    {
        return false; // elements out of range or length error
    }

    const uint32_t offset = TABLE_LENGTH_FIELD_SIZE + (start - 1) * ASSOCIATION_TABLE_ENTRY_SIZE;
    if (!bcu->addrTables->readAssocTable(offset, sendBuffer + (tpciIndex + PROPERTY_VALUE_OFFSET), len))
    {
        return false;
    }
    telegramAddApduLength(sendBuffer, len);
    return true;
}

bool PropertiesSYSTEMB::readMcbElements(const int objectIdx, const int first, const int count, uint8_t* dst) const
{
    const uint32_t address = UserEepromSYSTEMB::mcbElementAddress(objectIdx - 1, first);
    if ((address == 0) || (count < 1) || (first + count - 1 > propertyElements(objectIdx, PID_MCB_TABLE)))
    {
        return false;
    }
    return bcu->userEeprom->read(address, dst, count * UserEepromSYSTEMB::MCB_ELEMENT_SIZE);
}

bool PropertiesSYSTEMB::propertyDescReadTelegram(const int objectIdx, const PropertyID propertyId, const int index,
                                                 uint8_t* sendBuffer)
{
    // the base class sends PDT_VERSION and PDT_BITSET8 as PDT_GENERIC_02 and PDT_GENERIC_01, because
    // PropertyDef::control has no room for them, and the access byte F1h/50h for all properties instead of the levels
    // of Vol 6 Profiles A.2
    const bool found = PropertiesMASK0701::propertyDescReadTelegram(objectIdx, propertyId, index, sendBuffer);
    if (!found)
    {
        return false;
    }

    if (objectIdx != OT_DEVICE)
    {
        if (static_cast<uint32_t>(objectIdx) <= UserEepromSYSTEMB::MCB_COUNT) // the interface objects 1 to 5
        {
            correctTableObjectDescription(objectIdx, sendBuffer);

            // max_nr_of_elem, the maximum length of PID_MCB_TABLE is read here (KNX 03_05_01 4.20.3.3.7)
            const int tpciIndex = telegramTpciIndex(sendBuffer);
            const int elements = propertyElements(objectIdx, PropertyID(sendBuffer[tpciIndex + PROPERTY_ID_OFFSET]));
            sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] =
                    HIGH_BYTE(elements) & MAX_NR_OF_ELEM_HIGH_MASK;
            sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET] = lowByte(elements);
        }
        return true;
    }

    const int tpciIndex = telegramTpciIndex(sendBuffer);
    uint8_t& typeOctet = sendBuffer[tpciIndex + PROPERTY_TYPE_OFFSET];
    uint8_t& accessOctet = sendBuffer[tpciIndex + PROPERTY_ACCESS_OFFSET];
    const bool writable = (typeOctet & PD_TYPE_WRITE_ENABLE) != 0;

    // the property id, propertyId is 0 if the property is selected by the index
    switch (sendBuffer[tpciIndex + PROPERTY_ID_OFFSET])
    {
        case PID_VERSION: // 03_05_01 4.2.25
            typeOctet = (typeOctet & PD_TYPE_WRITE_ENABLE) | PDT_VERSION;
            break;

        case PID_PROGMODE: // 03_05_01 4.3.5
            typeOctet = (typeOctet & PD_TYPE_WRITE_ENABLE) | PDT_BITSET8;
            break;

        default:
            break;
    }

    accessOctet = ACCESS_READ_LEVEL_3;
    if (writable)
    {
        if (sendBuffer[tpciIndex + PROPERTY_ID_OFFSET] == PID_HARDWARE_TYPE)
        {
            accessOctet |= ACCESS_WRITE_LEVEL_1;
        }
        else
        {
            accessOctet |= ACCESS_WRITE_LEVEL_3;
        }
    }
    return true;
}

/**
 * Copies @p len octets of the value of @p def from @p offset into the response at @p dst, read through
 * PropertyDef::readValue(): numbers reversed, byte arrays in the stored order (the order of the telegram).
 *
 * @return false if the value can't be read
 */
static bool copyValueToResponse(BcuBase* bcu, const PropertyDef* def, const PropertyDataType type, const int offset,
                                const int len, uint8_t* dst)
{
    uint8_t value[PROPERTY_MAX_VALUE_LENGTH];
    if (!def->readValue(bcu, offset, value, len))
    {
        return false;
    }

    if (type < PDT_CHAR_BLOCK)
    {
        reverseCopy(dst, value, len);
    }
    else
    {
        memcpy(dst, value, len);
    }
    return true;
}

/** Gets the value of a converted property of the device object (isConvertedDeviceProperty()) through the read API */
static bool readConvertedDeviceValue(BcuBase* bcu, const PropertyDef* def, uint8_t& value)
{
    uint8_t stored;
    if (!def->readValue(bcu, 0, &stored, 1))
    {
        return false;
    }
    value = convertedDeviceValue(bcu, PropertyID(def->id), stored);
    return true;
}

bool PropertiesSYSTEMB::propertyValueReadTelegram(const int objectIdx, const PropertyID propertyId, const int count, int start, uint8_t* sendBuffer)
{
    // DB_PROPERTIES(serial.print("propertyValueReadTelegram: "); printObjectIdx(objectIdx); serial.print(" "); printPropertyID(propertyId);serial.println(););
    const PropertyDef* def = propertyDef(objectIdx, propertyId);
    if (!def)
        return false; // not found

    if ((objectIdx == OBJECT_IDX_ASSOCIATION_TABLE) && (propertyId == PID_TABLE))
    {
        return associationTableReadTelegram(count, start, sendBuffer); // read from the table, not from the def
    }

    const auto type = (PropertyDataType)(def->control & PC_TYPE_MASK);

    const int numElements = propertyElements(objectIdx, propertyId);
    if (start == 0)
    {
        // element 0 holds the current number of elements, the response has 1 element for any count > 0
        // (KNX 03_03_07 3.4.4.1)
        if (count > 1)
        {
            // nr_of_elem 1, start index 0
            sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_NR_OF_ELEM_OFFSET] = 1 << NR_OF_ELEM_SHIFT;
        }
        sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET] = HIGH_BYTE(numElements);
        sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_LOW_OFFSET] = lowByte(numElements);
        telegramAddApduLength(sendBuffer, 2);
        return true;
    }

    if (start + count - 1 > numElements)
    {
        return false; // elements out of range
    }

    --start;
    const int size = def->size();
    int len = count * size;
    if (len > PROPERTY_MAX_VALUE_LENGTH)
        return false; // length error

    if (isConvertedDeviceProperty(objectIdx, propertyId))
    {
        if (!readConvertedDeviceValue(bcu, def, sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET]))
        {
            return false;
        }
    }
    else if (propertyId == PID_MCB_TABLE)
    {
        // the elements in the order of KNX 03_05_01 Table 12, through the Memory API
        if (!readMcbElements(objectIdx, start + 1, count,
                             sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET)))
        {
            return false;
        }
    }
    else if (type == PDT_UNSIGNED_LONG)
    {
        // the 4 byte value is backed by a 16 bit address in the EEPROM, the upper 16 bit are 0 (KNX 03_05_01 4.2.7)
        if ((start != 0) || (count != 1))
        {
            return false; // only one element
        }

        sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET] = 0;
        sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_LOW_OFFSET] = 0;
        // the 16 bit address is reversed like a number
        uint8_t* const addressOctets =
            sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET + sizeof(uint16_t));
        if (!copyValueToResponse(bcu, def, PDT_UNSIGNED_INT, 0, 2, addressOctets))
        {
            return false;
        }
    }
    else if (!copyValueToResponse(bcu, def, type, start * size, len,
                                  sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET)))
    {
        return false;
    }

    telegramAddApduLength(sendBuffer, len);

    return true;
}

/**
 * A_PropertyValue_Write of PID_RUN_STATE_CONTROL (@p def) of the application program 1: the run state event, see
 * PropertiesSYSTEMB::propertyValueWriteTelegram().
 *
 * @return false if the request is rejected: not exactly one element at the start index 1 or no data (standard error
 *         handling, KNX 03_05_01 4.24.2.4 and 03_03_07 3.4.4.2)
 */
static bool runStateWriteTelegram(SYSTEMB* bcu, const PropertyDef* def, const int count, const int start,
                                  uint8_t* sendBuffer)
{
    const int dataIndex = telegramTpciIndex(bcu->bus->telegram) + PROPERTY_VALUE_OFFSET;
    if ((count != 1) || (start != 1) || (bcu->bus->telegramLen - (dataIndex + 1) < 1))
    {
        return false;
    }

    const bool loaded = bcu->applicationLoaded();
    switch (bcu->bus->telegram[dataIndex])
    {
        case RUN_EVENT_RESTART:
            bcu->userRam->runState() = RUN_STATE_RUNNING;
            if (loaded)
            {
                bcu->scheduleRestart(RestartType::Basic);
            }
            break;

        case RUN_EVENT_STOP:
            if (loaded)
            {
                bcu->userRam->runState() = RUN_STATE_TERMINATED;
            }
            break;

        default: // No Operation, unknown events are ignored (4.24.2.3.3)
            break;
    }

    if (!copyValueToResponse(bcu, def, def->type(), 0, 1,
                             sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET)))
    {
        return false;
    }
    telegramAddApduLength(sendBuffer, 1);
    return true;
}

/**
 * A_PropertyValue_Write of a converted device object property (@p def) with the one octet value @p data[0]: the
 * response holds the value read back.
 *
 * @return false if there is not exactly one element, no programming pin, the programming mode can not be set or the
 *         write failed
 */
static bool convertedDeviceWriteTelegram(SYSTEMB* bcu, const PropertyDef* def, const int count, const uint8_t* data,
                                         uint8_t* sendBuffer)
{
    if (count != 1)
    {
        return false; // the properties hold one octet, there is no data to write for count 0
    }

    if (!writeConvertedDeviceValue(bcu, def, data[0]))
    {
        return false;
    }

    return readConvertedDeviceValue(bcu, def, sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET]);
}

/**
 * A_PropertyValue_Write of any other property (@p def): @p len octets from the offset @p offset of the value. The
 * response holds the value read back.
 *
 * @return false if the write or reading back failed
 */
static bool standardWriteTelegram(SYSTEMB* bcu, const PropertyDef* def, const int offset, const uint8_t* data,
                                  const int len, uint8_t* sendBuffer)
{
    const PropertyDataType type = def->type();

    // numbers are stored reversed, byte arrays in telegram order, like in propertyValueReadTelegram()
    uint8_t value[PROPERTY_MAX_VALUE_LENGTH];
    if (type < PDT_CHAR_BLOCK)
    {
        reverseCopy(value, data, len);
    }
    else
    {
        memcpy(value, data, len);
    }

    if (!def->writeValue(bcu, offset, value, len))
    {
        return propertyWriteFailed(bcu, def->valueMemory(bcu));
    }

    // the response holds the value read back (03_03_07 3.4.4.2)
    uint8_t* const response = sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET);
    return copyValueToResponse(bcu, def, type, offset, len, response);
}

bool PropertiesSYSTEMB::mcbWriteTelegram(const int objectIdx, const int count, const int first, const uint8_t* data,
                                         const int len, const int dataLen, uint8_t* sendBuffer)
{
    // KNX 03_05_01 4.2.27: writing the MCB has an effect in the load state Loading only. The data are exactly the
    // count elements of 8 octets (03_03_07 3.4.4.2), other lengths are rejected.
    if ((bcu->userEeprom->loadState(objectIdx) != LS_LOADING) || (count < 1) || (len != dataLen))
    {
        return false;
    }

    const uint32_t address = UserEepromSYSTEMB::mcbElementAddress(objectIdx - 1, first);
    if (!bcu->userEeprom->write(address, data, len))
    {
        return propertyWriteFailed(bcu, bcu->userEeprom);
    }

    // the response holds the value read back (03_03_07 3.4.4.2)
    return readMcbElements(objectIdx, first, count,
                           sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET));
}

bool PropertiesSYSTEMB::propertyValueWriteTelegram(const int objectIdx, const PropertyID propertyId, const int count, int start, uint8_t* sendBuffer)
{
    const PropertyDef* def = propertyDef(objectIdx, propertyId);
    if (!def)
        return false; // not found

    if (!(def->control & PC_WRITABLE))
    {
        DB_PROPERTIES(printObjectIdx(objectIdx); serial.println(" "); printPropertyID(propertyId); serial.println(" not writable!"););
        return false; // not writable
    }

    // PID_RUN_STATE_CONTROL is PDT_CONTROL too, its write is a run state event and not a load event
    if (propertyId == PID_RUN_STATE_CONTROL)
    {
        return runStateWriteTelegram(bcu, def, count, start, sendBuffer);
    }

    // A_PropertyValue_Write has the TPCI in octet 6 of a standard and in octet 7 of an extended frame
    const int dataIndex = telegramTpciIndex(bcu->bus->telegram) + PROPERTY_VALUE_OFFSET;
    const uint8_t* data = bcu->bus->telegram + dataIndex;
    const int dataLen = bcu->bus->telegramLen - (dataIndex + 1);

    if (def->type() == PDT_CONTROL)
    {
        // stored like DMP_LoadStateMachineWrite_RCo_Mem (MASK0701::processApciMemoryWritePDU), the response holds the
        // stored state, Error if the user memory can't be written
        const uint8_t state = bcu->storeLoadState(objectIdx, loadProperty(objectIdx, data, dataLen));
        sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET] = state;
        telegramAddApduLength(sendBuffer, 1);
        return true;
    }

    const int numElements = propertyElements(objectIdx, propertyId);
    if (start == 0)
    {
        return false; // writing element 0 would reset the number of elements, not supported
    }

    if (start + count - 1 > numElements)
    {
        return false; // elements out of range
    }

    --start;
    const int size = def->size();
    const int len = count * size;
    if ((len > PROPERTY_MAX_VALUE_LENGTH) || (len > dataLen))
    {
        return false; // data does not fit into the telegram
    }

    DB_PROPERTIES(serial.print("propertyValueWriteTelegram: "); printObjectIdx(objectIdx); serial.print(" ");
                  printPropertyID(propertyId); serial.println(););
    bool written;
    if (isConvertedDeviceProperty(objectIdx, propertyId))
    {
        written = convertedDeviceWriteTelegram(bcu, def, count, data, sendBuffer);
    }
    else if (propertyId == PID_MCB_TABLE)
    {
        written = mcbWriteTelegram(objectIdx, count, start + 1, data, len, dataLen, sendBuffer);
    }
    else
    {
        written = standardWriteTelegram(bcu, def, start * size, data, len, sendBuffer);
    }

    if (!written)
    {
        return false;
    }

    if (def->isEepromPointer())
    {
        bcu->userEeprom->modified(true);
    }

    telegramAddApduLength(sendBuffer, len);
    return true;
}
