/**
 * I2C-bus master, transport of the RP2350, see i2c_master.h. The parameter checks and the error handling of the
 * ...WithRetry() functions are in ../i2c_master.cpp.
 *
 * The transfers use the Pico SDK hardware_i2c (SDK 2.2.0, src/rp2_common/hardware_i2c/i2c.c) in its polling
 * functions i2c_write_blocking_until() and i2c_read_blocking_until(), no interrupt, no DMA. One deadline covers the
 * whole call, for writeRead() both parts. writeRead() sends the bytes with nostop = true, so that the read starts
 * with a repeated START (i2c_inst_t::restart_on_next, i2c.c lines 161-163, 241).
 *
 * Results of the SDK and the I2cMasterResult they give (i2c.c lines 218-238 write, 317-331 read):
 *   number of bytes = length     Ok
 *   0 .. length - 1 (write only) DataNak: address acknowledged, data byte not acknowledged
 *                                (ABRT_TXDATA_NOACK, the return value is the number of bytes sent before it)
 *   PICO_ERROR_TIMEOUT           Timeout: deadline reached; the controller is reset to idle with i2c_init()
 *   PICO_ERROR_GENERIC           AddressNak: the SDK reports the address NAK (ABRT_7B_ADDR_NOACK), an abort
 *                                without a reason and every other abort reason, among them ARB_LOST, with this one
 *                                value and clears the abort source (clr_tx_abrt). So ArbitrationLost cannot be told
 *                                apart and maps to AddressNak, the most common cause. If SDA is still low after
 *                                the STOP, a slave holds the bus: BusError instead, so that the error handling
 *                                frees the bus.
 * The controller sends a STOP itself after an abort (i2c.c line 211), as the LPC111x transport does on a NAK. The
 * write waits for this STOP (STOP_DET, i2c.c lines 189-207; a slave that holds SDA prevents it: PICO_ERROR_TIMEOUT),
 * the read returns at TX_ABRT before the STOP (lines 299-312). So after an aborted read the transport waits for
 * STOP_DET up to the deadline before it reads SDA; without the STOP the result is Timeout. STOP_DET is cleared by
 * reading IC_CLR_STOP_DET (line 206) before each part of a transfer, because a read with STOP leaves it set.
 *
 * Instance and pins come from the board header (PIO_SDA, PIO_SCL). The instance follows from the pins: function
 * F3 of GPIO 4n is I2C0 SDA, 4n+1 I2C0 SCL, 4n+2 I2C1 SDA, 4n+3 I2C1 SCL (SDK hardware/regs/io_bank0.h,
 * IO_BANK0_GPIOx_CTRL_FUNCSEL_VALUE_I2Cy_SDA/SCL). The internal pulls are off, the bus needs external pull-ups.
 *
 * recoverBus() drives the pins as open-drain GPIOs (output latch low, direction switches between low and released),
 * sends up to 9 clock pulses until the slave releases SDA and then a STOP (SDA rises while SCL is high).
 *
 * The time base is the 64 bit microsecond counter of the timer (time_us_64()), no interrupt is needed.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/i2c_master.h"
#include "sblib/io_pin_names.h"

#include <hardware/gpio.h>
#include <hardware/i2c.h>
#include <hardware/timer.h>

#if !defined(PIO_SDA) || !defined(PIO_SCL)
#   error "The board header must define PIO_SDA and PIO_SCL for the I2C master"
#endif

namespace
{
    constexpr uint SdaPin = PIO_SDA;
    constexpr uint SclPin = PIO_SCL;

    // GPIO function F3: SDA on even, SCL on odd pins, instance = bit 1 of the pin number (io_bank0.h)
    constexpr uint I2cIndex = (SdaPin >> 1) & 1;
    static_assert((SdaPin % 2) == 0, "PIO_SDA is no I2C SDA pin (GPIO 4n or 4n+2)");
    static_assert((SclPin % 2) == 1, "PIO_SCL is no I2C SCL pin (GPIO 4n+1 or 4n+3)");
    static_assert(((SclPin >> 1) & 1) == I2cIndex, "PIO_SDA and PIO_SCL belong to different I2C instances");

    constexpr uint8_t AddressMax = 0x7F;
    constexpr uint64_t MicrosecondsPerMs = 1000;

    // Bus recovery: up to 9 clock pulses; half period of 100 kHz
    constexpr uint32_t RecoveryPulsesMax = 9;
    constexpr uint32_t RecoveryHalfPeriodUs = 5;

    uint baudrate = 0; //!< SCL bit rate of init(), for the reset after a time limit

    i2c_inst_t* instance()
    {
        return i2c_get_instance(I2cIndex);
    }

    /**
     * @brief Bring the controller into the idle master state: block reset and the configuration of init()
     *        (i2c_init() resets the block and clears restart_on_next).
     */
    void resetController()
    {
        i2c_init(instance(), baudrate);
    }

    void setPinFunction(const gpio_function_t function)
    {
        gpio_set_function(SdaPin, function);
        gpio_set_function(SclPin, function);
    }

    /**
     * @brief Map the return value of an SDK transfer (see the file comment).
     */
    I2cMasterResult resultOf(const int sdkResult, const uint32_t length)
    {
        if (sdkResult == static_cast<int>(length))
        {
            return I2cMasterResult::Ok;
        }
        if (sdkResult == PICO_ERROR_TIMEOUT)
        {
            return I2cMasterResult::Timeout;
        }
        if (sdkResult >= 0)
        {
            return I2cMasterResult::DataNak;
        }
        if (!gpio_get(SdaPin))
        {
            return I2cMasterResult::BusError;
        }
        return I2cMasterResult::AddressNak;
    }

    void clearStopDetected()
    {
        const uint32_t cleared = i2c_get_hw(instance())->clr_stop_det;
        static_cast<void>(cleared);
    }

    /**
     * @brief Wait for the STOP of the controller after an aborted read (see the file comment).
     *
     * @return false if no STOP was detected before the deadline.
     */
    bool waitForStop(const uint64_t deadline)
    {
        while ((i2c_get_hw(instance())->raw_intr_stat & I2C_IC_RAW_INTR_STAT_STOP_DET_BITS) == 0)
        {
            if (time_us_64() > deadline)
            {
                return false;
            }
        }
        clearStopDetected();
        return true;
    }

    bool waitPinHigh(const uint pin, const uint64_t deadline)
    {
        while (!gpio_get(pin))
        {
            if (time_us_64() > deadline)
            {
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Pull an open-drain line low (true) or release it (false).
     */
    void pullLow(const uint pin, const bool low)
    {
        gpio_set_dir(pin, low);
    }
} // namespace

void I2cMaster::init(const I2cMasterSpeed speed)
{
    baudrate = static_cast<uint>(speed);
    i2c_init(instance(), baudrate);
    setPinFunction(GPIO_FUNC_I2C);
    gpio_disable_pulls(SdaPin);
    gpio_disable_pulls(SclPin);
    initialized = true;
}

I2cMasterResult I2cMaster::transfer(const uint8_t address, const uint8_t* txData, const uint32_t txLength,
                                    uint8_t* rxData, const uint32_t rxLength, const uint32_t timeoutMs)
{
    if (!initialized || (address > AddressMax) || (timeoutMs < MinTimeoutMs))
    {
        return I2cMasterResult::InvalidParameter;
    }
    const uint64_t deadline = time_us_64() + (timeoutMs * MicrosecondsPerMs);
    const absolute_time_t until = from_us_since_boot(deadline);

    I2cMasterResult result = I2cMasterResult::Ok;
    if (txLength > 0)
    {
        clearStopDetected();
        const int sent = i2c_write_blocking_until(instance(), address, txData, txLength, rxLength > 0, until);
        result = resultOf(sent, txLength);
    }
    if ((result == I2cMasterResult::Ok) && (rxLength > 0))
    {
        clearStopDetected();
        const int received = i2c_read_blocking_until(instance(), address, rxData, rxLength, false, until);
        if ((received == PICO_ERROR_GENERIC) && !waitForStop(deadline))
        {
            result = I2cMasterResult::Timeout;
        }
        else
        {
            result = resultOf(received, rxLength);
        }
    }

    if (result == I2cMasterResult::Timeout)
    {
        resetController();
    }
    else if (result != I2cMasterResult::Ok)
    {
        // The write of writeRead() ended with nostop = true, but the controller has sent a STOP after the abort:
        // the next transfer starts with a START, not a repeated START.
        instance()->restart_on_next = false;
    }
    return result;
}

I2cMasterResult I2cMaster::recoverBus(const uint32_t timeoutMs)
{
    if (!initialized || (timeoutMs < MinTimeoutMs))
    {
        return I2cMasterResult::InvalidParameter;
    }
    const uint64_t deadline = time_us_64() + (timeoutMs * MicrosecondsPerMs);

    // Pins as open-drain GPIOs: output latch low, both lines released (direction input)
    gpio_put(SdaPin, false);
    gpio_put(SclPin, false);
    pullLow(SdaPin, false);
    pullLow(SclPin, false);
    setPinFunction(GPIO_FUNC_SIO);

    I2cMasterResult result = I2cMasterResult::Ok;
    uint32_t pulses = 0;
    while (!gpio_get(SdaPin))
    {
        if (pulses >= RecoveryPulsesMax)
        {
            result = I2cMasterResult::BusError;
            break;
        }
        // SCL held low by a device cannot be resolved by the master
        if (!waitPinHigh(SclPin, deadline))
        {
            result = I2cMasterResult::Timeout;
            break;
        }
        pullLow(SclPin, true);
        busy_wait_us_32(RecoveryHalfPeriodUs);
        pullLow(SclPin, false);
        busy_wait_us_32(RecoveryHalfPeriodUs);
        ++pulses;
    }
    if ((result == I2cMasterResult::Ok) && !waitPinHigh(SclPin, deadline))
    {
        result = I2cMasterResult::Timeout;
    }

    if (result == I2cMasterResult::Ok)
    {
        // STOP: SDA low while SCL is low, SCL released, then SDA released while SCL is high
        pullLow(SclPin, true);
        busy_wait_us_32(RecoveryHalfPeriodUs);
        pullLow(SdaPin, true);
        busy_wait_us_32(RecoveryHalfPeriodUs);
        pullLow(SclPin, false);
        if (!waitPinHigh(SclPin, deadline))
        {
            result = I2cMasterResult::Timeout;
        }
        busy_wait_us_32(RecoveryHalfPeriodUs);
        pullLow(SdaPin, false);
        busy_wait_us_32(RecoveryHalfPeriodUs);
    }

    pullLow(SdaPin, false);
    pullLow(SclPin, false);
    // Reset the controller first: a hung controller would drive the lines as soon as it gets the pins back
    resetController();
    setPinFunction(GPIO_FUNC_I2C);
    return result;
}
