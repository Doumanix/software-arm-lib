/**
 * Unit tests of the time limit in SHT2xClass::readSensor() (sblib/src/i2c/SHT2x.cpp) with the host model of the I2C
 * controller
 *
 * readSensor() repeats the measurement until it succeeds or 300 ms have passed. The sensor is played by the model:
 * the user register access of Init(), then measurements whose address is not acknowledged (Table 236 0x20), then a
 * measurement with result.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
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
#include <atomic>
#include <thread>
#include <vector>

namespace
{
    constexpr uint32_t PinScl = 1u << 4;
    constexpr uint32_t PinSda = 1u << 5;

    // Raw temperature 0x6000 with CRC 0x55 (polynomial 0x31): -46.85 + 175.72 * 0x6000 / 65536 = 19.04 degrees
    constexpr uint8_t RawHigh = 0x60;
    constexpr uint8_t RawLow = 0x00;
    constexpr uint8_t RawCrc = 0x55;
    constexpr int Temperature = 1904;
    constexpr int TemperatureError = -27300;

    // Init(): read the user register (write 0xE7, repeated START, read 1 byte), then write it back (2 bytes)
    const std::vector<I2cModelStep> InitSteps{{0x08, 0},    {0x18, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0},
                                              {0x58, 0x02}, {0x08, 0}, {0x18, 0}, {0x28, 0}, {0x28, 0}};

    // Measurement 0xE3: SLA+W not acknowledged
    const std::vector<I2cModelStep> MeasurementNakSteps{{0x08, 0}, {0x20, 0}};

    // Measurement 0xE3: write the command, repeated START, read 3 bytes
    const std::vector<I2cModelStep> MeasurementSteps{{0x08, 0}, {0x18, 0},       {0x28, 0},      {0x10, 0},
                                                     {0x40, 0}, {0x50, RawHigh}, {0x50, RawLow}, {0x58, RawCrc}};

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
     * @param advanceTime false: the simulated time stands still. true: it follows the model, one millisecond per
     *                    presented state, so the number of attempts in 300 ms does not depend on the real time.
     */
    int getTemperature(const std::vector<I2cModelStep>& steps, const bool advanceTime, size_t& stepsUsed)
    {
        I2cBusModel::resetRegisters();
        LPC_GPIO0->DATA = PinScl | PinSda;
        LPC_GPIO0->DIR = 0;
        i2cMaster.init();

        SHT2xClass sensor;
        I2cBusModel model(steps);
        const uint32_t start = millis();
        std::atomic<bool> running(advanceTime);
        std::thread time(
                [&]()
                {
                    while (running.load())
                    {
                        setMillis(start + static_cast<uint32_t>(model.stepsUsed()));
                        std::this_thread::yield();
                    }
                });
        model.start();
        const int temperature = sensor.GetTemperature();
        running.store(false);
        time.join();
        const bool idle = model.waitIdle();
        model.stop();
        REQUIRE(idle);
        stepsUsed = model.stepsUsed();
        return temperature;
    }
} // namespace

TEST_CASE("I2C SHT2x readSensor repeats the measurement within 300 ms", "[i2c][sht2x]")
{
    std::vector<I2cModelStep> steps = InitSteps;
    append(steps, MeasurementNakSteps, 3);
    append(steps, MeasurementSteps);
    size_t stepsUsed = 0;

    SECTION("time stands still")
    {
        setMillis(1000);
        REQUIRE(getTemperature(steps, false, stepsUsed) == Temperature);
        REQUIRE(stepsUsed == steps.size());
    }

    SECTION("millis() at the end of its range")
    {
        setMillis(0xFFFFFFFFu);
        REQUIRE(getTemperature(steps, false, stepsUsed) == Temperature);
        REQUIRE(stepsUsed == steps.size());
    }
}

TEST_CASE("I2C SHT2x readSensor gives up after 300 ms", "[i2c][sht2x]")
{
    // More not acknowledged measurements than fit into 300 ms (2 ms each), then a measurement with result
    std::vector<I2cModelStep> steps = InitSteps;
    append(steps, MeasurementNakSteps, 1000);
    append(steps, MeasurementSteps);
    size_t stepsUsed = 0;

    // Start shortly before the overflow of millis()
    const uint32_t start = 0xFFFFFF00u;
    setMillis(start);
    const int temperature = getTemperature(steps, true, stepsUsed);

    REQUIRE(temperature == TemperatureError);
    // One millisecond per state: readSensor() (including Init()) gave up a little after 300 ms; millis() overflowed
    // on the way. The simulated time may lag a few states behind the model, so the upper bound has some room.
    REQUIRE(stepsUsed > 300);
    REQUIRE(stepsUsed < 340);
}
