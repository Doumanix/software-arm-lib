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
    constexpr uint8_t Address = 0x44;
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
    REQUIRE(sim::i2c::baudrate(0) == 100000); // GPIO4/5: I2C0
    REQUIRE(sim::i2c::baudrate(1) == 0);
    for (const uint pin: {Sda, Scl})
    {
        REQUIRE(sim::pinConfig(pin).function == GPIO_FUNC_I2C);
        REQUIRE_FALSE(sim::pinConfig(pin).pullUp);
        REQUIRE_FALSE(sim::pinConfig(pin).pullDown);
    }

    master.init(I2cMasterSpeed::Fast400kHz);
    REQUIRE(sim::i2c::baudrate(0) == 400000);
}

TEST_CASE_METHOD(I2cFixture, "I2C write, read and writeRead with a repeated START", "[i2c]")
{
    master.init();
    const uint8_t tx[] = {0xFD, 0x12};
    uint8_t rx[3] = {};
    sim::i2c::setReadData({0xA1, 0xB2, 0xC3});

    REQUIRE(master.write(Address, tx, 2) == I2cMasterResult::Ok);
    REQUIRE(master.read(Address, rx, 3) == I2cMasterResult::Ok);
    REQUIRE(bytes(rx, 3) == std::vector<uint8_t>{0xA1, 0xB2, 0xC3});
    REQUIRE(messages().size() == 2);
    REQUIRE_FALSE(messages()[0].read);
    REQUIRE(messages()[0].address == Address);
    REQUIRE(messages()[0].data == bytes(tx, 2));
    REQUIRE_FALSE(messages()[0].restart);
    REQUIRE(messages()[0].stop);
    REQUIRE(messages()[1].read);
    REQUIRE_FALSE(messages()[1].restart);
    REQUIRE(messages()[1].stop);

    sim::i2c::setReadData({0x55, 0x66});
    REQUIRE(master.writeRead(Address, tx, 1, rx, 2) == I2cMasterResult::Ok);
    REQUIRE(bytes(rx, 2) == std::vector<uint8_t>{0x55, 0x66});
    REQUIRE(messages().size() == 4);
    REQUIRE_FALSE(messages()[2].read);
    REQUIRE_FALSE(messages()[2].stop); // no STOP before the repeated START
    REQUIRE(messages()[3].read);
    REQUIRE(messages()[3].restart); // repeated START
    REQUIRE(messages()[3].stop);

    // The next transfer starts with a START again
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages()[4].restart);
}

TEST_CASE_METHOD(I2cFixture, "I2C address NAK", "[i2c]")
{
    master.init();
    const uint8_t tx[] = {0x01};
    uint8_t rx[2] = {};

    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::AddressNak);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::AddressNak);
    REQUIRE(messages().size() == 2);
    REQUIRE(messages()[1].stop);

    // writeRead: no read after the NAK, and the next transfer starts with a START (no repeated START)
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.writeRead(Address, tx, 1, rx, 2) == I2cMasterResult::AddressNak);
    REQUIRE(messages().size() == 3);
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages()[3].restart);
}

TEST_CASE_METHOD(I2cFixture, "I2C data NAK", "[i2c]")
{
    master.init();
    const uint8_t tx[] = {0x01, 0x02, 0x03};
    uint8_t rx[2] = {};

    sim::i2c::queue(Reply::DataNak, 1);
    REQUIRE(master.write(Address, tx, 3) == I2cMasterResult::DataNak);
    sim::i2c::queue(Reply::DataNak, 0);
    REQUIRE(master.write(Address, tx, 3) == I2cMasterResult::DataNak);

    sim::i2c::queue(Reply::DataNak, 0);
    REQUIRE(master.writeRead(Address, tx, 1, rx, 2) == I2cMasterResult::DataNak);
    REQUIRE(messages().size() == 3);
    REQUIRE(messages()[2].stop);
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages()[3].restart);
}

