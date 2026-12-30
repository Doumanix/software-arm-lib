/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   frame_queue.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/frame_queue.h"
#include "sblib/ram_function.h"
#include <cstring>

FrameQueue::FrameQueue(QueuedFrame* places, const uint8_t placeCount) :
    places(places),
    placeCount(placeCount)
{}

SBLIB_RAM_FUNCTION bool FrameQueue::full() const
{
    return count >= placeCount;
}

bool FrameQueue::empty() const
{
    return count == 0;
}

uint8_t* FrameQueue::push(const uint8_t* frame, const uint16_t length)
{
    if (full() || (length > sizeof(QueuedFrame::octets)))
    {
        return nullptr;
    }
    uint16_t place = head + count;
    if (place >= placeCount)
    {
        place -= placeCount;
    }
    QueuedFrame& queued = places[place];
    memcpy(queued.octets, frame, length);
    queued.length = length;
    // the frame is complete before the bus interrupt sees the new count
    count = static_cast<uint8_t>(count + 1);
    return queued.octets;
}

const QueuedFrame& FrameQueue::front() const
{
    return places[head];
}

void FrameQueue::pop()
{
    if (empty())
    {
        return;
    }
    head = static_cast<uint8_t>(head + 1);
    if (head >= placeCount)
    {
        head = 0;
    }
    count = static_cast<uint8_t>(count - 1);
}

/** @}*/
