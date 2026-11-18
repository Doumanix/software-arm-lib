/*
 * i2c_sim.cpp - Model of the Pico SDK hardware_i2c for host tests, see hardware/i2c.h
 *
 * A transfer takes 9 bit times per byte (address and data) at the bit rate of i2c_init() and ends at the deadline
 * at the latest. Return values, restart_on_next and the STOP follow i2c_write_blocking_internal() and
 * i2c_read_blocking_internal() of the SDK 2.2.0 (src/rp2_common/hardware_i2c/i2c.c):
 * - The controller ends a message with a STOP (one bit time, SDA low) after an abort and with the STOP flag.
 * - The write waits for STOP_DET and clears it (lines 189-207). A slave that holds SDA prevents the STOP: the write
 *   ends with PICO_ERROR_TIMEOUT at the deadline.
 * - The read returns at an abort (lines 299-312) and with the last byte (lines 309-315) before the STOP: SDA stays
 *   low and IC_STATUS.MST_ACTIVITY set for the STOP (over sim::now()), then STOP_DET is set; the read does not clear
 *   it. A write that finds this old STOP_DET returns at once, before its own STOP.
 * - A new transfer starts after a STOP that is still running; a slave that holds SDA blocks it until the deadline.
 * - Reply::AbortSdaHeld: the STOP of the abort ends normally, then a slave pulls SDA low and keeps it there
 *   (master idle, SDA low: the case of BusError in sblib/src/rp2350/i2c_master.cpp).
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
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
        bool sclHeld = false;
        uint32_t pulses = 0;
        uint32_t stops = 0;
    };
    Model m;

    bool pulledLowByPin(const uint gpio)
    {
        const sim::PinConfig& c = sim::pinConfig(gpio);
        return (c.function == GPIO_FUNC_SIO) && c.output && !sim::pinLevel(gpio);
    }

    // The controller drives SDA low for the STOP after an aborted read
    bool stopping()
    {
        return m.stopPending && (sim::now() < m.stopEndUs);
    }

    // Reply::AbortSdaHeld: the STOP has ended, from now on the slave holds SDA low
    void stopEnded()
    {
        if (m.holdAfterStop)
        {
            m.holdAfterStop = false;
            m.sdaHeld = true;
            m.releaseAfterPulses = m.releaseAfterStop;
        }
    }

    void updateStop()
    {
        if (m.stopPending && !m.sdaHeld && (sim::now() >= m.stopEndUs))
        {
            m.stopPending = false;
            m.stopDetected = true;
            stopEnded();
        }
    }

    uint32_t readRawIntrStat(const uint index)
    {
        updateStop();
        if (m.stopDetected)
        {
            return I2C_IC_RAW_INTR_STAT_STOP_DET_BITS;
        }
        return 0;
    }

    uint32_t readClrStopDet(const uint index)
    {
        updateStop();
        m.stopDetected = false;
        return 0;
    }

    uint32_t readStatus(const uint index)
    {
        updateStop();
        if (m.stopPending)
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
        if (m.replies.empty())
        {
            return {sim::i2c::Reply::Ack, 0};
        }
        const QueuedReply reply = m.replies.front();
        m.replies.pop_front();
        return reply;
    }

    uint64_t bitTimeUs(const i2c_inst_t* i2c)
    {
        const uint baudrate = m.baudrate[i2c->index];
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
        m.stopPending = true;
        m.stopEndUs = sim::now() + bitTimeUs(i2c);
    }

    /**
     * @brief A new START waits for the STOP that is still running; false and the time at the deadline if a slave
     *        holds SDA so that the STOP cannot end.
     */
    bool waitForPendingStop(const absolute_time_t until)
    {
        if (!m.stopPending)
        {
            return true;
        }
        if (m.sdaHeld)
        {
            sim::runUntil(until);
            return false;
        }
        if (sim::now() < m.stopEndUs)
        {
            sim::runUntil(m.stopEndUs);
        }
        updateStop();
        return true;
    }

    /**
     * @brief The write after the bytes: the STOP and the wait for STOP_DET, which the SDK clears (i2c.c lines 196-207).
     */
    bool writeStop(const i2c_inst_t* i2c, const absolute_time_t until)
    {
        if (m.stopDetected)
        {
            // STOP_DET of an earlier STOP: the SDK returns at once and clears it, the own STOP follows
            m.stopDetected = false;
            startStop(i2c);
            return true;
        }
        if (m.sdaHeld)
        {
            sim::runUntil(until);
            return false;
        }
        const bool inTime = spend(i2c, 0, 1, until);
        m.stopDetected = false;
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
                m.holdAfterStop = true;
                m.releaseAfterStop = reply.nakAt;
            }
            timeout = !spend(i2c, 1, 0, until);
            if (!timeout && read)
            {
                // Return at TX_ABRT, the STOP follows
                startStop(i2c);
                stop = !m.sdaHeld;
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
                    if (!m.readData.empty())
                    {
                        value = m.readData[m.readIndex % m.readData.size()];
                        ++m.readIndex;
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
                // The read returns with the last byte before its STOP (i2c.c lines 309-315); STOP_DET stays set
                startStop(i2c);
                stop = !m.sdaHeld;
            }
        }

        if (timeout)
        {
            result = PICO_ERROR_TIMEOUT;
        }
        message.stop = stop;
        message.result = result;
        message.endUs = sim::now();
        m.messages.push_back(message);
        i2c->restart_on_next = nostop; // i2c.c line 241, also after an abort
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
    ++m.initCount;
    m.messagesAtInit = m.messages.size();
    m.baudrate[i2c->index] = baudrate;
    m.stopPending = false;
    m.stopDetected = false;
    if (m.connected)
    {
        m.sdaFunctionAtInit = sim::pinConfig(m.sda).function;
        if (m.sdaFunctionAtInit == GPIO_FUNC_SIO)
        {
            ++m.initsWithGpioPins;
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
            m = Model{};
            i2c0_inst.restart_on_next = false;
            i2c1_inst.restart_on_next = false;
        }

        void queue(const Reply reply, const uint32_t nakAt)
        {
            m.replies.push_back({reply, nakAt});
        }

        void setReadData(std::vector<uint8_t> data)
        {
            m.readData = std::move(data);
            m.readIndex = 0;
        }

        const std::vector<Message>& messages()
        {
            return m.messages;
        }

        uint32_t initCount()
        {
            return m.initCount;
        }

        uint baudrate(const uint instance)
        {
            return m.baudrate[instance];
        }

        gpio_function_t sdaFunctionAtLastInit()
        {
            return m.sdaFunctionAtInit;
        }

        uint32_t initsWithGpioPins()
        {
            return m.initsWithGpioPins;
        }

        size_t messagesAtLastInit()
        {
            return m.messagesAtInit;
        }

        bool sdaLevel()
        {
            return !m.sdaHeld && !pulledLowByPin(m.sda) && !stopping();
        }

        bool sclLevel()
        {
            return !m.sclHeld && !pulledLowByPin(m.scl);
        }

        void connectLines(const uint sda, const uint scl)
        {
            m.connected = true;
            m.sda = sda;
            m.scl = scl;
            sim::setInputModel(sda, sdaLevel);
            sim::setInputModel(scl, sclLevel);
            sim::onPinDirection(scl,
                                [](const bool output)
                                {
                                    // The clock of a STOP (SDA pulled low by the master) is no recovery pulse
                                    if (output || (sim::pinConfig(m.scl).function != GPIO_FUNC_SIO) ||
                                        sim::pinLevel(m.scl) || pulledLowByPin(m.sda))
                                    {
                                        return;
                                    }
                                    ++m.pulses;
                                    if (m.sdaHeld && (m.pulses >= m.releaseAfterPulses))
                                    {
                                        m.sdaHeld = false;
                                    }
                                });
            sim::onPinDirection(sda,
                                [](const bool output)
                                {
                                    if (!output && (sim::pinConfig(m.sda).function == GPIO_FUNC_SIO) &&
                                        !sim::pinLevel(m.sda) && sclLevel() && !m.sdaHeld)
                                    {
                                        ++m.stops;
                                    }
                                });
        }

        void holdSda(const uint32_t releaseAfterPulses)
        {
            m.sdaHeld = true;
            m.releaseAfterPulses = releaseAfterPulses;
        }

        void holdScl(const bool held)
        {
            m.sclHeld = held;
        }

        uint32_t sclPulses()
        {
            return m.pulses;
        }

        uint32_t stops()
        {
            return m.stops;
        }
    } // namespace i2c
} // namespace sim