TEST_CASE_METHOD(I2cFixture, "I2C read with address NAK: SDA is read after the STOP", "[i2c]")
{
    master.init();
    uint8_t rx[2] = {};

    // The SDK read returns before the STOP of the controller (SDA low for one bit time)
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::AddressNak);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.readWithRetry(Address, rx, 2) == I2cMasterResult::AddressNak);
    REQUIRE(messages().size() == 2);
    REQUIRE(messages()[1].stop);
    REQUIRE(sim::i2c::stops() == 0); // no recovery
    REQUIRE(sim::i2c::sclPulses() == 0);

    // writeRead: NAK of the address in the read part
    const uint8_t tx[] = {0x01};
    sim::i2c::queue(Reply::Ack);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.writeReadWithRetry(Address, tx, 1, rx, 2) == I2cMasterResult::AddressNak);
    REQUIRE(messages().size() == 4);
    REQUIRE(sim::i2c::stops() == 0);
}

TEST_CASE_METHOD(I2cFixture, "I2C address NAK right after a successful read", "[i2c]")
{
    master.init();
    uint8_t rx[2] = {};
    const uint8_t tx[] = {0x01};

    // The read before returns ahead of its STOP: that STOP sets STOP_DET while the next call runs
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::Ok);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::AddressNak);

    REQUIRE(master.readWithRetry(Address, rx, 2) == I2cMasterResult::Ok);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.readWithRetry(Address, rx, 2) == I2cMasterResult::AddressNak);

    // A write finds the old STOP_DET and returns before its own STOP
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::Ok);
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.writeWithRetry(Address, tx, 1) == I2cMasterResult::AddressNak);

    REQUIRE(messages().size() == 6);
    REQUIRE(sim::i2c::stops() == 0); // no recovery
    REQUIRE(sim::i2c::sclPulses() == 0);
}

TEST_CASE_METHOD(I2cFixture, "I2C abort without NAK (arbitration lost) and a held SDA", "[i2c]")
{
    master.init();
    const uint8_t tx[] = {0x01};
    uint8_t rx[2] = {};

    // The SDK reports ARB_LOST like an address NAK (PICO_ERROR_GENERIC)
    sim::i2c::queue(Reply::Abort);
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::AddressNak);

    // A slave holds SDA after the abort: no STOP, the call ends at its time limit and the controller is reset
    sim::i2c::holdSda(Forever);
    uint32_t inits = sim::i2c::initCount();
    uint64_t start = sim::now();
    sim::i2c::queue(Reply::Abort);
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::Timeout);
    REQUIRE(endedAtLimit(start, I2cMaster::DefaultTimeoutMs));
    REQUIRE(sim::i2c::initCount() == (inits + 1));

    // The same on a read: the driver waits for STOP_DET up to the time limit
    inits = sim::i2c::initCount();
    start = sim::now();
    sim::i2c::queue(Reply::AddressNak);
    REQUIRE(master.read(Address, rx, 2) == I2cMasterResult::Timeout);
    REQUIRE(endedAtLimit(start, I2cMaster::DefaultTimeoutMs));
    REQUIRE(sim::i2c::initCount() == (inits + 1));
}

TEST_CASE_METHOD(I2cFixture, "I2C time limit per call", "[i2c]")
{
    master.init();
    const uint8_t tx[] = {0x01};
    uint8_t rx[2] = {};

    for (const uint32_t limit: {I2cMaster::DefaultTimeoutMs, I2cMaster::MinTimeoutMs, 25u})
    {
        const uint32_t inits = sim::i2c::initCount();
        const uint64_t start = sim::now();
        sim::i2c::queue(Reply::Stall);
        REQUIRE(master.write(Address, tx, 1, limit) == I2cMasterResult::Timeout);
        REQUIRE(endedAtLimit(start, limit));
        REQUIRE(sim::i2c::initCount() == (inits + 1)); // controller reset to idle
        REQUIRE(sim::i2c::baudrate(0) == 100000);
    }

    // One deadline for both parts of writeRead: 10 bytes take 990 us at 100 kHz, the read stalls
    const uint8_t longTx[10] = {};
    const uint64_t start = sim::now();
    sim::i2c::queue(Reply::Ack);
    sim::i2c::queue(Reply::Stall);
    REQUIRE(master.writeRead(Address, longTx, 10, rx, 2, 2) == I2cMasterResult::Timeout);
    REQUIRE(endedAtLimit(start, 2));

    // The time limit in the write of writeRead (sent without STOP): after the reset the next transfer starts with a
    // START, not with a repeated START
    sim::i2c::queue(Reply::Stall);
    REQUIRE(master.writeRead(Address, tx, 1, rx, 2, 2) == I2cMasterResult::Timeout);
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::Ok);
    REQUIRE_FALSE(messages().back().restart);

    // A transfer longer than the limit ends at the limit
    const uint8_t manyTx[40] = {};
    const uint64_t startLong = sim::now();
    REQUIRE(master.write(Address, manyTx, 40, 2) == I2cMasterResult::Timeout);
    REQUIRE(endedAtLimit(startLong, 2));

    REQUIRE(master.write(Address, tx, 1, I2cMaster::MinTimeoutMs - 1) == I2cMasterResult::InvalidParameter);
}

