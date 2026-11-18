/*
 * i2c_sim.cpp - Model of the Pico SDK hardware_i2c for host tests, see hardware/i2c.h
 *
 * A transfer takes 9 bit times per byte (address and data) at the bit rate of i2c_init() and ends at the deadline
 * at the latest. Return values and restart_on_next as i2c_write_blocking_internal() and
 * i2c_read_blocking_internal() of the SDK 2.2.0 (src/rp2_common/hardware_i2c/i2c.c).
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
    // The controller is idle after every transfer: STOP detected
    uint32_t readRawIntrStat(const uint index)
    {
        return I2C_IC_RAW_INTR_STAT_STOP_DET_BITS;
    }

    uint32_t readClrStopDet(const uint index)
    {
        return 0;
    }

    i2c_hw_t hw[2] = {
        {{0, readRawIntrStat}, {0, readClrStopDet}},
        {{1, readRawIntrStat}, {1, readClrStopDet}},
    };
} // namespace

i2c_inst_t i2c0_inst = {0, false, &hw[0]};
i2c_inst_t i2c1_inst = {1, false, &hw[1]};

sim_i2c_reg_t::operator uint32_t() const volatile
{
    return read(index);
}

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

        bool connected = false;
        uint sda = 0;
        uint scl = 0;
        bool sdaHeld = false;
        uint32_t releaseAfterPulses = 0;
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

    uint64_t byteTimeUs(const i2c_inst_t* i2c)
    {
        const uint baudrate = m.baudrate[i2c->index];
        if (baudrate == 0)
        {
            throw std::logic_error("i2c_sim: transfer before i2c_init()");
        }
        return (static_cast<uint64_t>(BitsPerByte) * 1000000u) / baudrate;
    }

    /**
     * @brief Let the time of bytes bytes pass; false and the time at the deadline if they do not fit.
     */
    bool spend(const i2c_inst_t* i2c, const uint64_t bytes, const absolute_time_t until)
    {
        const uint64_t end = sim::now() + (bytes * byteTimeUs(i2c));
        if (end > until)
        {
            sim::runUntil(until);
            return false;
        }
        sim::runUntil(end);
        return true;
    }

    int transfer(i2c_inst_t* i2c, const uint8_t addr, const uint8_t* src, uint8_t* dst, const size_t len,
                 const bool nostop, const absolute_time_t until)
    {
        if ((addr >= 0x80) || (len == 0))
        {
            throw std::logic_error("i2c_sim: invalid parameter for the SDK");
        }
        sim::i2c::Message message{i2c->index, addr, dst != nullptr, i2c->restart_on_next, false, {}, 0, sim::now(),
                                  0};
        const QueuedReply reply = nextReply();
        const int length = static_cast<int>(len);
        int result = length;
        bool timeout = false;

        if (reply.reply == sim::i2c::Reply::Stall)
        {
            sim::runUntil(until);
            timeout = true;
        }
        else if ((reply.reply == sim::i2c::Reply::AddressNak) || (reply.reply == sim::i2c::Reply::Abort))
        {
            timeout = !spend(i2c, 1, until);
            result = PICO_ERROR_GENERIC;
        }
        else if (reply.reply == sim::i2c::Reply::DataNak)
        {
            if ((dst != nullptr) || (reply.nakAt >= len))
            {
                throw std::logic_error("i2c_sim: data NAK only on a byte that is written");
            }
            timeout = !spend(i2c, 2 + reply.nakAt, until);
            message.data.assign(src, src + reply.nakAt + 1);
            result = static_cast<int>(reply.nakAt);
        }
        else
        {
            timeout = !spend(i2c, 1 + len, until);
            if (src != nullptr)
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
        }

        if (timeout)
        {
            result = PICO_ERROR_TIMEOUT;
        }
        else
        {
            // The controller sends a STOP after an abort (i2c.c line 211) and with the STOP flag of the last byte
            message.stop = (result != length) || !nostop;
        }
        message.result = result;
        message.endUs = sim::now();
        m.messages.push_back(message);
        i2c->restart_on_next = nostop; // i2c.c line 241, also after an abort
        return result;
    }
} // namespace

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
    m.baudrate[i2c->index] = baudrate;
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

        bool sdaLevel()
        {
            return !m.sdaHeld && !pulledLowByPin(m.sda);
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
