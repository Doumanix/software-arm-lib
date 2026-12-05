/**
 * Host model of the I2C lines SCL (PIO0_4) and SDA (PIO0_5) while the I2C master drives them as GPIOs, for the bus
 * recovery (UM10398 15.10.6.4, Fig 60)
 *
 * The model is a GpioPort0Lines (gpio_port0.h): it sees each write of DIR, DATA and MASKED_ACCESS and gives the levels
 * of SCL and SDA in DATA. A pin is a GPIO output if its DIR bit is set and it has the GPIO function in IOCON (FUNC = 0,
 * chapter 8, Table 116 and Table 117). The data register follows UM10398 12.3.1:
 *  - a write changes the output latch of a pin only while the pin is a GPIO output ("If a pin is configured as GPIO
 *    input, a write to the GPIOnDATA register has no effect on the pin level", the same for another function),
 *  - a pin that becomes a GPIO output takes the level of its line into the latch ("the pins mirror the current logic
 *    level"),
 *  - DATA reads the latch of a GPIO output and the level of the line for any other pin.
 * Both lines are open-drain with pull-ups: a line is low if its pin is a GPIO output with the latch 0 (the master
 * drives it) or if the slave holds it, else high. The slave
 *  - holds SDA low until the master has sent sdaReleasedAfter clock pulses and releases it while SCL is low in the
 *    last of them (a slave that is out of synchronization and finishes its byte), 0: SDA is free from the start,
 *  - holds SCL low all the time if sclHeld is set (no clock pulse can end),
 *  - pulls SDA low again right after the first STOP if holdSdaAfterStop() was called (a slave that took the clock of
 *    the STOP as one more bit) and does not release it any more.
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
    void dataWritten(uint32_t mask, uint32_t value) override;
    [[nodiscard]] uint32_t lineMask() const override;
    [[nodiscard]] uint32_t lineLevels() const override;

    /// The slave pulls SDA low again right after the first STOP and holds it.
    void holdSdaAfterStop();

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

    /**
     * @brief Apply a write of the pins: outputs from direction and IOCON, then value to the latches of the pins in
     *        mask that are GPIO outputs, then the levels and the events on the lines.
     */
    void update(uint32_t direction, uint32_t mask, uint32_t value);

    uint32_t releaseAfter;
    bool slaveHoldsScl;
    bool slaveHoldsSda;
    bool holdAfterStop = false; //!< the slave pulls SDA low again after the first STOP
    bool sclOutput = false; //!< the SCL pin is a GPIO output
    bool sdaOutput = false; //!< the SDA pin is a GPIO output
    bool sclLatch = true;   //!< output latch of the SCL pin (true: high)
    bool sdaLatch = true;   //!< output latch of the SDA pin (true: high)
    bool masterScl = false; //!< the master drives SCL low
    bool masterSda = false; //!< the master drives SDA low
    bool pinsGpio = true;   //!< the pins had the GPIO function at the last write of DIR (no recovery run before)
    uint32_t pulseCount = 0;
    uint32_t stopCount = 0;
    uint32_t startCount = 0;
    uint32_t recoveryCount = 0;
};

#endif /* SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_ */
