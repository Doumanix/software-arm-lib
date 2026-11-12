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
