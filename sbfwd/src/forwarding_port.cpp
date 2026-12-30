/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   forwarding_port.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/forwarding_port.h"

ForwardingPort::ForwardingPort(const PortSide portSide) :
    portSide(portSide)
{}

PortSide ForwardingPort::side() const
{
    return portSide;
}

/** @}*/