TEST_CASE_METHOD(I2cFixture, "I2C bus recovery: 9 clock pulses at most, then a STOP", "[i2c]")
{
    master.init();

    SECTION("SDA released after 3 pulses")
    {
        sim::i2c::holdSda(3);
        const uint32_t inits = sim::i2c::initCount();
        REQUIRE(master.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(sim::i2c::sclPulses() == 3);
        REQUIRE(sim::i2c::stops() == 1);
        REQUIRE(sim::i2c::initCount() == (inits + 1));
    }
    SECTION("SDA released after the 9th pulse")
    {
        sim::i2c::holdSda(9);
        REQUIRE(master.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(sim::i2c::sclPulses() == 9);
        REQUIRE(sim::i2c::stops() == 1);
    }
    SECTION("SDA free: only the STOP")
    {
        REQUIRE(master.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(sim::i2c::sclPulses() == 0);
        REQUIRE(sim::i2c::stops() == 1);
    }
    SECTION("SDA held after 9 pulses")
    {
        sim::i2c::holdSda(Forever);
        REQUIRE(master.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(sim::i2c::sclPulses() == 9);
        REQUIRE(sim::i2c::stops() == 0);
    }
    SECTION("SCL held by a slave")
    {
        sim::i2c::holdSda(Forever);
        sim::i2c::holdScl(true);
        const uint64_t start = sim::now();
        REQUIRE(master.recoverBus(5) == I2cMasterResult::Timeout);
        REQUIRE(sim::i2c::sclPulses() == 0);
        REQUIRE(endedAtLimit(start, 5));
    }

    // Controller reset while the pins are still GPIOs, then pins back to I2C, open-drain outputs released
    REQUIRE(sim::i2c::sdaFunctionAtLastInit() == GPIO_FUNC_SIO);
    for (const uint pin: {Sda, Scl})
    {
        REQUIRE(sim::pinConfig(pin).function == GPIO_FUNC_I2C);
        REQUIRE_FALSE(sim::pinConfig(pin).output);
    }
}

TEST_CASE_METHOD(I2cFixture, "I2C error handling: recovery and exactly one more attempt", "[i2c]")
{
    master.init();
    const uint8_t tx[] = {0x01, 0x02};
    uint8_t rx[2] = {};

    SECTION("Timeout, then success")
    {
        sim::i2c::queue(Reply::Stall);
        REQUIRE(master.writeWithRetry(Address, tx, 2) == I2cMasterResult::Ok);
        REQUIRE(messages().size() == 2);
        REQUIRE(sim::i2c::stops() == 1); // recovery
    }
    SECTION("Timeout twice: no third attempt")
    {
        sim::i2c::queue(Reply::Stall);
        sim::i2c::queue(Reply::Stall);
        REQUIRE(master.readWithRetry(Address, rx, 2) == I2cMasterResult::Timeout);
        REQUIRE(messages().size() == 2);
    }
    SECTION("Abort with a held SDA: timeout, recovery frees SDA, then success")
    {
        sim::i2c::holdSda(2);
        sim::i2c::queue(Reply::Abort);
        REQUIRE(master.writeReadWithRetry(Address, tx, 2, rx, 2) == I2cMasterResult::Ok);
        REQUIRE(sim::i2c::sclPulses() == 2);
        REQUIRE(sim::i2c::stops() == 1);
        REQUIRE(messages().size() == 3); // failed write, then write and read
    }
    SECTION("Address NAK: no further attempt, no recovery")
    {
        sim::i2c::queue(Reply::AddressNak);
        REQUIRE(master.writeWithRetry(Address, tx, 2) == I2cMasterResult::AddressNak);
        REQUIRE(messages().size() == 1);
        REQUIRE(sim::i2c::stops() == 0);
    }
    SECTION("Data NAK: no further attempt, no recovery")
    {
        sim::i2c::queue(Reply::DataNak, 1);
        REQUIRE(master.writeWithRetry(Address, tx, 2) == I2cMasterResult::DataNak);
        REQUIRE(messages().size() == 1);
        REQUIRE(sim::i2c::stops() == 0);
    }
}

TEST_CASE_METHOD(I2cFixture, "I2C invalid parameters", "[i2c]")
{
    const uint8_t tx[] = {0x01};
    uint8_t rx[1] = {};

    // Not initialized
    REQUIRE(master.write(Address, tx, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.readWithRetry(Address, rx, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.recoverBus() == I2cMasterResult::InvalidParameter);

    master.init();
    REQUIRE(master.write(0x80, tx, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.write(Address, nullptr, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.write(Address, tx, 0) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.read(Address, nullptr, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.read(Address, rx, 0) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.writeRead(Address, tx, 0, rx, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.writeRead(Address, tx, 1, nullptr, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.writeWithRetry(0x80, tx, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.writeReadWithRetry(Address, tx, 1, rx, 1, 1) == I2cMasterResult::InvalidParameter);
    REQUIRE(master.recoverBus(1) == I2cMasterResult::InvalidParameter);
    REQUIRE(messages().empty());
    REQUIRE(sim::i2c::stops() == 0);

    REQUIRE(master.write(0x7F, tx, 1) == I2cMasterResult::Ok);
}

namespace
{
    namespace cases = i2c_master_cases;

    /**
     * @brief Replies of the model to the SDK calls of one transfer attempt (one call, writeRead: write and read).
     */
    void queueAttempt(const cases::Case& c, const cases::Bus bus)
    {
        const bool twoParts = (c.call == cases::Call::WriteRead);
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
            sim::i2c::queue(Reply::DataNak, c.nakAt);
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
            uint32_t releaseAfter = c.sdaReleasedAfter;
            if (releaseAfter == 0)
            {
                releaseAfter = cases::Never;
            }
            sim::i2c::queue(Reply::AbortSdaHeld, releaseAfter);
        }
        else
        {
            // A busy bus has no counterpart in the model; the catalog marks it not mappable
            FAIL("case \"" << c.name << "\": bus behaviour not mappable on the RP2350 model");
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
    cases::Observed runRpCase(I2cMaster& master, const cases::Case& c)
    {
        if (c.initialized)
        {
            master.init();
        }
        sim::i2c::setReadData(std::vector<uint8_t>(cases::RxBytes, cases::RxBytes + sizeof(cases::RxBytes)));
        bool busError = false;
        for (const cases::Bus bus: c.attempts)
        {
            if (bus == cases::Bus::BusError)
            {
                busError = true;
            }
        }
        if ((c.sdaReleasedAfter != 0) && !busError)
        {
            sim::i2c::holdSda(c.sdaReleasedAfter);
        }
        sim::i2c::holdScl(c.sclHeld);
        for (const cases::Bus bus: c.attempts)
        {
            if (bus == cases::Bus::None)
            {
                break;
            }
            queueAttempt(c, bus);
        }

        uint8_t rx[sizeof(cases::RxBytes)]{};
        cases::Observed observed{};
        const uint32_t resets = sim::i2c::initsWithGpioPins();
        const uint32_t inits = sim::i2c::initCount();
        const uint64_t start = sim::now();
        observed.result = cases::callMaster(master, c, rx);
        observed.endedAtLimit = endedAtLimit(start, c.timeoutMs);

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
        if (c.call == cases::Call::RecoverBus)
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
        observed.received = cases::receivedAll(rx, c.rxLength);
        return observed;
    }
} // namespace

TEST_CASE_METHOD(I2cFixture, "I2C shared cases on the RP2350 model", "[i2c][i2c_shared]")
{
    for (const auto& c: i2c_master_cases::Cases)
    {
        DYNAMIC_SECTION(c.name)
        {
            if (!c.rp.mapped)
            {
                // The catalog gives the reason why the model cannot show the case
                INFO("case \"" << c.name << "\": " << c.rp.source);
                REQUIRE(std::string(c.rp.source).rfind("not mappable: ", 0) == 0);
            }
            else
            {
                i2c_master_cases::requireExpected(c, c.rp, runRpCase(master, c));
            }
        }
    }
}
