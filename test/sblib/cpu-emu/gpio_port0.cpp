/**
 * Host emulation of the GPIO port 0 registers DATA and DIR, see gpio_port0.h
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "gpio_port0.h"

namespace
{
    GpioPort0Lines* installedLines = nullptr;

    GpioPort0Registers port0{{}, {}, _LPC_GPIO0.MASKED_ACCESS};

    void writeDirection(const uint32_t value)
    {
        _LPC_GPIO0.DIR = value;
        if (installedLines != nullptr)
        {
            installedLines->directionWritten(value);
        }
    }
} // namespace

void setGpioPort0Lines(GpioPort0Lines* lines)
{
    installedLines = lines;
}

GpioPort0Data::operator uint32_t() const
{
    uint32_t value = _LPC_GPIO0.DATA;
    if (installedLines != nullptr)
    {
        const uint32_t mask = installedLines->lineMask();
        value = (value & ~mask) | (installedLines->lineLevels() & mask);
    }
    return value;
}

GpioPort0Data& GpioPort0Data::operator=(const uint32_t value)
{
    _LPC_GPIO0.DATA = value;
    return *this;
}

GpioPort0Data& GpioPort0Data::operator|=(const uint32_t value)
{
    _LPC_GPIO0.DATA |= value;
    return *this;
}

GpioPort0Data& GpioPort0Data::operator&=(const uint32_t value)
{
    _LPC_GPIO0.DATA &= value;
    return *this;
}

GpioPort0Direction::operator uint32_t() const
{
    return _LPC_GPIO0.DIR;
}

GpioPort0Direction& GpioPort0Direction::operator=(const uint32_t value)
{
    writeDirection(value);
    return *this;
}

GpioPort0Direction& GpioPort0Direction::operator|=(const uint32_t value)
{
    writeDirection(_LPC_GPIO0.DIR | value);
    return *this;
}

GpioPort0Direction& GpioPort0Direction::operator&=(const uint32_t value)
{
    writeDirection(_LPC_GPIO0.DIR & value);
    return *this;
}

GpioPort0Registers* GpioPort0Pointer::operator->() const
{
    return &port0;
}
