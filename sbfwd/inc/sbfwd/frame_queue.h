/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   frame_queue.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_FRAME_QUEUE_H_
#define SBFWD_FRAME_QUEUE_H_

#include "sblib/eib/bcu_const.h"
#include <cstdint>

/** One place of a @ref FrameQueue: a frame without the check octet */
struct QueuedFrame
{
    uint8_t octets[TelegramBufferSize] = {}; //!< The LPDU without the check octet
    uint16_t length = 0;                     //!< Number of octets
};

/**
 * @brief The frames that wait for one port of a coupler, first in first out.
 *
 * @details The places belong to the caller, their number is the size of the array given to the constructor. Only the
 *          main loop changes the queue; @ref full may be asked in the bus interrupt.
 */
class FrameQueue
{
public:
    /**
     * @brief A queue in the places @p places.
     * @param places - The places; they must live as long as the queue. 1 to 255 places.
     */
    template<uint8_t PlaceCount>
    explicit FrameQueue(QueuedFrame (&places)[PlaceCount]) :
        FrameQueue(places, PlaceCount)
    {
        static_assert(PlaceCount >= 1, "a frame queue needs a place");
    }

    FrameQueue(const FrameQueue&) = delete;
    FrameQueue& operator=(const FrameQueue&) = delete;

    /**
     * @brief Whether every place holds a frame. Only reads, callable in the bus interrupt.
     * @return True if @ref push would refuse a frame.
     */
    [[nodiscard]] bool full() const;

    /**
     * @brief Whether no frame waits.
     * @return True if the queue is empty.
     */
    [[nodiscard]] bool empty() const;

    /**
     * @brief Copy a frame behind the last one.
     * @param frame  - The LPDU without the check octet.
     * @param length - Number of octets in frame.
     * @return The copy in the queue, to change it for the other side; nullptr if the queue is full or the frame
     *         does not fit a place (nothing is changed).
     */
    [[nodiscard]] uint8_t* push(const uint8_t* frame, uint16_t length);

    /**
     * @brief The oldest frame.
     * @pre The queue is not empty.
     * @return The frame.
     */
    [[nodiscard]] const QueuedFrame& front() const;

    /** @brief Remove the oldest frame, without effect on an empty queue. */
    void pop();

private:
    /** The queue in @p placeCount places from @p places */
    FrameQueue(QueuedFrame* places, uint8_t placeCount);

    QueuedFrame* places;        //!< The places, a ring
    uint8_t placeCount;         //!< Number of places
    uint8_t head = 0;           //!< Place of the oldest frame
    volatile uint8_t count = 0; //!< Number of frames, read by the bus interrupt
};

#endif /* SBFWD_FRAME_QUEUE_H_ */
/** @}*/
