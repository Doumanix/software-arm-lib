/**
 * Host model of the I2C lines while the I2C master drives them as GPIOs, see i2c_line_model.h
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "i2c_line_model.h"

namespace
{
    // PIO0_4 = SCL, PIO0_5 = SDA (UM10398 15.6, Table 218), bits of the GPIO port 0 registers (chapter 12, Table 173)
    constexpr uint32_t PinScl = 1u << 4;
    constexpr uint32_t PinSda = 1u << 5;

    // IOCON FUNC bits 2:0, 0: GPIO (chapter 8, Table 116 and Table 117)
    constexpr uint32_t IoconFuncMask = 0x7;
    constexpr uint32_t IoconFuncGpio = 0x0;

    bool isGpio(const uint32_t iocon)
    {
        return (iocon & IoconFuncMask) == IoconFuncGpio;
    }
} // namespace

I2cLineModel::I2cLineModel(const uint32_t sdaReleasedAfter, const bool sclHeld) :
    releaseAfter(sdaReleasedAfter),
    slaveHoldsScl(sclHeld),
    slaveHoldsSda(sdaReleasedAfter != 0)
{
    setGpioPort0Lines(this);
}

I2cLineModel::~I2cLineModel()
{
    setGpioPort0Lines(nullptr);
}

bool I2cLineModel::sclHigh() const
{
    return !masterScl && !slaveHoldsScl;
}

bool I2cLineModel::sdaHigh() const
{
    return !masterSda && !slaveHoldsSda;
}

void I2cLineModel::directionWritten(const uint32_t direction)
{
    const bool sclGpio = isGpio(_LPC_IOCON.PIO0_4);
    const bool sdaGpio = isGpio(_LPC_IOCON.PIO0_5);
    const bool gpio = sclGpio && sdaGpio;
    if (gpio && !pinsGpio)
    {
        ++recoveryCount;
    }
    pinsGpio = gpio;
    update(direction, 0, 0);
}

void I2cLineModel::dataWritten(const uint32_t mask, const uint32_t value)
{
    update(_LPC_GPIO0.DIR, mask, value);
}

void I2cLineModel::update(const uint32_t direction, const uint32_t mask, const uint32_t value)
{
    const bool sclWasHigh = sclHigh();
    const bool sdaWasHigh = sdaHigh();

    // UM10398 12.3.1: a pin switched to output first drives the level of its line
    const bool sclOut = isGpio(_LPC_IOCON.PIO0_4) && ((direction & PinScl) != 0);
    const bool sdaOut = isGpio(_LPC_IOCON.PIO0_5) && ((direction & PinSda) != 0);
    if (sclOut && !sclOutput)
    {
        sclLatch = sclWasHigh;
    }
    if (sdaOut && !sdaOutput)
    {
        sdaLatch = sdaWasHigh;
    }
    sclOutput = sclOut;
    sdaOutput = sdaOut;

    // 12.3.1: a write reaches only GPIO outputs
    if (sclOutput && ((mask & PinScl) != 0))
    {
        sclLatch = (value & PinScl) != 0;
    }
    if (sdaOutput && ((mask & PinSda) != 0))
    {
        sdaLatch = (value & PinSda) != 0;
    }

    const bool sclDriven = sclOutput && !sclLatch;
    const bool sdaDriven = sdaOutput && !sdaLatch;

    if (sclDriven && !masterScl && slaveHoldsSda && ((pulseCount + 1) == releaseAfter))
    {
        // SCL falls in the last pulse the slave needs: it releases SDA while SCL is low
        slaveHoldsSda = false;
    }
    if (!sclDriven && masterScl && !sdaDriven)
    {
        ++pulseCount;
    }
    masterScl = sclDriven;
    masterSda = sdaDriven;

    // A change of SDA while SCL stays high is a START or a STOP (UM10204 3.1.4)
    if (sclWasHigh && sclHigh())
    {
        if (!sdaWasHigh && sdaHigh())
        {
            ++stopCount;
            if (holdAfterStop)
            {
                // The slave takes the clock of the STOP as one more bit and pulls SDA low again
                holdAfterStop = false;
                slaveHoldsSda = true;
                releaseAfter = Never;
            }
        }
        if (sdaWasHigh && !sdaHigh())
        {
            ++startCount;
        }
    }
}

uint32_t I2cLineModel::lineMask() const
{
    return PinScl | PinSda;
}

uint32_t I2cLineModel::lineLevels() const
{
    // 12.3.1: a GPIO output reads its latch, any other pin the level of the line
    bool scl = sclHigh();
    if (sclOutput)
    {
        scl = sclLatch;
    }
    bool sda = sdaHigh();
    if (sdaOutput)
    {
        sda = sdaLatch;
    }
    uint32_t levels = 0;
    if (scl)
    {
        levels |= PinScl;
    }
    if (sda)
    {
        levels |= PinSda;
    }
    return levels;
}

void I2cLineModel::holdSdaAfterStop()
{
    holdAfterStop = true;
}

uint32_t I2cLineModel::pulses() const
{
    return pulseCount;
}

uint32_t I2cLineModel::stops() const
{
    return stopCount;
}

uint32_t I2cLineModel::starts() const
{
    return startCount;
}

uint32_t I2cLineModel::recoveries() const
{
    return recoveryCount;
}
