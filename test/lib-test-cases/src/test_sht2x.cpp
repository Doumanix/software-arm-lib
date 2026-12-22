/**
 * Unit tests of the time limit in SHT2xClass::readSensor() (sblib/src/i2c/SHT2x.cpp) with the host model of the I2C
 * controller
 *
 * readSensor() repeats the measurement until it succeeds or 300 ms have passed; the limit is checked before each
 * attempt, and a failed attempt is followed by delay(1). The sensor is played by the model: the user register access
 * of Init(), then measurements whose address is not acknowledged (Table 236 0x20) or that stall (SCL held, time
 * limit), then a measurement with result.
 *
 * Simulated time: delay() advances millis() through __WFI() (wfiSystemTimeInc = 1), the model advances it before each
 * presented state (setMillisPerState) and when it stalls (setMillisPerStall). The time the driver sees depends on the
 * scenario only.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/i2c/SHT2x.h"
#include "sblib/i2c_master.h"
#include "sblib/platform.h"
#include "sblib/timer.h"
#include "i2c_bus_model.h"
#include <catch.hpp>
#include <vector>

extern unsigned int wfiSystemTimeInc;

namespace
{
    constexpr uint32_t PIN_SCL_Pos = 4;
    constexpr uint32_t PIN_SCL_Msk = 1u << PIN_SCL_Pos;
    constexpr uint32_t PIN_SDA_Pos = 5;
    constexpr uint32_t PIN_SDA_Msk = 1u << PIN_SDA_Pos;

    // Raw temperature 0x6000 with CRC 0x55 (polynomial 0x31): -46.85 + 175.72 * 0x6000 / 65536 = 19.04 degrees
    constexpr uint8_t RAW_HIGH = 0x60;
    constexpr uint8_t RAW_LOW = 0x00;
    constexpr uint8_t RAW_CRC = 0x55;
    constexpr int TEMPERATURE = 1904;
    constexpr int TEMPERATURE_ERROR = -27300;

    // Time limit of the measurement access in SHT2x.cpp (MEASUREMENT_TIMEOUT_MS); a stall advances the time by one
    // millisecond more, so the access times out at the first check
    constexpr uint32_t MEASUREMENT_TIMEOUT_MS = 100;
    constexpr uint32_t STALL_MS = MEASUREMENT_TIMEOUT_MS + 1;

    // Upper bound of readSensor() given in SHT2x.cpp: 300 ms plus one attempt with retry (3 * 101 ms) plus delay(1)
    constexpr uint32_t READ_SENSOR_UPPER_BOUND_MS = 604;

    // Init(): read the user register (write 0xE7, repeated START, read 1 byte), then write it back (2 bytes)
    const std::vector<I2cModelStep> INIT_STEPS{{0x08, 0},    {0x18, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0},
                                               {0x58, 0x02}, {0x08, 0}, {0x18, 0}, {0x28, 0}, {0x28, 0}};

    // Measurement 0xE3: SLA+W not acknowledged
    const std::vector<I2cModelStep> MEASUREMENT_NAK_STEPS{{0x08, 0}, {0x20, 0}};

    // Measurement 0xE3: START sent, then no further state (SCL held); the I2C master times out, recovers the bus
    // (SDA is free, no pulse) and tries once more with the same result
    const std::vector<I2cModelStep> MEASUREMENT_STALL_STEPS{
            {0x08, 0}, {I2C_MODEL_STALL, 0}, {0x08, 0}, {I2C_MODEL_STALL, 0}};

    // Measurement 0xE3: write the command, repeated START, read 3 bytes
    const std::vector<I2cModelStep> MEASUREMENT_STEPS{{0x08, 0}, {0x18, 0},        {0x28, 0},       {0x10, 0},
                                                      {0x40, 0}, {0x50, RAW_HIGH}, {0x50, RAW_LOW}, {0x58, RAW_CRC}};

    void append(std::vector<I2cModelStep>& steps, const std::vector<I2cModelStep>& more, const size_t times = 1)
    {
        for (size_t i = 0; i < times; ++i)
        {
            steps.insert(steps.end(), more.begin(), more.end());
        }
    }

    /**
     * @brief Run GetTemperature() of a new SHT2xClass against the model.
     *
     * @param advanceTime false: only delay() advances the time. true: the model also advances it by one millisecond
     *                    before each presented state and by STALL_MS when it stalls.
     */
    int getTemperature(const std::vector<I2cModelStep>& steps, const bool advanceTime, size_t& stepsUsed)
    {
        I2cBusModel::resetRegisters();
        LPC_GPIO0->DATA = PIN_SCL_Msk | PIN_SDA_Msk;
        LPC_GPIO0->DIR = 0;
        i2cMaster.init();

        SHT2xClass sensor;
        I2cBusModel model(steps);
        if (advanceTime)
        {
            model.setMillisPerState(1);
            model.setMillisPerStall(STALL_MS);
        }
        wfiSystemTimeInc = 1;
        model.start();
        const int temperature = sensor.GetTemperature();
        const bool idle = model.waitIdle();
        model.stop();
        wfiSystemTimeInc = 0;
        REQUIRE(idle);
        stepsUsed = model.stepsUsed();
        return temperature;
    }
} // namespace

