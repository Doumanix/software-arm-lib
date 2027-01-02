/*
 * Values of the interface objects of SYSTEM B that the tests of the System B core and the protocol tests of SYSTEM B
 * send and expect: load states, load events, error codes, Return Codes and access octets.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_SYSTEMB_TEST_CONSTANTS_H_
#define TEST_LIB_TEST_CASES_SYSTEMB_TEST_CONSTANTS_H_

#include <cstdint>

// load states of the interface objects 1 to 5 (KNX 03_05_01 4.23.2.3.1 Table 92)
constexpr uint8_t LOAD_STATE_UNLOADED = 0x00;
constexpr uint8_t LOAD_STATE_LOADED = 0x01;
constexpr uint8_t LOAD_STATE_LOADING = 0x02;
constexpr uint8_t LOAD_STATE_ERROR = 0x03;

// load events, the first octet of PID_LOAD_STATE_CONTROL (KNX 03_05_01 4.23.2.3.2 Table 93)
constexpr uint8_t LOAD_EVENT_START = 0x01;
constexpr uint8_t LOAD_EVENT_COMPLETED = 0x02;
constexpr uint8_t LOAD_EVENT_ADDITIONAL = 0x03; //!< Additional Load Controls
constexpr uint8_t LOAD_EVENT_UNLOAD = 0x04;

// Return Codes of the extended services (KNX 03_03_07 v02.01.01 3.4.5.5)
constexpr uint8_t RETURN_CODE_SUCCESS = 0x00;          //!< E_SUCCESS
constexpr uint8_t RETURN_CODE_MEMORY_ERROR = 0xF1;     //!< E_MEMORY_ERROR
constexpr uint8_t RETURN_CODE_COMMAND_INVALID = 0xF2;  //!< E_COMMAND_INVALID
constexpr uint8_t RETURN_CODE_LENGTH_EXCEEDS = 0xF4;   //!< E_LENGTH_EXCEEDS_MAX_APDU_LENGTH
constexpr uint8_t RETURN_CODE_DATA_MIN = 0xF6;         //!< E_DATA_MIN
constexpr uint8_t RETURN_CODE_DATA_VOID = 0xF8;        //!< E_DATA_VOID
constexpr uint8_t RETURN_CODE_WRITE_ONLY = 0xFA;       //!< E_ACCESS_WRITE_ONLY
constexpr uint8_t RETURN_CODE_READ_ONLY = 0xFB;        //!< E_ACCESS_READ_ONLY
constexpr uint8_t RETURN_CODE_ACCESS_DENIED = 0xFC;    //!< E_ACCESS_DENIED
constexpr uint8_t RETURN_CODE_VOID = 0xFD;             //!< E_ADDRESS_VOID
constexpr uint8_t RETURN_CODE_ERROR = 0xFF;            //!< E_ERROR

// the data of a write to a PDT_CONTROL property, a load event (KNX 03_05_01 v01.10.01 4.2.5), and the run event Restart
// of PID_RUN_STATE_CONTROL (4.24.2.3.2 Table 96)
constexpr uint8_t CONTROL_EVENT_SIZE = 10;
constexpr uint8_t RUN_EVENT_RESTART = 1;

// PID_ERROR_CODE (KNX 03_05_01 4.2.28) and its values (DPT_ErrorClass_System, 03_07_02 20.011)
constexpr uint8_t PID_ERROR_CODE_TEST = 0x1C;
constexpr uint8_t ERROR_CODE_NO_FAULT = 0x00;
constexpr uint8_t ERROR_CODE_GENERAL_DEVICE_FAULT = 0x01;
constexpr uint8_t ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY = 0x06;
constexpr uint8_t ERROR_CODE_ALLOCATION_SIZE_ZERO = 0x08;
constexpr uint8_t ERROR_CODE_UNDEFINED_LOAD_COMMAND = 0x0E;

// access octet of a property description: read level in the high nibble, write level in the low nibble (KNX 03_03_07
// v02.01.01 3.4.3.1 p. 56); read only 3/x, writable 3/3 and 3/1 (06 Profiles v02.01.01 A.1.2.1 Table 3)
constexpr uint8_t ACCESS_RO = 0x30;
constexpr uint8_t ACCESS_RW = 0x33;
constexpr uint8_t ACCESS_RW_LEVEL_1 = 0x31;
constexpr uint8_t WRITE_ENABLE = 0x80; //!< bit 7 of the type octet of the description (03_03_07 v02.01.01 3.4.3.1)

#endif /* TEST_LIB_TEST_CASES_SYSTEMB_TEST_CONSTANTS_H_ */
