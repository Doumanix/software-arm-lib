/*
 * Host tests of the I2C master on the RP2350 (sblib/src/i2c_master.cpp with the transport
 * sblib/src/rp2350/i2c_master.cpp) against the model of the Pico SDK hardware_i2c (sim/hardware/i2c.h).
 *
 * At the end the shared cases of all transports (test/common/i2c_master_cases.h) run against the model: the adapter
 * turns each case into replies and line levels of the model and compares the result with the expectation for the
 * RP2350.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "sblib/i2c_master.h"
#include "sblib/io_pin_names.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"

#include "../../common/i2c_master_cases.h"
#include <cstdint>
#include <string>
#include <vector>
#include <catch.hpp>

using sim::i2c::Reply;

namespace
{
    constexpr uint Sda = PIO_SDA;
    constexpr uint Scl = PIO_SCL;

    /// I2C instance of the test board pins (GPIO 4/5: I2C0 SDA/SCL, SDK hardware/regs/io_bank0.h) and the other one
    constexpr uint BoardI2c = 0;
    constexpr uint OtherI2c = 1;

    /// Bit rates in Hz of the default speed of init(), I2cMasterSpeed::Standard100kHz, and of Fast400kHz
    constexpr uint StandardModeHz = 100000;
    constexpr uint FastModeHz = 400000;

    /// Any 7-bit slave address; the shared cases use their own
    constexpr uint8_t SlaveAddress = 0x44;

    /// Bytes the master sends and bytes the slave sends; the values do not matter, only that they arrive
    constexpr uint8_t WriteBytes[]{0xFD, 0x12};
    constexpr uint8_t ReadBytes[]{0xA1, 0xB2, 0xC3};
    constexpr uint32_t WriteLength = sizeof(WriteBytes);
    constexpr uint32_t ReadLength = sizeof(ReadBytes);
    /// Lengths of writeRead(): one byte to send (e.g. a register number), two bytes to receive
    constexpr uint32_t RegisterLength = 1;
    constexpr uint32_t ValueLength = 2;

    /// Short time limit of the cases with a time limit, the smallest one allowed
    constexpr uint32_t ShortLimitMs = I2cMaster::MIN_TIMEOUT_MS;

    /**
     * Lengths for the time limit in the model: a byte takes 9 bit times (sim/i2c_sim.cpp), 10 us at 100 kHz, and the
     * address is one byte more. These are values of the model, not of the chip.
     *  - 15 bytes to send take 16 * 90 us = 1440 us, less than ShortLimitMs, but with a second deadline of its own the
     *    read would end 1440 us after the first deadline, more than 1 ms late.
     *  - 40 bytes to send take 41 * 90 us = 3690 us, longer than ShortLimitMs.
     */
    constexpr uint32_t LongerThanHalfLimitLength = 15;
    constexpr uint32_t LongerThanLimitLength = 40;

    /// Recovery clock pulses until the slave releases SDA, fewer than RECOVERY_PULSES_MAX
    constexpr uint32_t ReleasePulses = 3;

    /// SDA held by the slave and never released
    constexpr uint32_t Forever = UINT32_MAX;

    struct I2cFixture
    {
        I2cMaster master;

        I2cFixture()
        {
            sim::reset();
            sim::i2c::reset();
            sim::i2c::connectLines(Sda, Scl);
            sim::setBusyWaitAdvance(true);
        }

        const std::vector<sim::i2c::Message>& messages() const
        {
            return sim::i2c::messages();
        }
    };

    std::vector<uint8_t> bytes(const uint8_t* data, const uint32_t length)
    {
        return std::vector<uint8_t>(data, data + length);
    }

    /**
     * @brief The call ended at its time limit: not before, and within 1 ms after it (the busy wait model of the
     *        simulation moves the time on while the code polls it).
     */
    bool endedAtLimit(const uint64_t start, const uint32_t limitMs)
    {
        const uint64_t took = sim::now() - start;
        return (took >= (limitMs * 1000ull)) && (took < ((limitMs + 1) * 1000ull));
    }
} // namespace

TEST_CASE_METHOD(I2cFixture, "I2C init uses the board pins, the bit rate and no internal pulls", "[i2c]")
{
    gpio_set_pulls(Sda, true, false);
    gpio_set_pulls(Scl, true, false);
    REQUIRE_FALSE(master.isInitialized());

    master.init();
    REQUIRE(master.isInitialized());
    REQUIRE(sim::i2c::baudrate(BoardI2c) == StandardModeHz);
    REQUIRE(sim::i2c::baudrate(OtherI2c) == 0);
    for (const uint pin: {Sda, Scl})
    {
        REQUIRE(sim::pinConfig(pin).function == GPIO_FUNC_I2C);
        REQUIRE_FALSE(sim::pinConfig(pin).pullUp);
        REQUIRE_FALSE(sim::pinConfig(pin).pullDown);
    }

    master.init(I2cMasterSpeed::Fast400kHz);
    REQUIRE(sim::i2c::baudrate(BoardI2c) == FastModeHz);
}

