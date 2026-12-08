/*
 * Pico SDK hardware/i2c.h for host tests: the functions of the I2C master (sblib/src/rp2350/i2c_master.cpp) on a
 * model of the bus with scripted slave replies, see ../i2c_sim.cpp
 *
 * The model replaces i2c_write_blocking_until() and i2c_read_blocking_until() completely: the tests check how the
 * transport maps the results, resets the controller and frees the bus, not how it works with the SDK code and the
 * controller. A held SDA keeps the STOP from ending (MST_ACTIVITY stays set, Timeout), master idle with SDA low gives
 * BusError: an assumption from the SDK, not shown on the device and not described in RP2350 datasheet 12.2.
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

// hardware/regs/i2c.h
#define I2C_IC_RAW_INTR_STAT_STOP_DET_BITS 0x00000200u
#define I2C_IC_STATUS_MST_ACTIVITY_BITS 0x00000020u

// Registers of hardware/structs/i2c.h the I2C master reads; a read gives the state of the model
struct sim_i2c_reg_t
{
    uint index;
    uint32_t (*read)(uint index);
    operator uint32_t() const volatile;
};

struct i2c_hw_t
{
    sim_i2c_reg_t raw_intr_stat; //!< STOP_DET
    sim_i2c_reg_t clr_stop_det;  //!< a read clears STOP_DET
    sim_i2c_reg_t status;        //!< MST_ACTIVITY: the STOP of the controller is not over
};

struct i2c_inst
{
    uint index;
    bool restart_on_next;
    i2c_hw_t* hw;
};
typedef struct i2c_inst i2c_inst_t;

extern i2c_inst_t i2c0_inst;
extern i2c_inst_t i2c1_inst;
#define i2c0 (&i2c0_inst)
#define i2c1 (&i2c1_inst)

i2c_inst_t* i2c_get_instance(uint num);
i2c_hw_t* i2c_get_hw(i2c_inst_t* i2c);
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
            Ack,          //!< all bytes acknowledged: returns len
            AddressNak,   //!< ABRT_7B_ADDR_NOACK: returns PICO_ERROR_GENERIC (write: after the STOP, read: before it)
            DataNak,      //!< ABRT_TXDATA_NOACK on data byte nakAt (write only): returns nakAt after the STOP
            Abort,        //!< another abort, e.g. ARB_LOST: as AddressNak
            AbortSdaHeld, //!< as Abort; once its STOP has ended a slave holds SDA low until nakAt recovery pulses
            Stall,        //!< SCL held low: the deadline passes, returns PICO_ERROR_TIMEOUT, no STOP
        };

        struct Message
        {
            uint instance;
            uint8_t address;
            bool read;
            bool restart;              //!< RESTART flag of the first byte (restart_on_next)
            bool stop;                 //!< the message ends with a STOP (after an aborted read: one bit time later)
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
        // Function of the SDA pin at the last i2c_init() (the reset of the controller)
        gpio_function_t sdaFunctionAtLastInit();
        // i2c_init() calls while SDA is a GPIO (GPIO_FUNC_SIO): the reset at the end of each recoverBus()
        uint32_t initsWithGpioPins();
        // Number of messages at the last i2c_init(): equal to messages().size() if no transfer followed the reset
        size_t messagesAtLastInit();

        /**
         * Open-drain lines with pull-ups on the pins sda and scl: a pin pulls its line low when it is an output
         * with the latch low. In the I2C function the controller releases both lines. A slave can hold SDA until
         * the master has sent releaseAfterPulses clock pulses, and can hold SCL. The lines and the slave are the
         * shared core test/common/i2c_line_core.h.
         */
        void connectLines(uint sda, uint scl);
        void holdSda(uint32_t releaseAfterPulses);
        // After the next STOP of the recovery the slave pulls SDA low again and never releases it
        void holdSdaAfterRecoveryStop();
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
