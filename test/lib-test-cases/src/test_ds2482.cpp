/**
 * Unit tests of OneWireDS2482 (sblib/src/i2c/ds2482.cpp) with the host model of the I2C controller
 *
 * waitOnBusy() reads the status register until the busy bit is clear.
 *
 * Simulated time: the model advances millis() before each presented state (setMillisPerState) and when it stalls
 * (setMillisPerStall). The time the driver sees depends on the scenario only.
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
