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

    // A write of DATA reaches all pins
    constexpr uint32_t AllPins = UINT32_MAX;

    GpioPort0Registers port0{};

    void writeDirection(const uint32_t value)
    {
        _LPC_GPIO0.DIR = value;
        if (installedLines != nullptr)
        {
            installedLines->directionWritten(value);
        }
    }

    void writeData(const uint32_t value)
    {
        _LPC_GPIO0.DATA = value;
        if (installedLines != nullptr)
        {
            installedLines->dataWritten(AllPins, value);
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
    writeData(value);
    return *this;
}

GpioPort0Data& GpioPort0Data::operator|=(const uint32_t value)
{
    writeData(*this | value);
    return *this;
}

GpioPort0Data& GpioPort0Data::operator&=(const uint32_t value)
{
    writeData(*this & value);
    return *this;
}

GpioPort0MaskedData::GpioPort0MaskedData(const uint32_t pins) :
    mask(pins)
{
}

GpioPort0MaskedData::operator uint32_t() const
{
    if (installedLines == nullptr)
    {
        return _LPC_GPIO0.MASKED_ACCESS[mask];
    }
    return port0.DATA & mask;
}

GpioPort0MaskedData& GpioPort0MaskedData::operator=(const uint32_t value)
{
    _LPC_GPIO0.MASKED_ACCESS[mask] = value;
    if (installedLines != nullptr)
    {
        installedLines->dataWritten(mask, value);
    }
    return *this;
}

GpioPort0MaskedData GpioPort0MaskedAccess::operator[](const uint32_t mask) const
{
    return GpioPort0MaskedData(mask);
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
