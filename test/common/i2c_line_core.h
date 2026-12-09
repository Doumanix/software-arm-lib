/**
 * Core of the host models of the I2C lines SCL and SDA while an I2C master drives them as GPIOs, for the tests of the
 * bus recovery of all transports
 *
 * The core knows no register. An adapter per MCU reads the pins of its model and reports what the master does:
 *  - LPC111x: test/sblib/cpu-emu/i2c_line_model.h, a snapshot of the GPIO registers in each wait of the driver,
 *  - RP2350:  test/rp2350-host/sim/i2c_sim.cpp, each change of the GPIO direction and each read of a line.
 * The header lies in test/common because both targets use it and neither owns it.
 *
 * Both lines are open-drain with pull-ups: a line is low if the master or the slave pulls it low, else high. The
 * slave
 *  - holds SDA low until the master has sent sdaReleasedAfter clock pulses and releases it while SCL is low in the
 *    last of them (a slave that is out of synchronization and finishes its byte), 0: SDA is free, Never: held,
 *  - holds SCL low all the time if sclHeld is set (no clock pulse can end),
 *  - pulls SDA low again right after the first STOP if holdSdaAfterStop() was called (a slave that took the clock of
 *    the STOP as one more bit) and does not release it any more.
 * The core counts what the master does on the lines:
 *  - a clock pulse: the master releases SCL after it pulled it low, while it does not pull SDA low,
 *  - a STOP: SDA rises while SCL is high (UM10204 3.1.4),
 *  - a START: SDA falls while SCL is high.
 * The counts are over the lifetime of the core, so one core covers all recovery runs of a call with retry.
 *
 * An adapter may report several changes at once (it need not see each edge on its own). The core applies them in the
 * order SCL falls, SDA changes, SCL rises: a change of SDA in the same report as a change of SCL is a change while SCL
 * is low (a data bit), never a START or a STOP. START and STOP therefore need a report of their own, as in the bus
 * recovery of both transports (a wait after each change of a line).
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_COMMON_I2C_LINE_CORE_H_
#define SBLIB_TEST_COMMON_I2C_LINE_CORE_H_

#include <cstdint>

/**
 * @brief Lines SCL and SDA with a slave that holds them, see the file comment.
 */
class I2cLineCore
{
public:
    /// The slave never releases SDA
    static constexpr uint32_t Never = UINT32_MAX;

    /// Both lines free
    I2cLineCore() = default;

    /**
     * @param sdaReleasedAfter The slave holds SDA low until this many clock pulses, 0: SDA free, Never: held.
     * @param sclHeld          The slave holds SCL low.
     */
    explicit I2cLineCore(const uint32_t sdaReleasedAfter, const bool sclHeld = false)
    {
        holdSda(sdaReleasedAfter);
        holdScl(sclHeld);
    }

    /**
     * @brief The slave holds SDA low from now on until the master has sent this many clock pulses in total.
     * @param releasedAfter Clock pulses over the lifetime of the core, 0: the slave releases SDA, Never: held.
     */
    void holdSda(const uint32_t releasedAfter)
    {
        releaseAfter = releasedAfter;
        slaveSda = (releasedAfter != 0);
    }

    /// The slave holds SCL low (true) or releases it.
    void holdScl(const bool held)
    {
        slaveScl = held;
    }

    /// The slave pulls SDA low again right after the first STOP and holds it.
    void holdSdaAfterStop()
    {
        holdAfterStop = true;
    }

    /**
     * @brief Report what the master does now; several changes at once are applied as in the file comment.
     * @param sclLow The master pulls SCL low.
     * @param sdaLow The master pulls SDA low.
     */
    void drive(const bool sclLow, const bool sdaLow)
    {
        if (sclLow && !masterScl)
        {
            if (slaveSda && ((pulseCount + 1) >= releaseAfter))
            {
                // SCL falls in the last pulse the slave needs: it releases SDA while SCL is low
                slaveSda = false;
            }
            masterScl = true;
        }

        if (sdaLow != masterSda)
        {
            const bool sclWasHigh = scl();
            const bool sdaWasHigh = sda();
            masterSda = sdaLow;
            // A change of SDA while SCL stays high is a START or a STOP (UM10204 3.1.4)
            if (sclWasHigh && !sdaWasHigh && sda())
            {
                ++stopCount;
                if (holdAfterStop)
                {
                    // The slave takes the clock of the STOP as one more bit and pulls SDA low again
                    holdAfterStop = false;
                    holdSda(Never);
                }
            }
            if (sclWasHigh && sdaWasHigh && !sda())
            {
                ++startCount;
            }
        }

        if (!sclLow && masterScl)
        {
            masterScl = false;
            if (!masterSda)
            {
                ++pulseCount;
            }
        }
    }

    /// @return Level of SCL (true: high).
    [[nodiscard]] bool scl() const
    {
        return !masterScl && !slaveScl;
    }

    /// @return Level of SDA (true: high).
    [[nodiscard]] bool sda() const
    {
        return !masterSda && !slaveSda;
    }

    /// @return true while the slave holds SDA low.
    [[nodiscard]] bool slaveHoldsSda() const
    {
        return slaveSda;
    }

    /// @return Clock pulses of the master.
    [[nodiscard]] uint32_t pulses() const
    {
        return pulseCount;
    }

    /// @return STOP conditions on the lines.
    [[nodiscard]] uint32_t stops() const
    {
        return stopCount;
    }

    /// @return START conditions on the lines.
    [[nodiscard]] uint32_t starts() const
    {
        return startCount;
    }

private:
    uint32_t releaseAfter = 0;
    bool slaveSda = false;       //!< the slave holds SDA low
    bool slaveScl = false;       //!< the slave holds SCL low
    bool holdAfterStop = false;  //!< the slave pulls SDA low again after the first STOP
    bool masterScl = false;      //!< the master pulls SCL low
    bool masterSda = false;      //!< the master pulls SDA low
    uint32_t pulseCount = 0;
    uint32_t stopCount = 0;
    uint32_t startCount = 0;
};

#endif /* SBLIB_TEST_COMMON_I2C_LINE_CORE_H_ */
