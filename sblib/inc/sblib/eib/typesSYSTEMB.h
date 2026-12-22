/*
 *  types.h - EIB data types
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_TYPES_SYSTEMB_H_
#define SBLIB_KNX_TYPES_SYSTEMB_H_

#include <sblib/eib/types.h>
#include <cstdint>

// Fixed interface object indexes of SYSTEM B (KNX 03_05_03 3.9.3.3). The index of the table in UserEepromSYSTEMB
// (MCB, table address, error code) is one less.
constexpr int OBJECT_IDX_ADDRESS_TABLE = 1;
constexpr int OBJECT_IDX_ASSOCIATION_TABLE = 2;
constexpr int OBJECT_IDX_GROUP_OBJECT_TABLE = 3;
constexpr int OBJECT_IDX_APPLICATION_PROGRAM1 = 4;
constexpr int OBJECT_IDX_APPLICATION_PROGRAM2 = 5;

// Run State "running" of PID_RUN_STATE_CONTROL (KNX 03_05_01 4.24.2.3 Table 95)
constexpr uint8_t RUN_STATE_RUNNING = 1;

// Layout of the address table (GrAT, KNX 03_05_01 4.16.1) and the association table (GrOAT, 4.17.1, format 1 in
// 4.17.5.2.5 Table 82) of SYSTEM B: a length field with the number of entries (2 octets, big endian), then the
// entries. An entry of the address table is a group address, an entry of the association table the TSAP and the
// ASAP with 2 octets each.
constexpr uint32_t TABLE_LENGTH_FIELD_SIZE = 2;
constexpr uint32_t ADDRESS_TABLE_ENTRY_SIZE = 2;
constexpr uint32_t ASSOCIATION_TABLE_ENTRY_SIZE = 4;
// The group object table of SYSTEM B (GrOT, KNX 03_05_01 4.18.6.2.4.1.1, format 1 in Table 86) has the same length
// field, an entry is the group object descriptor of 2 octets (Table 87).
constexpr uint32_t GROUP_OBJECT_TABLE_ENTRY_SIZE = 2;
// The address table of SYSTEM B has no entry for the individual address (03_05_01 4.16.8.2.4).
constexpr uint8_t ADDRESS_TABLE_OWN_ADDRESS_ENTRIES = 0;

/**
 * A communication object configuration.
 */
struct ComConfigSYSTEMB
{
    ComConfig baseConfig;
};

/**
 * Flags in the upper octet of the group object descriptor of SYSTEMB, this is ComConfig::config.
 * The bits 15, 14 and 12 to 8 of the descriptor are coded like the ComConfigFlag of the other masks,
 * bit 13 is different: BCU1 and BCU2 use the value 0x20 as COMCONF_VALUE_TYPE, do not use it for SYSTEMB.
 */
enum ComConfigFlagSYSTEMB
{
    /**
     * Value Read on initialisation, bit 13 of the descriptor (bit 5 of the upper octet), 1 = enabled.
     * Spec: 03_05_01 Resources 4.18.6.2.4.1.1 Table 87 (p. 271) and 4.18.6.2.4.1.3 (p. 271): after a reset of the
     * application the RAM flags of the group object are set and an A_GroupValue_Read is issued to update its value.
     * The bit position is confirmed by 4.8 PID_GO_DIAGNOSTICS Figure 23 (p. 126).
     */
    COMCONF_SYSTEMB_VALUE_READ_INIT = 0x20
};

#endif /* SBLIB_KNX_TYPES_SYSTEMB_H_ */
