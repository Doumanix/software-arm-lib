/******************************************************************************
 * @addtogroup SBLIB Selfbus library
 * @defgroup
 * @brief
 * @details
 *          
 * @{
 *
 * @file   apci.cpp
 * @author Darthyson <darth@maptrack.de> Copyright (c) 2021
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/
#include <sblib/bits.h>
#include <sblib/eib/apci.h>
#include "sblib/eib/knx_lpdu.h"
#include <sblib/utils.h>

ApciCommand apciCommand(unsigned char* telegram)
{
    const uint16_t apci = apciValue(telegram);
    unsigned short shortCommand = apci & APCI_GROUP_MASK;
    switch (shortCommand)
    {
        case APCI_ADC_READ_PDU:
        case APCI_MEMORY_READ_PDU:
        case APCI_MEMORY_WRITE_PDU:
        case APCI_DEVICEDESCRIPTOR_READ_PDU:
            return ((ApciCommand)shortCommand);

        default:
            return ((ApciCommand)apci);
    }
}

void setApciCommand(unsigned char* telegram, const ApciCommand newApciCommand, const uint8_t additionalData)
{
    const uint8_t tpciOctet = tpciIndex(telegram);
    const uint32_t highOctet = apduOctetIndex(tpciOctet, APCI_HIGH_BYTE);
    const uint32_t lowOctet = apduOctetIndex(tpciOctet, APCI_LOW_BYTE);
    telegram[highOctet] = HIGH_BYTE(newApciCommand);
    telegram[lowOctet] = lowByte(newApciCommand);
    telegram[lowOctet] |= additionalData;
}

/** @}*/