TEST_CASE_METHOD(I2cFixture, "I2C write, read and writeRead with a repeated START", "[i2c]")
{
    master.init();
    uint8_t received[ReadLength] = {};
    sim::i2c::setReadData(bytes(ReadBytes, ReadLength));

    REQUIRE(master.write(SlaveAddress, WriteBytes, WriteLength) == I2cMasterResult::Ok);
    REQUIRE(master.read(SlaveAddress, received, ReadLength) == I2cMasterResult::Ok);
    REQUIRE(bytes(received, ReadLength) == bytes(ReadBytes, ReadLength));
    REQUIRE(messages().size() == 2);
    REQUIRE_FALSE(messages()[0].read);
    REQUIRE(messages()[0].address == SlaveAddress);
    REQUIRE(messages()[0].data == bytes(WriteBytes, WriteLength));
    REQUIRE_FALSE(messages()[0].restart);
    REQUIRE(messages()[0].stop);
    REQUIRE(messages()[1].read);
    REQUIRE_FALSE(messages()[1].restart);
    REQUIRE(messages()[1].stop);

    sim::i2c::setReadData(bytes(ReadBytes, ReadLength));
    uint8_t value[ValueLength] = {};
    REQUIRE(master.writeRead(SlaveAddress, WriteBytes, RegisterLength, value, ValueLength) == I2cMasterResult::Ok);
    REQUIRE(bytes(value, ValueLength) == bytes(ReadBytes, ValueLength));
    REQUIRE(messages().size() == 4);
    REQUIRE_FALSE(messages()[2].read);
    REQUIRE_FALSE(messages()[2].stop); // no STOP before the repeated START
    REQUIRE(messages()[3].read);
    REQUIRE(messages()[3].restart); // repeated START
    REQUIRE(messages()[3].stop);

    // The next transfer starts with a START again
    REQUIRE(master.write(SlaveAddress, WriteBytes, RegisterLength) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages()[4].restart);
}

TEST_CASE_METHOD(I2cFixture, "I2C NAK in writeRead: the next transfer starts with a START", "[i2c]")
{
    master.init();
    uint8_t received[ValueLength] = {};

    // The write of writeRead is sent without STOP, the controller sends the STOP after the NAK
    SECTION("address NAK")
    {
        sim::i2c::queue(Reply::AddressNak);
        REQUIRE(master.writeRead(SlaveAddress, WriteBytes, RegisterLength, received, ValueLength) ==
                I2cMasterResult::AddressNak);
    }
    SECTION("data NAK")
    {
        constexpr uint32_t FirstByte = 0;
        sim::i2c::queue(Reply::DataNak, FirstByte);
        REQUIRE(master.writeRead(SlaveAddress, WriteBytes, RegisterLength, received, ValueLength) ==
                I2cMasterResult::DataNak);
    }
    REQUIRE(messages().size() == 1);
    REQUIRE(master.write(SlaveAddress, WriteBytes, RegisterLength) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages()[1].restart);
}

TEST_CASE_METHOD(I2cFixture, "I2C address NAK right after a successful read", "[i2c]")
{
    master.init();
    uint8_t received[ValueLength] = {};

    // The read before returns ahead of its STOP: that STOP sets STOP_DET while the next call runs
    REQUIRE(master.read(SlaveAddress, received, ValueLength) == I2cMasterResult::Ok);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.read(SlaveAddress, received, ValueLength) == I2cMasterResult::AddressNak);

    REQUIRE(master.readWithRetry(SlaveAddress, received, ValueLength) == I2cMasterResult::Ok);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.readWithRetry(SlaveAddress, received, ValueLength) == I2cMasterResult::AddressNak);

    // A write finds the old STOP_DET and returns before its own STOP
    REQUIRE(master.read(SlaveAddress, received, ValueLength) == I2cMasterResult::Ok);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.writeWithRetry(SlaveAddress, WriteBytes, RegisterLength) == I2cMasterResult::AddressNak);

    REQUIRE(messages().size() == 6);
    REQUIRE(sim::i2c::stops() == 0); // no recovery
    REQUIRE(sim::i2c::sclPulses() == 0);
}

