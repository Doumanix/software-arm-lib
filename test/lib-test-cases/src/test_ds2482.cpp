/**
 * Unit tests of the error paths of OneWireDS2482 (sblib/src/i2c/ds2482.cpp) with the host model of the I2C controller
 *
 * A failed I2C access gives a defined value and DS2482_ERROR_I2C in getError(), and waitOnBusy() ends at the first
 * failed access (with the retry of the I2C master) instead of reading the status up to 1000 times. The failures are
 * played by the model: the address is not acknowledged (Table 236 0x20) or the access stalls (SCL held, time limit).
 *
 * Simulated time: the model advances millis() before each presented state (setMillisPerState) and when it stalls
 * (setMillisPerStall). The time the driver sees depends on the scenario only.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/i2c/ds2482.h"
#include "sblib/i2c_master.h"
#include "sblib/platform.h"
#include "sblib/timer.h"
#include "i2c_bus_model.h"
#include <catch.hpp>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t PinScl = 1u << 4;
    constexpr uint32_t PinSda = 1u << 5;

    // Time limit of the accesses in ds2482.cpp (I2cTimeoutMs); a stall advances the time by one millisecond more, so
    // the access times out at the first check
    constexpr uint32_t I2cTimeoutMs = I2cMaster::DefaultTimeoutMs;
    constexpr uint32_t StallMs = I2cTimeoutMs + 1;

    // Upper bound of waitOnBusy() after the start of a failed access, given in ds2482.cpp: 3 * (10 + 1) ms
    constexpr uint32_t FailedAccessUpperBoundMs = 33;

    // Status register read: write 0xE1 0xF0, repeated START, read 1 byte (status 'value')
    std::vector<I2cModelStep> statusRead(const uint8_t value)
    {
        return {{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0}, {0x58, value}};
    }
    const std::vector<std::string> StatusReadBus{"S",          "08:ADDR 30", "18:TX E1", "28:TX F0",
                                                 "28:Sr",      "10:ADDR 31", "40:NACK",  "58:P"};

    // Status register read: SLA+W not acknowledged
    const std::vector<I2cModelStep> NakSteps{{0x08, 0}, {0x20, 0}};
    const std::vector<std::string> NakBus{"S", "08:ADDR 30", "20:P"};

    // Status register read: START sent, then no further state (SCL held); the I2C master times out, recovers the bus
    // (SDA is free, no pulse) and tries once more with the same result
    const std::vector<I2cModelStep> StallSteps{{0x08, 0}, {I2cModelStall, 0}, {0x08, 0}, {I2cModelStall, 0}};

    void append(std::vector<I2cModelStep>& steps, const std::vector<I2cModelStep>& more, const size_t times = 1)
    {
        for (size_t i = 0; i < times; ++i)
        {
            steps.insert(steps.end(), more.begin(), more.end());
        }
    }

    struct Run
    {
        std::vector<std::string> bus;
        size_t stepsUsed = 0;
        bool overrun = false;
        uint32_t elapsedMs = 0;
        uint8_t error = 0;
        uint8_t result = 0;
    };

    enum class Call : uint8_t
    {
        WaitOnBusy,
        ReadStatus,
        ReadData,
        ReadConfig,
        WireWriteByte,
        SetActivePullup,
    };

    Run run(const std::vector<I2cModelStep>& steps, const Call call)
    {
        I2cBusModel::resetRegisters();
        LPC_GPIO0->DATA = PinScl | PinSda;
        LPC_GPIO0->DIR = 0;
        i2cMaster.init();

        OneWireDS2482 bridge(0);
        I2cBusModel model(steps);
        model.setMillisPerState(1);
        model.setMillisPerStall(StallMs);
        const uint32_t start = 0xFFFFFF00u;
        setMillis(start);
        model.start();
        Run r;
        switch (call)
        {
        case Call::WaitOnBusy:
            r.result = bridge.waitOnBusy();
            break;
        case Call::ReadStatus:
            r.result = bridge.readStatus();
            break;
        case Call::ReadData:
            r.result = bridge.readData();
            break;
        case Call::ReadConfig:
            r.result = bridge.readConfig();
            break;
        case Call::WireWriteByte:
            bridge.wireWriteByte(0xCC);
            break;
        case Call::SetActivePullup:
            bridge.setActivePullup();
            break;
        }
        r.elapsedMs = millis() - start;
        const bool idle = model.waitIdle();
        model.stop();
        REQUIRE(idle);
        r.bus = model.busActions();
        r.stepsUsed = model.stepsUsed();
        r.overrun = model.overrun();
        r.error = bridge.getError();
        return r;
    }
} // namespace

TEST_CASE("I2C DS2482 waitOnBusy polls the status until the busy bit is clear", "[i2c][ds2482]")
{
    // Busy twice, then not busy with the presence bit (PPD) set: the status read is the same three times
    std::vector<I2cModelStep> steps = statusRead(DS2482_STATUS_BUSY);
    append(steps, statusRead(DS2482_STATUS_BUSY));
    append(steps, statusRead(DS2482_STATUS_PPD));

    const Run r = run(steps, Call::WaitOnBusy);

    REQUIRE(r.result == DS2482_STATUS_PPD);
    REQUIRE(r.error == 0);
    REQUIRE(r.stepsUsed == steps.size());
    REQUIRE_FALSE(r.overrun);
    std::vector<std::string> expected;
    for (int i = 0; i < 3; ++i)
    {
        expected.insert(expected.end(), StatusReadBus.begin(), StatusReadBus.end());
    }
    REQUIRE(r.bus == expected);
}

TEST_CASE("I2C DS2482 reads give 0xFF and DS2482_ERROR_I2C if the address is not acknowledged", "[i2c][ds2482]")
{
    const Call call = GENERATE(Call::ReadStatus, Call::ReadData, Call::ReadConfig);

    const Run r = run(NakSteps, call);

    REQUIRE(r.result == 0xFF);
    REQUIRE(r.error == DS2482_ERROR_I2C);
    REQUIRE(r.stepsUsed == NakSteps.size());
    REQUIRE_FALSE(r.overrun);
    REQUIRE(r.bus == NakBus);
}

TEST_CASE("I2C DS2482 read gives 0xFF and DS2482_ERROR_I2C if the access stalls", "[i2c][ds2482]")
{
    const Run r = run(StallSteps, Call::ReadStatus);

    REQUIRE(r.result == 0xFF);
    REQUIRE(r.error == DS2482_ERROR_I2C);
    REQUIRE(r.stepsUsed == StallSteps.size());
    REQUIRE_FALSE(r.overrun);
}

TEST_CASE("I2C DS2482 waitOnBusy ends at the first access that is not acknowledged", "[i2c][ds2482]")
{
    // The failed access, then more status reads that a loop going on would use
    std::vector<I2cModelStep> steps = NakSteps;
    append(steps, statusRead(DS2482_STATUS_BUSY), 5);

    const Run r = run(steps, Call::WaitOnBusy);

    // No flag set: neither presence nor short nor a bit read
    REQUIRE(r.result == 0x00);
    REQUIRE(r.error == DS2482_ERROR_I2C);
    REQUIRE(r.stepsUsed == NakSteps.size());
    REQUIRE_FALSE(r.overrun);
    REQUIRE(r.bus == NakBus);
    // Two states (START, NOT ACK) of 1 ms each
    REQUIRE(r.elapsedMs == 2);
}

TEST_CASE("I2C DS2482 waitOnBusy ends at the first access that stalls", "[i2c][ds2482]")
{
    // The access that stalls twice (time limit, bus recovery, time limit), then more status reads
    std::vector<I2cModelStep> steps = StallSteps;
    append(steps, statusRead(DS2482_STATUS_BUSY), 5);

    const Run r = run(steps, Call::WaitOnBusy);

    REQUIRE(r.result == 0x00);
    REQUIRE(r.error == DS2482_ERROR_I2C);
    REQUIRE(r.stepsUsed == StallSteps.size());
    REQUIRE_FALSE(r.overrun);
    // Each of the two accesses takes 1 ms (START) + StallMs, the bus recovery takes no time (SDA free)
    REQUIRE(r.elapsedMs == 2 * (1 + StallMs));
    REQUIRE(r.elapsedMs <= FailedAccessUpperBoundMs);
}

TEST_CASE("I2C DS2482 waitOnBusy ends at an error after busy reads", "[i2c][ds2482]")
{
    // Two reads with busy, then the access that is not acknowledged, then a read that would end the loop
    std::vector<I2cModelStep> steps = statusRead(DS2482_STATUS_BUSY);
    append(steps, statusRead(DS2482_STATUS_BUSY));
    append(steps, NakSteps);
    append(steps, statusRead(0x00));

    const Run r = run(steps, Call::WaitOnBusy);

    REQUIRE(r.result == 0x00);
    REQUIRE(r.error == DS2482_ERROR_I2C);
    REQUIRE(r.stepsUsed == 2 * 7 + NakSteps.size());
    REQUIRE_FALSE(r.overrun);
}

TEST_CASE("I2C DS2482 write that is not acknowledged sets DS2482_ERROR_I2C", "[i2c][ds2482]")
{
    // wireWriteByte(0xCC): waitOnBusy() reads the status (not busy), then the write of 0xA5 0xCC is not acknowledged
    std::vector<I2cModelStep> steps = statusRead(0x00);
    append(steps, NakSteps);

    const Run r = run(steps, Call::WireWriteByte);

    REQUIRE(r.error == DS2482_ERROR_I2C);
    REQUIRE(r.stepsUsed == steps.size());
    REQUIRE_FALSE(r.overrun);
    std::vector<std::string> expected = StatusReadBus;
    expected.insert(expected.end(), NakBus.begin(), NakBus.end());
    REQUIRE(r.bus == expected);
}

TEST_CASE("I2C DS2482 an I2C error stays set when the configuration check fails", "[i2c][ds2482]")
{
    // setActivePullup(): readConfig() is not acknowledged (0xFF), writeConfig(0xFF) writes after waitOnBusy() (status
    // not busy), then readConfig() gives 0x01, which differs from 0xFF: DS2482_ERROR_CONFIG on top of the I2C error
    std::vector<I2cModelStep> steps = NakSteps;
    append(steps, statusRead(0x00));
    append(steps, {{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x28, 0}});
    append(steps, statusRead(0x01));

    const Run r = run(steps, Call::SetActivePullup);

    REQUIRE(r.error == (DS2482_ERROR_I2C | DS2482_ERROR_CONFIG));
    REQUIRE(r.stepsUsed == steps.size());
    REQUIRE_FALSE(r.overrun);
    const std::vector<std::string> writeBus{"S", "08:ADDR 30", "18:TX D2", "28:TX FF", "28:P"};
    const std::vector<std::string> configReadBus{"S",     "08:ADDR 30", "18:TX E1", "28:TX C3",
                                                 "28:Sr", "10:ADDR 31", "40:NACK",  "58:P"};
    std::vector<std::string> expected = NakBus;
    expected.insert(expected.end(), StatusReadBus.begin(), StatusReadBus.end());
    expected.insert(expected.end(), writeBus.begin(), writeBus.end());
    expected.insert(expected.end(), configReadBus.begin(), configReadBus.end());
    REQUIRE(r.bus == expected);
}
