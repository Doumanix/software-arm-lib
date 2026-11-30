/**
 * Host emulation of the GPIO port 0 registers DATA, MASKED_ACCESS and DIR (UM10398 chapter 12, Table 173) with an
 * optional model of the lines
 *
 * On the target, DATA reads the pin levels and DIR switches each pin between input and output. On the host the
 * register block _LPC_GPIO0 is plain memory: a test could set the levels, but it could not see when the code under
 * test drives a line, and it could not change a level in reaction. For C++ code LPC11xx.h therefore defines LPC_GPIO0
 * as a GpioPort0Pointer: LPC_GPIO0->DATA, LPC_GPIO0->MASKED_ACCESS[mask] and LPC_GPIO0->DIR are proxies on
 * _LPC_GPIO0, and LPC_GPIO0 converts to the LPC_GPIO_TypeDef* of _LPC_GPIO0 (gpioPorts in platform.cpp).
 *
 * Without an installed model the proxies read and write _LPC_GPIO0 as before. With a model (setGpioPort0Lines()):
 *  - every write of DIR stores the value and then calls GpioPort0Lines::directionWritten() with it,
 *  - every write of DATA or MASKED_ACCESS[mask] stores the value and then calls GpioPort0Lines::dataWritten() with
 *    the pins of the write and the value. What the write does to a line is up to the model: after UM10398 12.3.1 a
 *    write has no effect on the level of a pin that is a GPIO input or has another function,
 *  - a read of DATA returns the levels of the model for the pins in GpioPort0Lines::lineMask(), the other pins from
 *    _LPC_GPIO0; a read of MASKED_ACCESS[mask] returns DATA & mask (12.4.1).
 * Access through gpioPorts (digital_pin.cpp) reaches _LPC_GPIO0 directly and does not call the model.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_CPU_EMU_GPIO_PORT0_H_
#define SBLIB_TEST_CPU_EMU_GPIO_PORT0_H_

#include <cstdint>
#include "LPC11xx.h"

/**
 * @brief Model of lines on GPIO port 0, see the file comment.
 */
class GpioPort0Lines
{
public:
    virtual ~GpioPort0Lines() = default;

    /**
     * @brief The code under test wrote DIR.
     * @param direction New value of DIR.
     */
    virtual void directionWritten(uint32_t direction) = 0;

    /**
     * @brief The code under test wrote DATA or MASKED_ACCESS.
     * @param mask  Pins of the write: all for DATA, the index for MASKED_ACCESS.
     * @param value Written value.
     */
    virtual void dataWritten(uint32_t mask, uint32_t value) = 0;

    /// @return Pins whose level the model gives in DATA.
    [[nodiscard]] virtual uint32_t lineMask() const = 0;

    /// @return Levels of the pins in lineMask() as DATA reads them (bit set: high).
    [[nodiscard]] virtual uint32_t lineLevels() const = 0;
};

/**
 * @brief Install a model of the lines, or remove it with nullptr.
 */
void setGpioPort0Lines(GpioPort0Lines* lines);

/**
 * @brief GPIO0DATA of the emulated port, see the file comment.
 */
class GpioPort0Data
{
public:
    operator uint32_t() const;
    GpioPort0Data& operator=(uint32_t value);
    GpioPort0Data& operator|=(uint32_t value);
    GpioPort0Data& operator&=(uint32_t value);
};

/**
 * @brief GPIO0DIR of the emulated port, see the file comment.
 */
class GpioPort0Direction
{
public:
    operator uint32_t() const;
    GpioPort0Direction& operator=(uint32_t value);
    GpioPort0Direction& operator|=(uint32_t value);
    GpioPort0Direction& operator&=(uint32_t value);
};

/**
 * @brief One location GPIO0DATA[mask] of the emulated port, see the file comment.
 */
class GpioPort0MaskedData
{
public:
    explicit GpioPort0MaskedData(uint32_t pins);
    operator uint32_t() const;
    GpioPort0MaskedData& operator=(uint32_t value);

private:
    uint32_t mask;
};

/**
 * @brief The data address masking locations of the emulated port, see the file comment.
 */
class GpioPort0MaskedAccess
{
public:
    GpioPort0MaskedData operator[](uint32_t mask) const;
};

/**
 * @brief The registers of GPIO port 0 that LPC_GPIO0-> reaches.
 */
struct GpioPort0Registers
{
    GpioPort0Data DATA;
    GpioPort0Direction DIR;
    GpioPort0MaskedAccess MASKED_ACCESS;
};

/**
 * @brief Value of LPC_GPIO0 for C++ code, see the file comment.
 */
struct GpioPort0Pointer
{
    GpioPort0Registers* operator->() const;

    constexpr operator LPC_GPIO_TypeDef*() const
    {
        return &_LPC_GPIO0;
    }
};

#endif /* SBLIB_TEST_CPU_EMU_GPIO_PORT0_H_ */
