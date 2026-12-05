/*
 * i2c_sim.cpp - Model of the Pico SDK hardware_i2c for host tests, see hardware/i2c.h
 *
 * Limits: the model replaces i2c_write_blocking_until() and i2c_read_blocking_until() completely, neither the SDK
 * code nor the I2C controller runs. The tests of sblib/src/rp2350/i2c_master.cpp on it check how the transport maps
 * the results, resets the controller and frees the bus over the GPIOs, not how it works together with the SDK code
 * and the controller.
 *
 * A transfer takes 9 bit times per byte (address and data) at the bit rate of i2c_init() and ends at the deadline
 * at the latest. Return values, restart_on_next and the STOP follow i2c_write_blocking_internal() and
 * i2c_read_blocking_internal() of the SDK 2.2.0 (src/rp2_common/hardware_i2c/i2c.c):
 * - The controller ends a message with a STOP (one bit time, SDA low) after an abort and with the STOP flag.
 * - The write waits for STOP_DET and clears it (in its loop over the bytes, after an abort or the last byte). A slave
 *   that holds SDA prevents the STOP: the write ends with PICO_ERROR_TIMEOUT at the deadline.
 * - The read returns at an abort and with the last byte before the STOP (its loop over the bytes waits for TX_ABRT
 *   or a received byte, not for STOP_DET): SDA stays low and IC_STATUS.MST_ACTIVITY set for the STOP (over
 *   sim::now()), then STOP_DET is set; the read does not clear it. A write that finds this old STOP_DET returns at
 *   once, before its own STOP.
 * - A new transfer starts after a STOP that is still running; a slave that holds SDA blocks it until the deadline.
 * - Reply::AbortSdaHeld: the STOP of the abort ends normally, then a slave pulls SDA low and keeps it there
 *   (master idle, SDA low: the case of BusError in sblib/src/rp2350/i2c_master.cpp).
 * Assumption from the SDK, not shown on the device: a held SDA keeps the STOP from ending and MST_ACTIVITY set
 * (Timeout), master idle with SDA low gives BusError. RP2350 datasheet 12.2 does not describe the controller with a
 * held SDA (12.2.13 describes only the bus clear feature); the transport makes the same assumption.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "hardware/i2c.h"

#include <deque>
#include <stdexcept>

namespace
{
    constexpr uint InstanceCount = 2;
    constexpr uint32_t BitsPerByte = 9; // 8 bits and the acknowledge

    struct QueuedReply
    {
        sim::i2c::Reply reply;
        uint32_t nakAt;
    };

    struct Model
    {
        std::deque<QueuedReply> replies;
        std::vector<uint8_t> readData;
        size_t readIndex = 0;
        std::vector<sim::i2c::Message> messages;
        uint32_t initCount = 0;
        uint baudrate[InstanceCount] = {};
        gpio_function_t sdaFunctionAtInit = GPIO_FUNC_NULL;
        uint32_t initsWithGpioPins = 0;
        size_t messagesAtInit = 0;

        // STOP of the controller after an aborted read, and STOP_DET
        bool stopPending = false;
        uint64_t stopEndUs = 0;
        bool stopDetected = false;

        bool connected = false;
        uint sda = 0;
        uint scl = 0;
        bool sdaHeld = false;
        uint32_t releaseAfterPulses = 0;
        // Reply::AbortSdaHeld: the slave holds SDA once the STOP of the abort has ended
        bool holdAfterStop = false;
        uint32_t releaseAfterStop = 0;
        // holdSdaAfterRecoveryStop(): the slave holds SDA again after the STOP of the recovery
        bool holdAfterRecoveryStop = false;
        bool sclHeld = false;
        uint32_t pulses = 0;
        uint32_t stops = 0;
    };
    Model model;

    bool pulledLowByPin(const uint gpio)
    {
        const sim::PinConfig& config = sim::pinConfig(gpio);
        return (config.function == GPIO_FUNC_SIO) && config.output && !sim::pinLevel(gpio);
    }

    // The controller drives SDA low for the STOP after an aborted read
    bool stopping()
    {
        return model.stopPending && (sim::now() < model.stopEndUs);
    }

    // Reply::AbortSdaHeld: the STOP has ended, from now on the slave holds SDA low
    void stopEnded()
    {
        if (model.holdAfterStop)
        {
            model.holdAfterStop = false;
            model.sdaHeld = true;
            model.releaseAfterPulses = model.releaseAfterStop;
        }
    }

    void updateStop()
    {
        if (model.stopPending && !model.sdaHeld && (sim::now() >= model.stopEndUs))
        {
            model.stopPending = false;
            model.stopDetected = true;
            stopEnded();
        }
    }

    uint32_t readRawIntrStat(const uint index)
    {
        updateStop();
        if (model.stopDetected)
        {
            return I2C_IC_RAW_INTR_STAT_STOP_DET_BITS;
        }
        return 0;
    }

    uint32_t readClrStopDet(const uint index)
    {
        updateStop();
        model.stopDetected = false;
        return 0;
    }

    uint32_t readStatus(const uint index)
    {
        updateStop();
        if (model.stopPending)
        {
            return I2C_IC_STATUS_MST_ACTIVITY_BITS;
        }
        return 0;
    }

    i2c_hw_t hw[InstanceCount] = {
        {{0, readRawIntrStat}, {0, readClrStopDet}, {0, readStatus}},
        {{1, readRawIntrStat}, {1, readClrStopDet}, {1, readStatus}},
    };

    QueuedReply nextReply()
    {
        if (model.replies.empty())
        {
            return {sim::i2c::Reply::Ack, 0};
        }
        const QueuedReply reply = model.replies.front();
        model.replies.pop_front();
        return reply;
    }

    uint64_t bitTimeUs(const i2c_inst_t* i2c)
    {
        const uint baudrate = model.baudrate[i2c->index];
        if (baudrate == 0)
        {
            throw std::logic_error("i2c_sim: transfer before i2c_init()");
        }
        return 1000000u / baudrate;
    }

    /**
     * @brief Let the time of bytes bytes and extraBits bits pass; false and the time at the deadline if they do not
     *        fit.
     */
    bool spend(const i2c_inst_t* i2c, const uint64_t bytes, const uint64_t extraBits, const absolute_time_t until)
    {
        const uint64_t end = sim::now() + (((bytes * BitsPerByte) + extraBits) * bitTimeUs(i2c));
        if (end > until)
        {
            sim::runUntil(until);
            return false;
        }
        sim::runUntil(end);
        return true;
    }

    // The controller sends its STOP after the return of the SDK function
    void startStop(const i2c_inst_t* i2c)
    {
        model.stopPending = true;
        model.stopEndUs = sim::now() + bitTimeUs(i2c);
    }

    /**
     * @brief A new START waits for the STOP that is still running; false and the time at the deadline if a slave
     *        holds SDA so that the STOP cannot end.
     */
    bool waitForPendingStop(const absolute_time_t until)
    {
        if (!model.stopPending)
        {
            return true;
        }
        if (model.sdaHeld)
        {
            sim::runUntil(until);
            return false;
        }
        if (sim::now() < model.stopEndUs)
        {
            sim::runUntil(model.stopEndUs);
        }
        updateStop();
        return true;
    }

    /**
     * @brief The write after the bytes: the STOP and the wait for STOP_DET, which the SDK clears
     *        (i2c_write_blocking_internal()).
     */
    bool writeStop(const i2c_inst_t* i2c, const absolute_time_t until)
    {
        if (model.stopDetected)
        {
            // STOP_DET of an earlier STOP: the SDK returns at once and clears it, the own STOP follows
            model.stopDetected = false;
            startStop(i2c);
            return true;
        }
        if (model.sdaHeld)
        {
            sim::runUntil(until);
            return false;
        }
        const bool inTime = spend(i2c, 0, 1, until);
        model.stopDetected = false;
        if (inTime)
        {
            stopEnded();
        }
        return inTime;
    }

    int transfer(i2c_inst_t* i2c, const uint8_t addr, const uint8_t* src, uint8_t* dst, const size_t len,
                 const bool nostop, const absolute_time_t until)
    {
        if ((addr >= 0x80) || (len == 0))
        {
            throw std::logic_error("i2c_sim: invalid parameter for the SDK");
        }
        const bool read = (dst != nullptr);
        sim::i2c::Message message{i2c->index, addr, read, i2c->restart_on_next, false, {}, 0, sim::now(), 0};
        const QueuedReply reply = nextReply();
        const int length = static_cast<int>(len);
        int result = length;
        bool timeout = false;
        bool stop = false;

        if (!waitForPendingStop(until))
        {
            timeout = true;
        }
        else if (reply.reply == sim::i2c::Reply::Stall)
        {
            sim::runUntil(until);
            timeout = true;
        }
        else if ((reply.reply == sim::i2c::Reply::AddressNak) || (reply.reply == sim::i2c::Reply::Abort) ||
                 (reply.reply == sim::i2c::Reply::AbortSdaHeld))
        {
            result = PICO_ERROR_GENERIC;
            if (reply.reply == sim::i2c::Reply::AbortSdaHeld)
            {
                model.holdAfterStop = true;
                model.releaseAfterStop = reply.nakAt;
            }
            timeout = !spend(i2c, 1, 0, until);
            if (!timeout && read)
            {
                // Return at TX_ABRT, the STOP follows
                startStop(i2c);
                stop = !model.sdaHeld;
            }
            else if (!timeout)
            {
                timeout = !writeStop(i2c, until);
                stop = !timeout;
            }
        }
        else if (reply.reply == sim::i2c::Reply::DataNak)
        {
            if (read || (reply.nakAt >= len))
            {
                throw std::logic_error("i2c_sim: data NAK only on a byte that is written");
            }
            result = static_cast<int>(reply.nakAt);
            message.data.assign(src, src + reply.nakAt + 1);
            timeout = !spend(i2c, 2 + reply.nakAt, 0, until);
            if (!timeout)
            {
                timeout = !writeStop(i2c, until);
                stop = !timeout;
            }
        }
        else
        {
            timeout = !spend(i2c, 1 + len, 0, until);
            if (!read)
            {
                message.data.assign(src, src + len);
            }
            else
            {
                for (size_t i = 0; i < len; ++i)
                {
                    uint8_t value = 0;
                    if (!model.readData.empty())
                    {
                        value = model.readData[model.readIndex % model.readData.size()];
                        ++model.readIndex;
                    }
                    dst[i] = value;
                    message.data.push_back(value);
                }
            }
            if (!timeout && !nostop && !read)
            {
                timeout = !writeStop(i2c, until);
                stop = !timeout;
            }
            else if (!timeout && !nostop)
            {
                // The read returns with the last byte before its STOP (i2c_read_blocking_internal()), STOP_DET
                // stays set
                startStop(i2c);
                stop = !model.sdaHeld;
            }
        }

        if (timeout)
        {
            result = PICO_ERROR_TIMEOUT;
        }
        message.stop = stop;
        message.result = result;
        message.endUs = sim::now();
        model.messages.push_back(message);
        i2c->restart_on_next = nostop; // end of both SDK functions, also after an abort
        return result;
    }
} // namespace