TEST_CASE_METHOD(I2cFixture, "I2C time limit per call", "[i2c]")
{
    uint8_t received[ValueLength] = {};

    // The reset of the controller after the time limit keeps the bit rate of init(), here Fast400kHz, which differs
    // from the default bit rate
    master.init(I2cMasterSpeed::Fast400kHz);
    const uint32_t inits = sim::i2c::initCount();
    sim::i2c::queue(Reply::Stall);
    REQUIRE(master.write(SlaveAddress, WriteBytes, RegisterLength) == I2cMasterResult::Timeout);
    REQUIRE(sim::i2c::initCount() != inits);
    REQUIRE(sim::i2c::baudrate(BoardI2c) == FastModeHz);

    // The lengths of the following sections are for the default bit rate
    master.init();

    // One deadline for both parts of writeRead: the write takes more than half the limit, the read stalls
    const uint8_t longWrite[LongerThanHalfLimitLength] = {};
    const uint64_t start = sim::now();
    sim::i2c::queue(Reply::Ack);
    sim::i2c::queue(Reply::Stall);
    REQUIRE(master.writeRead(SlaveAddress, longWrite, LongerThanHalfLimitLength, received, ValueLength,
                             ShortLimitMs) == I2cMasterResult::Timeout);
    REQUIRE(endedAtLimit(start, ShortLimitMs));

    // The time limit in the write of writeRead (sent without STOP): after the reset the next transfer starts with a
    // START, not with a repeated START
    sim::i2c::queue(Reply::Stall);
    REQUIRE(master.writeRead(SlaveAddress, WriteBytes, RegisterLength, received, ValueLength, ShortLimitMs) ==
            I2cMasterResult::Timeout);
    REQUIRE(master.write(SlaveAddress, WriteBytes, RegisterLength) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages().back().restart);

    // A transfer longer than the limit ends at the limit
    const uint8_t tooLongWrite[LongerThanLimitLength] = {};
    const uint64_t startTooLong = sim::now();
    REQUIRE(master.write(SlaveAddress, tooLongWrite, LongerThanLimitLength, ShortLimitMs) == I2cMasterResult::Timeout);
    REQUIRE(endedAtLimit(startTooLong, ShortLimitMs));
}

