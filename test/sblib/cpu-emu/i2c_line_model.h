/**
 * Adapter of the I2C line core (test/common/i2c_line_core.h) on the LPC111x: the lines SCL (PIO0_4) and SDA (PIO0_5)
 * while the I2C master drives them as GPIOs, for the bus recovery (UM10398 15.10.6.4, Fig 60)
 *
 * The model is a wait hook (wait_hook.h) for its lifetime, so it acts only in the I2C tests that create it. The GPIO
 * registers stay plain memory. In each wait of the driver (elapsed(), delay(), delayMicroseconds()) the model takes a
 * snapshot of the pins and reports to the core whether the master pulls SCL and SDA low:
 *  - a pin is a GPIO output if its DIR bit is set and it has the GPIO function in IOCON (FUNC = 0, chapter 8,
 *    Table 116 and Table 117),
 *  - the output latch follows UM10398 12.3.1: a pin that becomes a GPIO output takes the level of its line into the
 *    latch ("the pins mirror the current logic level"); a write reaches the latch only while the pin is a GPIO output
 *    ("If a pin is configured as GPIO input, a write to the GPIOnDATA register has no effect on the pin level", the
 *    same for another function),
 *  - the master pulls a line low if its pin is a GPIO output with the latch 0.
 * The writes of the output value: after each snapshot the model puts the value Marker into the words
 * MASKED_ACCESS[0x10] (SCL), [0x20] (SDA) and [0x30] (both). A word that holds another value at the next snapshot
 * was written by the driver with that value, on the pins of its index (12.4.1). The driver does not write DATA.
 * The model writes only the bits 4 and 5 of DATA: the latch of a GPIO output, else the level of the line (12.3.1).
 *
 * Gap: a snapshot does not show the order of the accesses between two waits. On the target a write of the output
 * value before the switch to output has no effect (12.3.1); the model applies every write as if it came after the
 * DIR value of the snapshot. The order in pullLow() of sblib/src/lpc11xx/i2c_master.cpp (DIR first, then the output
 * value) is therefore checked by review and on the device, not by this model; a missing write of the output value is
 * seen here (no clock pulse).
 *
 * The model also counts the recovery runs: the pins change from the I2C function to GPIO between two snapshots.
 *
 * Time: a master that keeps SCL low through a wait in which nothing changes on the pins makes no progress (a STOP
 * that does not release SCL, for example). The model then advances millis() by one millisecond in that wait, so a
 * time limit of the driver ends the call instead of the test hanging. A recovery that changes a pin in every wait
 * gets no time from the model.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_
#define SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_

#include <cstdint>
#include "wait_hook.h"
#include "../../common/i2c_line_core.h"

/**
 * @brief Lines of the I2C master as GPIOs with a slave that holds SDA, see the file comment.
 */
class I2cLineModel
{
public:
    /// The slave never releases SDA
    static constexpr uint32_t Never = I2cLineCore::Never;

    /// Value of the watched MASKED_ACCESS words between two waits (reserved bits 31:12, UM10398 Table 173)
    static constexpr uint32_t Marker = 0xA5A50000u;

    /**
     * @brief Install the model in the waits for its lifetime.
     *
     * @param sdaReleasedAfter The slave holds SDA low until this many clock pulses, 0: SDA free, Never: held.
     * @param sclHeld          The slave holds SCL low.
     */
    explicit I2cLineModel(uint32_t sdaReleasedAfter, bool sclHeld = false);
    ~I2cLineModel();

    I2cLineModel(const I2cLineModel&) = delete;
    I2cLineModel& operator=(const I2cLineModel&) = delete;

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
    /// Number of watched MASKED_ACCESS words
    static constexpr uint32_t WatchedWords = 3;

    /// Snapshot of the pins in a wait, see the file comment. @return false (the model acts on no register a driver
    /// waits for).
    bool step();

    I2cLineCore lines;
    bool sclOutput = false; //!< the SCL pin is a GPIO output
    bool sdaOutput = false; //!< the SDA pin is a GPIO output
    bool sclLatch = true;   //!< output latch of the SCL pin (true: high)
    bool sdaLatch = true;   //!< output latch of the SDA pin (true: high)
    bool pinsGpio = true;   //!< the pins had the GPIO function at the last snapshot (no recovery run before)
    uint32_t recoveryCount = 0;
    uint32_t savedWords[WatchedWords]{}; //!< the watched words before the model, restored at the end
    WaitHook hook; //!< last member: installed when the state above is ready
};

#endif /* SBLIB_TEST_CPU_EMU_I2C_LINE_MODEL_H_ */
