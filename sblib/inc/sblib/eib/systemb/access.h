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
 * @file   access.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_ACCESS_H_
#define SBLIB_EIB_SYSTEMB_ACCESS_H_

#include <cstdint>

/**
 * @brief Return Codes (KNX 03_03_07 v02.01.01 3.4.5.5), the ones that the extended property, memory and function
 *        services answer with.
 * @details The codes 00h to 5Fh are positive, E0h to FFh negative; the spec proposes no specific ones for the services
 *          of the core (A0h to DFh).
 */
enum class SystemBReturnCode : uint8_t
{
    Success = 0x00,                    //!< E_SUCCESS
    MemoryError = 0xF1,                //!< E_MEMORY_ERROR, memory cannot be accessed or only with faults
    CommandInvalid = 0xF2,             //!< E_COMMAND_INVALID, the command is not supported by this server
    LengthExceedsMaxApduLength = 0xF4, //!< E_LENGTH_EXCEEDS_MAX_APDU_LENGTH, the data do not fit into a frame
    DataOverflow = 0xF5,               //!< E_DATA_OVERFLOW, data beyond what is reserved for the resource
    DataMin = 0xF6,                    //!< E_DATA_MIN, write value too low
    DataMax = 0xF7,                    //!< E_DATA_MAX, write value too high
    DataVoid = 0xF8,                   //!< E_DATA_VOID, the data is not valid for this receiver
    TemporarilyNotAvailable = 0xF9,    //!< E_TEMPORARILY_NOT_AVAILABLE
    AccessWriteOnly = 0xFA,            //!< E_ACCESS_WRITE_ONLY, a read of a write only resource
    AccessReadOnly = 0xFB,             //!< E_ACCESS_READ_ONLY, a write to a read only resource
    AccessDenied = 0xFC,               //!< E_ACCESS_DENIED, for authorisation reasons
    AddressVoid = 0xFD,                //!< E_ADDRESS_VOID, the object or property is not there or the index is void
    DataTypeConflict = 0xFE,           //!< E_DATA_TYPE_CONFLICT, a write with a wrong data length
    Error = 0xFF                       //!< E_ERROR, failed without a closer indication
};

/// What a request of the extended property services does with the elements of a property
enum class SystemBPropertyAccess : uint8_t
{
    Read,
    Write
};

/// What a request of the extended function property services asks of a function property
enum class SystemBFunctionAccess : uint8_t
{
    Command,  //!< A_FunctionPropertyExtCommand: calls the function with the input data
    StateRead //!< A_FunctionPropertyExtState_Read: reads the state of the function
};

/// The direction of a request of the extended memory services, see @ref SystemBHost::memoryAccess
enum class SystemBMemoryAccess : uint8_t
{
    Read,
    Write
};

#endif /* SBLIB_EIB_SYSTEMB_ACCESS_H_ */
/** @}*/
