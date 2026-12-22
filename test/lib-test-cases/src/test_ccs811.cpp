/**
 * Unit tests of the error paths of CCS811Class (sblib/src/i2c/CCS811.cpp) with the host model of the I2C controller
 *
 * readStatus(), getBaseline() and readErrorID() give a defined value after a failed I2C access (the status 0, the
 * baseline 0, the error ID 0xFF) and the bus sequence of the successful access is fixed. The failures are played by
 * the model: the address is not acknowledged (Table 236 0x20) or the access stalls (SCL held, time limit).
 *
 * Simulated time: the model advances millis() before each presented state (setMillisPerState) and when it stalls
 * (setMillisPerStall). The time the driver sees depends on the scenario only.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/i2c/CCS811.h"
#include "sblib/i2c_master.h"
#include "sblib/platform.h"
#include "sblib/timer.h"
#include "i2c_bus_model.h"
#include <catch.hpp>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t PIN_SCL_Pos = 4;
    constexpr uint32_t PIN_SCL_Msk = 1u << PIN_SCL_Pos;
    constexpr uint32_t PIN_SDA_Pos = 5;
    constexpr uint32_t PIN_SDA_Msk = 1u << PIN_SDA_Pos;

    // A stall advances the time by one millisecond more than the time limit of the access, so it times out at once
    constexpr uint32_t STALL_MS = I2cMaster::DEFAULT_TIMEOUT_MS + 1;

    // One access with retry takes at most 3 * (10 + 1) ms (access, bus recovery, access)
    constexpr uint32_t FAILED_ACCESS_UPPER_BOUND_MS = 33;

    // Access not acknowledged at SLA+W (address 0x5A: 0xB4)
    const std::vector<I2cModelStep> NAK_STEPS{{0x08, 0}, {0x20, 0}};
    const std::vector<std::string> NAK_BUS{"S", "08:ADDR B4", "20:P"};

    // START sent, then no further state (SCL held); the I2C master times out, recovers the bus (SDA is free, no
    // pulse) and tries once more with the same result
    const std::vector<I2cModelStep> STALL_STEPS{{0x08, 0}, {I2C_MODEL_STALL, 0}, {0x08, 0}, {I2C_MODEL_STALL, 0}};

    enum class Call : uint8_t
    {
        ReadStatus,
        GetBaseline,
        ReadErrorId,
    };

    // Value after a failed access: status 0, baseline 0, error ID 0xFF
    uint16_t expectedAfterError(const Call call)
    {
        if (call == Call::ReadErrorId)
        {
            return 0xFF;
        }
        return 0;
    }

    struct Run
    {
        std::vector<std::string> bus;
        size_t stepsUsed = 0;
        bool overrun = false;
        uint32_t elapsedMs = 0;
        uint16_t result = 0;
    };

    Run run(const std::vector<I2cModelStep>& steps, const Call call)
    {
        I2cBusModel::resetRegisters();
        LPC_GPIO0->DATA = PIN_SCL_Msk | PIN_SDA_Msk;
        LPC_GPIO0->DIR = 0;
        i2cMaster.init();

        CCS811Class sensor;
        I2cBusModel model(steps);
        model.setMillisPerState(1);
        model.setMillisPerStall(STALL_MS);
        const uint32_t start = 0xFFFFFF00u;
        setMillis(start);
        model.start();
        Run r;
        switch (call)
        {
        case Call::ReadStatus:
            r.result = static_cast<uint8_t>(sensor.readStatus());
            break;
        case Call::GetBaseline:
            r.result = sensor.getBaseline();
            break;
        case Call::ReadErrorId:
            // Status with the ERROR bit set: the error ID is returned
            r.result = static_cast<uint8_t>(sensor.readErrorID(0x01));
            break;
        }
        r.elapsedMs = millis() - start;
        const bool idle = model.waitIdle();
        model.stop();
        REQUIRE(idle);
        r.bus = model.busActions();
        r.stepsUsed = model.stepsUsed();
        r.overrun = model.overrun();
        return r;
    }
} // namespace

TEST_CASE("I2C CCS811 readStatus reads the STATUS register", "[i2c][ccs811]")
{
    // Write 0x00, repeated START, read 1 byte: FW_MODE, APP_VALID and DATA_READY set
    const std::vector<I2cModelStep> steps{{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0}, {0x58, 0x98}};

    const Run r = run(steps, Call::ReadStatus);

    REQUIRE(r.result == 0x98);
    REQUIRE(r.stepsUsed == steps.size());
    REQUIRE_FALSE(r.overrun);
    REQUIRE(r.bus == std::vector<std::string>{"S", "08:ADDR B4", "18:TX 00", "28:Sr", "10:ADDR B5", "40:NACK", "58:P"});
}

TEST_CASE("I2C CCS811 getBaseline reads the BASELINE register", "[i2c][ccs811]")
{
    // Write 0x11, repeated START, read 2 bytes
    const std::vector<I2cModelStep> steps{{0x08, 0}, {0x18, 0}, {0x28, 0},  {0x10, 0},
                                          {0x40, 0}, {0x50, 0x12}, {0x58, 0x34}};

    const Run r = run(steps, Call::GetBaseline);

    REQUIRE(r.result == 0x1234);
    REQUIRE(r.stepsUsed == steps.size());
    REQUIRE_FALSE(r.overrun);
    REQUIRE(r.bus == std::vector<std::string>{"S", "08:ADDR B4", "18:TX 11", "28:Sr", "10:ADDR B5", "40:ACK", "50:NACK",
                                              "58:P"});
}

TEST_CASE("I2C CCS811 readErrorID reads the ERROR_ID register", "[i2c][ccs811]")
{
    // Write 0xE0, repeated START, read 1 byte: HEATER_FAULT
    const std::vector<I2cModelStep> steps{{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0}, {0x58, 0x10}};

    const Run r = run(steps, Call::ReadErrorId);

    REQUIRE(r.result == 0x10);
    REQUIRE(r.stepsUsed == steps.size());
    REQUIRE_FALSE(r.overrun);
    REQUIRE(r.bus == std::vector<std::string>{"S", "08:ADDR B4", "18:TX E0", "28:Sr", "10:ADDR B5", "40:NACK", "58:P"});
}

TEST_CASE("I2C CCS811 reads give the defined value if the address is not acknowledged", "[i2c][ccs811]")
{
    const Call call = GENERATE(Call::ReadStatus, Call::GetBaseline, Call::ReadErrorId);
    const uint16_t expected = expectedAfterError(call);

    const Run r = run(NAK_STEPS, call);

    REQUIRE(r.result == expected);
    REQUIRE(r.stepsUsed == NAK_STEPS.size());
    REQUIRE_FALSE(r.overrun);
    REQUIRE(r.bus == NAK_BUS);
}

TEST_CASE("I2C CCS811 reads give the defined value if the access stalls", "[i2c][ccs811]")
{
    const Call call = GENERATE(Call::ReadStatus, Call::GetBaseline, Call::ReadErrorId);
    const uint16_t expected = expectedAfterError(call);

    const Run r = run(STALL_STEPS, call);

    REQUIRE(r.result == expected);
    REQUIRE(r.stepsUsed == STALL_STEPS.size());
    REQUIRE_FALSE(r.overrun);
    // Each of the two accesses takes 1 ms (START) + STALL_MS, the bus recovery takes no time (SDA free)
    REQUIRE(r.elapsedMs == 2 * (1 + STALL_MS));
    REQUIRE(r.elapsedMs <= FAILED_ACCESS_UPPER_BOUND_MS);
}
