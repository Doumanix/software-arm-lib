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
 * @file   management_link.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_MANAGEMENT_LINK_H_
#define SBLIB_EIB_SYSTEMB_MANAGEMENT_LINK_H_

#include "sblib/eib/knx_lpdu.h"
#include <cstdint>

/**
 * @brief One way over which the management of a System B device is reached: the TP line, or a tunnel of an
 *        interface. The device implements one link for each way.
 * @details The frames are TP frames (LPDU, KNX 03_02_02 v01.03.03 2.2.4 and 2.2.5) from the control field on, without
 *          the checksum; a device on another medium converts them. The link knows nothing of the transport layer, it
 *          only sends a frame and releases a received one.
 */
class ManagementLink
{
public:
    ManagementLink() = default;
    ManagementLink(const ManagementLink&) = delete;
    ManagementLink& operator=(const ManagementLink&) = delete;

    /**
     * @brief Sends the frame @p lpdu over this way.
     * @param lpdu    the frame from the control field on, without the checksum
     * @param length  octets of the frame
     * @return true if the way took the frame (on the TP line: acknowledged by the link layer), false if it is lost
     */
    virtual bool send(const uint8_t* lpdu, TelegramLength length) = 0;

    /// The frame received over this way is processed, the way may reuse its buffer
    virtual void discardReceived() = 0;

protected:
    ~ManagementLink() = default;
};

#endif /* SBLIB_EIB_SYSTEMB_MANAGEMENT_LINK_H_ */
/** @}*/
