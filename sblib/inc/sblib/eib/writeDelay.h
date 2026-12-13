/*
 *  writeDelay.h - Delay of a write after the last change of a memory.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_KNX_WRITE_DELAY_H_
#define SBLIB_KNX_WRITE_DELAY_H_

#include <stdint.h>
#include <sblib/timer.h>

/**
 * Delay after the last change of a memory before it is written, e.g. the user EEPROM to the flash: a series of
 * changes is written once.
 *
 * @details The deadline is compared without sign, so the wrap around of millis() works. A deadline that passed more
 *          than 2^31 ms (24.8 days) ago is reported as not elapsed for another 24.8 days.
 */
class WriteDelay
{
public:
    static constexpr uint32_t DELAY_MS = 50; //!< delay after the last change

    /** Starts the delay, again with every change. */
    void start() { deadline = millis() + DELAY_MS; }

    /** @return true if more than @ref DELAY_MS passed since the last @ref start */
    [[nodiscard]] bool elapsed() const
    {
        const uint32_t timeSinceDeadline = millis() - deadline;
        return (timeSinceDeadline != 0) && (timeSinceDeadline < 0x80000000u);
    }

private:
    uint32_t deadline = 0; //!< millis() after which the delay is elapsed
};

#endif /* SBLIB_KNX_WRITE_DELAY_H_ */