TEST_CASE("I2C SHT2x readSensor repeats the measurement within 300 ms", "[i2c][sht2x]")
{
    std::vector<I2cModelStep> steps = INIT_STEPS;
    append(steps, MEASUREMENT_NAK_STEPS, 3);
    append(steps, MEASUREMENT_STEPS);
    size_t stepsUsed = 0;

    SECTION("time moves only with delay()")
    {
        setMillis(1000);
        REQUIRE(getTemperature(steps, false, stepsUsed) == TEMPERATURE);
        REQUIRE(stepsUsed == steps.size());
        // One delay(1) after each of the three failed attempts
        REQUIRE(millis() == 1003);
    }

    SECTION("millis() at the end of its range")
    {
        setMillis(0xFFFFFFFFu);
        REQUIRE(getTemperature(steps, false, stepsUsed) == TEMPERATURE);
        REQUIRE(stepsUsed == steps.size());
    }
}

TEST_CASE("I2C SHT2x readSensor gives up after 300 ms", "[i2c][sht2x]")
{
    // More not acknowledged measurements than fit into 300 ms (3 ms each), then a measurement with result
    std::vector<I2cModelStep> steps = INIT_STEPS;
    append(steps, MEASUREMENT_NAK_STEPS, 1000);
    append(steps, MEASUREMENT_STEPS);
    size_t stepsUsed = 0;

    // Start shortly before the overflow of millis()
    const uint32_t start = 0xFFFFFF00u;
    setMillis(start);
    const int temperature = getTemperature(steps, true, stepsUsed);

    REQUIRE(temperature == TEMPERATURE_ERROR);
    // One millisecond per state, millis() overflows on the way. Init() takes 10 states = 10 ms. Attempt n (from 1)
    // starts at 10 + 3 * (n - 1) ms: 2 states and delay(1). It starts as long as this is below 300 ms, so the last
    // one is n = 97 at 298 ms. Then 10 + 2 * 97 = 204 states are used and readSensor() returns at 10 + 3 * 97 = 301 ms.
    REQUIRE(stepsUsed == 204);
    REQUIRE(millis() - start == 301);
}

TEST_CASE("I2C SHT2x readSensor ends one attempt after the 300 ms limit", "[i2c][sht2x]")
{
    // Not acknowledged measurements up to just below the limit, then a measurement that stalls twice (time limit,
    // bus recovery, time limit), then a measurement with result that must not be started any more
    std::vector<I2cModelStep> steps = INIT_STEPS;
    append(steps, MEASUREMENT_NAK_STEPS, 96);
    append(steps, MEASUREMENT_STALL_STEPS);
    append(steps, MEASUREMENT_STEPS);
    size_t stepsUsed = 0;

    const uint32_t start = 0xFFFFFF00u;
    setMillis(start);
    const int temperature = getTemperature(steps, true, stepsUsed);

    REQUIRE(temperature == TEMPERATURE_ERROR);
    // Init() 10 ms, 96 attempts with NAK of 3 ms each: the stalling attempt starts at 10 + 288 = 298 ms, below the
    // limit. Each of its two accesses takes 1 ms (START) + STALL_MS = 102 ms, the bus recovery takes no time (SDA
    // free), then delay(1): readSensor() returns at 298 + 2 * 102 + 1 = 503 ms without a further attempt.
    REQUIRE(stepsUsed == INIT_STEPS.size() + 96 * MEASUREMENT_NAK_STEPS.size() + MEASUREMENT_STALL_STEPS.size());
    REQUIRE(millis() - start == 503);
    REQUIRE(millis() - start <= READ_SENSOR_UPPER_BOUND_MS);
}
