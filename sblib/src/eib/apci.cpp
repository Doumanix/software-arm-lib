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
#include <sblib/eib/knx_npdu.h>
#include <sblib/utils.h>

ApciCommand apciCommand(unsigned char* telegram)
{
    auto apci = (unsigned short)(((telegram[telegramTpciIndex(telegram)] & 0x03) << 8) |
                                 telegram[telegramTpciIndex(telegram) + 1]);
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
    telegram[telegramTpciIndex(telegram)] = HIGH_BYTE(newApciCommand);
    telegram[telegramTpciIndex(telegram) + 1] = lowByte(newApciCommand);
    // The additional data are the 6 lower bits of the second APCI octet, the bits 7 and 6 belong to the APCI
    // (KNX 03_03_07: A_GroupValue_Response Figure 5 p. 14, A_GroupValue_Write Figure 7 p. 16,
    // A_ADC_Response Figure 73 p. 107, A_Memory_Response Figure 75 p. 109).
    telegram[telegramTpciIndex(telegram) + 1] |= additionalData & 0x3f;
}

/** @}*/
