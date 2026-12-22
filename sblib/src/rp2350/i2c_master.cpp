/**
 * I2C-bus master, transport of the RP2350, see i2c_master.h. The parameter checks are the same for all MCUs:
 * initialized, address and time limit in I2cMaster::parametersValid() with the constants in i2c_master.h, buffers
 * and lengths and the error handling of the ...WithRetry() functions in ../i2c_master.cpp.
 *
 * The transfers use the Pico SDK hardware_i2c (SDK 2.2.0, src/rp2_common/hardware_i2c/i2c.c) in its polling
 * functions i2c_write_blocking_until() and i2c_read_blocking_until(), no interrupt, no DMA. One deadline covers the
 * whole call, for writeRead() both parts. writeRead() sends the bytes with nostop = true, so that the read starts
 * with a repeated START (i2c_inst_t::restart_on_next: set from nostop at the end of i2c_write_blocking_internal(),
 * sent as the RESTART bit of the first byte by i2c_read_blocking_internal()).
 *
 * Results of the SDK and the I2cMasterResult they give (the end of i2c_write_blocking_internal() and of
 * i2c_read_blocking_internal(), after the loop over the bytes):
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
 * The controller sends a STOP itself after an abort (comment at the end of the loop over the bytes in
 * i2c_write_blocking_internal()), as the LPC111x transport does on a NAK. The loop over the bytes in
 * i2c_read_blocking_internal() waits for TX_ABRT or a received byte, not for STOP_DET: the read returns at an abort
 * before the STOP, and a successful read returns with the last byte before its STOP. The loop in
 * i2c_write_blocking_internal() waits after an abort or after the last byte for the flag STOP_DET, which an earlier
 * STOP can have set. So after an abort the transport waits up to the deadline until the master is idle (IC_STATUS
 * bit MST_ACTIVITY = 0, SDK hardware/regs/i2c.h I2C_IC_STATUS_MST_ACTIVITY_BITS), a state and not a flag, and only
 * then reads SDA. Without idle master at the deadline (a slave holds SDA, the STOP cannot end) the result is Timeout.
 * DataNak does not wait for the idle master: the write has waited for STOP_DET, but right after a successful read
 * that is the flag of the STOP of the read, the write returns before its own STOP, and the next transfer can start
 * while that STOP still runs, as after every successful read. Waiting there as well would change the result (Timeout
 * instead of DataNak while a slave holds SDA), so this path stays as the SDK leaves it.
 *
 * Assumption from the SDK, not shown on the device: a slave that holds SDA low keeps the STOP of the controller from
 * ending, MST_ACTIVITY stays set and the transfer ends with Timeout; with the master idle and SDA low the result is
 * BusError. RP2350 datasheet 12.2 does not describe the controller with a held SDA (12.2.13 describes only the bus
 * clear feature). The host model test/rp2350-host/sim/i2c_sim.cpp makes the same assumption.
 *
 * Instance and pins come from the board header (PIO_SDA, PIO_SCL). The instance follows from the pins: function
 * F3 of GPIO 4n is I2C0 SDA, 4n+1 I2C0 SCL, 4n+2 I2C1 SDA, 4n+3 I2C1 SCL (SDK hardware/regs/io_bank0.h,
 * IO_BANK0_GPIOx_CTRL_FUNCSEL_VALUE_I2Cy_SDA/SCL). The internal pulls are off, the bus needs external pull-ups.
 * The instance and the bit rate are file-wide, not members of I2cMaster: there is only the object i2cMaster, a
 * second I2cMaster object would share the controller with it.
 *
 * recoverBus() drives the pins as open-drain GPIOs (output latch low, direction switches between low and released),
 * sends up to 9 clock pulses until the slave releases SDA and then a STOP (SDA rises while SCL is high). The result
 * is Ok only if SDA is still high after the STOP; a slave that pulls it low again gives BusError.
 *
 * The time base is the 64 bit microsecond counter of the timer (time_us_64()), no interrupt is needed.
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

    constexpr uint64_t MicrosecondsPerMs = 1000;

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
     * @brief Wait until the master is idle, i.e. its STOP has ended (see the file comment).
     *
     * @return false if the master is still active at the deadline.
     */
    bool waitForIdle(const uint64_t deadline)
    {
        while ((i2c_get_hw(instance())->status & I2C_IC_STATUS_MST_ACTIVITY_BITS) != 0)
        {
            if (time_us_64() > deadline)
            {
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Map the return value of an SDK transfer (see the file comment).
     */
    I2cMasterResult resultOf(const int sdkResult, const uint32_t length, const uint64_t deadline)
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
        if (!waitForIdle(deadline))
        {
            return I2cMasterResult::Timeout;
        }
        if (!gpio_get(SdaPin))
        {
            return I2cMasterResult::BusError;
        }
        return I2cMasterResult::AddressNak;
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
    if (!parametersValid(timeoutMs, address))
    {
        return I2cMasterResult::InvalidParameter;
    }
    const uint64_t deadline = time_us_64() + (timeoutMs * MicrosecondsPerMs);
    const absolute_time_t until = from_us_since_boot(deadline);

    I2cMasterResult result = I2cMasterResult::Ok;
    if (txLength > 0)
    {
        const int sent = i2c_write_blocking_until(instance(), address, txData, txLength, rxLength > 0, until);
        result = resultOf(sent, txLength, deadline);
    }
    if ((result == I2cMasterResult::Ok) && (rxLength > 0))
    {
        const int received = i2c_read_blocking_until(instance(), address, rxData, rxLength, false, until);
        result = resultOf(received, rxLength, deadline);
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

// Bus recovery, the same sequence as in the LPC111x transport (../lpc11xx/i2c_master.cpp). Sources: RP2350 datasheet
// 12.2.13.1 step 1 (up to nine clock pulses until SDA is recovered) and step 2 (then a STOP to release the bus;
// step 3, SDA still low after nine pulses, is left to the caller as BusError), UM10398 15.10.6.4 with Fig 60 (up to 9
// clock pulses on SCL until the slave releases SDA; SCL held low can only be resolved by the device that holds it),
// UM10204 Rev. 7.0 3.1.16 "Bus clear" (nine clock pulses).
I2cMasterResult I2cMaster::recoverBus(const uint32_t timeoutMs)
{
    if (!parametersValid(timeoutMs))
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
        if (pulses >= RECOVERY_PULSES_MAX)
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
        busy_wait_us_32(RECOVERY_HALF_PERIOD_US);
        pullLow(SclPin, false);
        busy_wait_us_32(RECOVERY_HALF_PERIOD_US);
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
        busy_wait_us_32(RECOVERY_HALF_PERIOD_US);
        pullLow(SdaPin, true);
        busy_wait_us_32(RECOVERY_HALF_PERIOD_US);
        pullLow(SclPin, false);
        if (!waitPinHigh(SclPin, deadline))
        {
            result = I2cMasterResult::Timeout;
        }
        busy_wait_us_32(RECOVERY_HALF_PERIOD_US);
        pullLow(SdaPin, false);
        busy_wait_us_32(RECOVERY_HALF_PERIOD_US);
        // Ok only with SDA high after the STOP: a slave that took the clock of the STOP as one more bit can hold it
        if ((result == I2cMasterResult::Ok) && !gpio_get(SdaPin))
        {
            result = I2cMasterResult::BusError;
        }
    }

    pullLow(SdaPin, false);
    pullLow(SclPin, false);
    // Reset the controller first: a hung controller would drive the lines as soon as it gets the pins back
    resetController();
    setPinFunction(GPIO_FUNC_I2C);
    return result;
}