TEST_CASE_METHOD(I2cFixture, "I2C bus recovery: controller reset with the pins as GPIOs, then the pins back to I2C",
                 "[i2c]")
{
    master.init();
    const uint32_t inits = sim::i2c::initCount();

    SECTION("SDA released after 3 pulses")
    {
        sim::i2c::holdSda(ReleasePulses);
        REQUIRE(master.recoverBus() == I2cMasterResult::Ok);
    }
    SECTION("SDA held after 9 pulses")
    {
        sim::i2c::holdSda(Forever);
        REQUIRE(master.recoverBus() == I2cMasterResult::BusError);
    }
    SECTION("SCL held by a slave")
    {
        sim::i2c::holdSda(Forever);
        sim::i2c::holdScl(true);
        REQUIRE(master.recoverBus(ShortLimitMs) == I2cMasterResult::Timeout);
    }
    SECTION("SDA low again after the STOP")
    {
        // i2c_master.h, recoverBus(): Ok if SDA is high. RP2350 datasheet 12.2.13.1 ends with the STOP (step 2) and
        // does not say what follows it; a slave that pulls SDA low again still blocks the bus.
        sim::i2c::holdSda(ReleasePulses);
        sim::i2c::holdSdaAfterRecoveryStop();
        REQUIRE(master.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(sim::i2c::sclPulses() == ReleasePulses);
        REQUIRE(sim::i2c::stops() == 1);
    }

    // Controller reset while the pins are still GPIOs, then pins back to I2C, open-drain outputs released
    REQUIRE(sim::i2c::initCount() == (inits + 1));
    REQUIRE(sim::i2c::sdaFunctionAtLastInit() == GPIO_FUNC_SIO);
    for (const uint pin: {Sda, Scl})
    {
        REQUIRE(sim::pinConfig(pin).function == GPIO_FUNC_I2C);
        REQUIRE_FALSE(sim::pinConfig(pin).output);
    }
}

namespace
{
    namespace cases = i2c_master_cases;

    /**
     * @brief Replies of the model to the SDK calls of one transfer attempt (one call, writeRead: write and read).
     */
    void queueAttempt(const cases::Case& sharedCase, const cases::Bus bus)
    {
        const bool twoParts = (sharedCase.call == cases::Call::WriteRead);
        if ((bus == cases::Bus::Ack) && twoParts)
        {
            sim::i2c::queue(Reply::Ack);
            sim::i2c::queue(Reply::Ack);
        }
        else if (bus == cases::Bus::Ack)
        {
            sim::i2c::queue(Reply::Ack);
        }
        else if (bus == cases::Bus::AddressNak)
        {
            sim::i2c::queue(Reply::AddressNak);
        }
        else if (bus == cases::Bus::ReadAddressNak)
        {
            sim::i2c::queue(Reply::Ack);
            sim::i2c::queue(Reply::AddressNak);
        }
        else if (bus == cases::Bus::DataNak)
        {
            sim::i2c::queue(Reply::DataNak, sharedCase.nakAt);
        }
        else if (bus == cases::Bus::SclStretched)
        {
            sim::i2c::queue(Reply::Stall);
        }
        else if (bus == cases::Bus::SclStretchedRead)
        {
            sim::i2c::queue(Reply::Ack);
            sim::i2c::queue(Reply::Stall);
        }
        else if (bus == cases::Bus::ArbitrationLost)
        {
            // The SDK reports ARB_LOST with the same value as an address NAK, the model as Abort
            sim::i2c::queue(Reply::Abort);
        }
        else if (bus == cases::Bus::BusError)
        {
            // Abort, and after its STOP the slave holds SDA (sdaReleasedAfter recovery pulses, 0: never)
            uint32_t releaseAfter = sharedCase.sdaReleasedAfter;
            if (releaseAfter == 0)
            {
                releaseAfter = cases::NEVER;
            }
            sim::i2c::queue(Reply::AbortSdaHeld, releaseAfter);
        }
        else
        {
            // A busy bus has no counterpart in the model; the catalog marks it not mappable
            FAIL("case \"" << sharedCase.name << "\": bus behaviour not mappable on the RP2350 model");
        }
    }

    /**
     * @brief Run a shared case against the model.
     *
     * @details A slave that holds SDA (sdaReleasedAfter) holds it from the start of the call, in the transfers too;
     *          with Bus::BusError only from the end of the STOP of that transfer on. Recovery runs are the resets of
     *          the controller while the pins are GPIOs (recoverBus() resets the controller before it gives the pins
     *          back). The busy wait model moves the time on while the code polls.
     */
    cases::Observed runRpCase(I2cMaster& master, const cases::Case& sharedCase)
    {
        if (sharedCase.initialized)
        {
            master.init();
        }
        sim::i2c::setReadData(std::vector<uint8_t>(cases::RX_BYTES, cases::RX_BYTES + sizeof(cases::RX_BYTES)));
        bool busError = false;
        for (const cases::Bus bus: sharedCase.attempts)
        {
            if (bus == cases::Bus::BusError)
            {
                busError = true;
            }
        }
        if ((sharedCase.sdaReleasedAfter != 0) && !busError)
        {
            sim::i2c::holdSda(sharedCase.sdaReleasedAfter);
        }
        sim::i2c::holdScl(sharedCase.sclHeld);
        for (const cases::Bus bus: sharedCase.attempts)
        {
            if (bus == cases::Bus::None)
            {
                break;
            }
            queueAttempt(sharedCase, bus);
        }

        uint8_t received[sizeof(cases::RX_BYTES)]{};
        cases::Observed observed{};
        const uint32_t resets = sim::i2c::initsWithGpioPins();
        const uint32_t inits = sim::i2c::initCount();
        const uint64_t start = sim::now();
        observed.result = cases::callMaster(master, sharedCase, received);
        observed.endedAtLimit = endedAtLimit(start, sharedCase.timeoutMs);

        const std::vector<sim::i2c::Message>& sent = sim::i2c::messages();
        for (const auto& message: sent)
        {
            if (message.restart)
            {
                observed.repeatedStart = true;
            }
            else
            {
                ++observed.attempts;
            }
        }
        if (sharedCase.call == cases::Call::RecoverBus)
        {
            observed.stop = (sim::i2c::stops() > 0);
        }
        else
        {
            observed.stop = !sent.empty() && sent.back().stop;
        }
        observed.recoveries = sim::i2c::initsWithGpioPins() - resets;
        // A reset of the controller in this call, with the pins at I2C (not the one of recoverBus()) and no transfer
        // after it
        observed.resetAtEnd = (sim::i2c::initCount() != inits) && !sent.empty() &&
                              (sim::i2c::messagesAtLastInit() == sent.size()) &&
                              (sim::i2c::sdaFunctionAtLastInit() == GPIO_FUNC_I2C);
        observed.pulses = sim::i2c::sclPulses();
        observed.received = cases::receivedAll(received, sharedCase.rxLength);
        return observed;
    }
} // namespace

TEST_CASE_METHOD(I2cFixture, "I2C shared cases on the RP2350 model", "[i2c][i2c_shared]")
{
    for (const auto& sharedCase: i2c_master_cases::CASES)
    {
        DYNAMIC_SECTION(sharedCase.name)
        {
            if (!sharedCase.rp().mapped)
            {
                // The catalog gives the reason why the model cannot show the case
                INFO("case \"" << sharedCase.name << "\": " << sharedCase.rp().source);
                REQUIRE(std::string(sharedCase.rp().source).rfind("not mappable: ", 0) == 0);
            }
            else
            {
                i2c_master_cases::requireExpected(sharedCase, sharedCase.rp(), runRpCase(master, sharedCase));
            }
        }
    }
}
