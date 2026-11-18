/*
 * Pico SDK hardware/i2c.h for host tests: the functions of the I2C master (sblib/src/rp2350/i2c_master.cpp) on a
 * model of the bus with scripted slave replies, see ../i2c_sim.cpp
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_SIM_HARDWARE_I2C_H_
#define SBLIB_TEST_RP2350_SIM_HARDWARE_I2C_H_
#include "../pico_sim.h"

#include <cstddef>

// pico/error.h
#define PICO_ERROR_GENERIC (-1)
#define PICO_ERROR_TIMEOUT (-2)

struct i2c_inst
{
    uint index;
    bool restart_on_next;
};
typedef struct i2c_inst i2c_inst_t;

extern i2c_inst_t i2c0_inst;
extern i2c_inst_t i2c1_inst;
#define i2c0 (&i2c0_inst)
#define i2c1 (&i2c1_inst)

i2c_inst_t* i2c_get_instance(uint num);
uint i2c_init(i2c_inst_t* i2c, uint baudrate);
int i2c_write_blocking_until(i2c_inst_t* i2c, uint8_t addr, const uint8_t* src, size_t len, bool nostop,
                             absolute_time_t until);
int i2c_read_blocking_until(i2c_inst_t* i2c, uint8_t addr, uint8_t* dst, size_t len, bool nostop,
                            absolute_time_t until);

// ---- simulation control for the tests ----
namespace sim
{
    namespace i2c
    {
        /**
         * Reply of the slave to the next SDK transfer (one i2c_..._blocking_until() call). The return values
         * follow the SDK 2.2.0 (src/rp2_common/hardware_i2c/i2c.c).
         */
        enum class Reply : uint8_t
        {
            Ack,        //!< all bytes acknowledged: returns len
            AddressNak, //!< ABRT_7B_ADDR_NOACK: returns PICO_ERROR_GENERIC, STOP by the controller
            DataNak,    //!< ABRT_TXDATA_NOACK on data byte nakAt (write only): returns nakAt, STOP by the controller
            Abort,      //!< another abort, e.g. ARB_LOST: returns PICO_ERROR_GENERIC, STOP by the controller
            Stall,      //!< SCL held low: the deadline passes, returns PICO_ERROR_TIMEOUT, no STOP
        };

        struct Message
        {
            uint instance;
            uint8_t address;
            bool read;
            bool restart;              //!< RESTART flag of the first byte (restart_on_next)
            bool stop;                 //!< the message ended with a STOP
            std::vector<uint8_t> data; //!< written bytes, or the bytes the slave sent
            int result;                //!< return value of the SDK function
            uint64_t startUs;
            uint64_t endUs;
        };

        // Reset the model: no messages, no replies, instances not initialized. Call after sim::reset().
        void reset();
        // Reply to the next transfers, in this order; without a queued reply the slave acknowledges.
        void queue(Reply reply, uint32_t nakAt = 0);
        // Bytes the slave sends on reads (repeated if a read is longer)
        void setReadData(std::vector<uint8_t> data);
        const std::vector<Message>& messages();
        uint32_t initCount();
        uint baudrate(uint instance);

        /**
         * Open-drain lines with pull-ups on the pins sda and scl: a pin pulls its line low when it is an output
         * with the latch low. In the I2C function the controller releases both lines. A slave can hold SDA until
         * the master has sent releaseAfterPulses clock pulses, and can hold SCL.
         */
        void connectLines(uint sda, uint scl);
        void holdSda(uint32_t releaseAfterPulses);
        void holdScl(bool held);
        bool sdaLevel();
        bool sclLevel();
        // Clock pulses on SCL by the master (pulled low and released, SDA not pulled low by the master)
        uint32_t sclPulses();
        // STOP conditions by the master: SDA released while SCL is high
        uint32_t stops();
    } // namespace i2c
} // namespace sim

#endif /* SBLIB_TEST_RP2350_SIM_HARDWARE_I2C_H_ */
