/**
 * Host model of the I2C lines SCL (PIO0_4) and SDA (PIO0_5) while the I2C master drives them as GPIOs, for the bus
 * recovery (UM10398 15.10.6.4, Fig 60)
 *
 * The model is a GpioPort0Lines (gpio_port0.h): it sees each write of DIR and gives the levels of SCL and SDA in DATA.
 * Both lines are open-drain with pull-ups: a line is low if the master drives it (DIR bit set while the pin has the
 * GPIO function in IOCON, FUNC = 0, chapter 8, Table 116 and Table 117; the output latch is 0) or if the slave holds
 * it, else high. The slave
 *  - holds SDA low until the master has sent sdaReleasedAfter clock pulses and releases it while SCL is low in the
 *    last of them (a slave that is out of synchronization and finishes its byte), 0: SDA is free from the start,
 *  - holds SCL low all the time if sclHeld is set (no clock pulse can end).
 * The model counts the events on the lines:
 *  - a clock pulse: the master releases SCL after it drove it low, while it does not drive SDA,
 *  - a STOP: SDA rises while SCL is high (UM10204 3.1.4),
 *  - a START: SDA falls while SCL is high,
 *  - a recovery run: the pins change from the I2C function to GPIO between two writes of DIR.
 * The counts are over the lifetime of the model, so one model covers all recovery runs of a call with retry.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_
#define SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_

#include <cstdint>
#include "gpio_port0.h"

/**
 * @brief Lines of the I2C master as GPIOs with a slave that holds SDA, see the file comment.
 */
class I2cLineModel : public GpioPort0Lines
{
public:
    /// The slave never releases SDA
    static constexpr uint32_t Never = UINT32_MAX;

    /**
     * @brief Install the model in GPIO port 0 for its lifetime.
     *
     * @param sdaReleasedAfter The slave holds SDA low until this many clock pulses, 0: SDA free, Never: held.
     * @param sclHeld          The slave holds SCL low.
     */
    explicit I2cLineModel(uint32_t sdaReleasedAfter, bool sclHeld = false);
    ~I2cLineModel() override;

    I2cLineModel(const I2cLineModel&) = delete;
    I2cLineModel& operator=(const I2cLineModel&) = delete;

    void directionWritten(uint32_t direction) override;
    [[nodiscard]] uint32_t lineMask() const override;
    [[nodiscard]] uint32_t lineLevels() const override;

    /// @return Clock pulses of the master.
    [[nodiscard]] uint32_t pulses() const;

    /// @return STOP conditions on the lines.
    [[nodiscard]] uint32_t stops() const;

    /// @return START conditions on the lines.
    [[nodiscard]] uint32_t starts() const;

    /// @return Recovery runs: changes of the pins from the I2C function to GPIO.
    [[nodiscard]] uint32_t recoveries() const;

private:
    [[nodiscard]] bool sclHigh() const;
    [[nodiscard]] bool sdaHigh() const;

    uint32_t releaseAfter;
    bool slaveHoldsScl;
    bool slaveHoldsSda;
    bool masterScl = false; //!< the master drives SCL low
    bool masterSda = false; //!< the master drives SDA low
    bool pinsGpio = true;   //!< the pins had the GPIO function at the last write of DIR (no recovery run before)
    uint32_t pulseCount = 0;
    uint32_t stopCount = 0;
    uint32_t startCount = 0;
    uint32_t recoveryCount = 0;
};

#endif /* SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_ */