i2c_inst_t i2c0_inst = {0, false, &hw[0]};
i2c_inst_t i2c1_inst = {1, false, &hw[1]};

sim_i2c_reg_t::operator uint32_t() const volatile
{
    return read(index);
}

i2c_inst_t* i2c_get_instance(const uint num)
{
    if (num == 0)
    {
        return i2c0;
    }
    return i2c1;
}

i2c_hw_t* i2c_get_hw(i2c_inst_t* i2c)
{
    return i2c->hw;
}

uint i2c_init(i2c_inst_t* i2c, const uint baudrate)
{
    ++model.initCount;
    model.messagesAtInit = model.messages.size();
    model.baudrate[i2c->index] = baudrate;
    model.stopPending = false;
    model.stopDetected = false;
    if (model.connected)
    {
        model.sdaFunctionAtInit = sim::pinConfig(model.sda).function;
        if (model.sdaFunctionAtInit == GPIO_FUNC_SIO)
        {
            ++model.initsWithGpioPins;
        }
    }
    i2c->restart_on_next = false;
    return baudrate;
}

int i2c_write_blocking_until(i2c_inst_t* i2c, const uint8_t addr, const uint8_t* src, const size_t len,
                             const bool nostop, const absolute_time_t until)
{
    return transfer(i2c, addr, src, nullptr, len, nostop, until);
}

int i2c_read_blocking_until(i2c_inst_t* i2c, const uint8_t addr, uint8_t* dst, const size_t len, const bool nostop,
                            const absolute_time_t until)
{
    return transfer(i2c, addr, nullptr, dst, len, nostop, until);
}

namespace sim
{
    namespace i2c
    {
        void reset()
        {
            model = Model{};
            i2c0_inst.restart_on_next = false;
            i2c1_inst.restart_on_next = false;
        }

        void queue(const Reply reply, const uint32_t nakAt)
        {
            model.replies.push_back({reply, nakAt});
        }

        void setReadData(std::vector<uint8_t> data)
        {
            model.readData = std::move(data);
            model.readIndex = 0;
        }

        const std::vector<Message>& messages()
        {
            return model.messages;
        }

        uint32_t initCount()
        {
            return model.initCount;
        }

        uint baudrate(const uint instance)
        {
            return model.baudrate[instance];
        }

        gpio_function_t sdaFunctionAtLastInit()
        {
            return model.sdaFunctionAtInit;
        }

        uint32_t initsWithGpioPins()
        {
            return model.initsWithGpioPins;
        }

        size_t messagesAtLastInit()
        {
            return model.messagesAtInit;
        }

        bool sdaLevel()
        {
            return !model.sdaHeld && !pulledLowByPin(model.sda) && !stopping();
        }

        bool sclLevel()
        {
            return !model.sclHeld && !pulledLowByPin(model.scl);
        }

        void connectLines(const uint sda, const uint scl)
        {
            model.connected = true;
            model.sda = sda;
            model.scl = scl;
            sim::setInputModel(sda, sdaLevel);
            sim::setInputModel(scl, sclLevel);
            sim::onPinDirection(scl,
                                [](const bool output)
                                {
                                    // The clock of a STOP (SDA pulled low by the master) is no recovery pulse
                                    if (output || (sim::pinConfig(model.scl).function != GPIO_FUNC_SIO) ||
                                        sim::pinLevel(model.scl) || pulledLowByPin(model.sda))
                                    {
                                        return;
                                    }
                                    ++model.pulses;
                                    if (model.sdaHeld && (model.pulses >= model.releaseAfterPulses))
                                    {
                                        model.sdaHeld = false;
                                    }
                                });
            sim::onPinDirection(sda,
                                [](const bool output)
                                {
                                    if (!output && (sim::pinConfig(model.sda).function == GPIO_FUNC_SIO) &&
                                        !sim::pinLevel(model.sda) && sclLevel() && !model.sdaHeld)
                                    {
                                        ++model.stops;
                                        if (model.holdAfterRecoveryStop)
                                        {
                                            model.holdAfterRecoveryStop = false;
                                            holdSda(UINT32_MAX);
                                        }
                                    }
                                });
        }

        void holdSda(const uint32_t releaseAfterPulses)
        {
            model.sdaHeld = true;
            model.releaseAfterPulses = releaseAfterPulses;
        }

        void holdSdaAfterRecoveryStop()
        {
            model.holdAfterRecoveryStop = true;
        }

        void holdScl(const bool held)
        {
            model.sclHeld = held;
        }

        uint32_t sclPulses()
        {
            return model.pulses;
        }

        uint32_t stops()
        {
            return model.stops;
        }
    } // namespace i2c
} // namespace sim
