/*
 * Host tests of the SHT1x driver (sblib/src/i2c/SHT1x.cpp) on the RP2350: the open-drain data pin and the clock of
 * the driver against the GPIO simulation (sim/pico_sim.cpp) and a model of the sensor.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "sblib/i2c/SHT1x.h"
#include "sblib/digital_pin.h"
#include "pico_sim.h"

#include <vector>
#include <catch.hpp>

namespace
{
    // GPIOs without a function on the test board, as in test_pin.cpp
    constexpr uint32_t DataPin = 7;
    constexpr uint32_t ClockPin = 8;

    // Command "soft reset" of the SHT1x: SHT1xCommand::softReset in sblib/inc/sblib/i2c/SHT1x.h (address 000, 11110)
    constexpr uint8_t SoftResetCommand = 0x1e;
    constexpr uint32_t BitsPerByte = 8;
    // The pause between two edges of the driver on the RP2350 (pinEdgePause())
    constexpr uint64_t MinEdgePauseUs = 1;

    /**
     * The sensor on DATA and SCK, with the pull-up of DATA. As the SHT1x interface of the driver (SHT1x.cpp,
     * sendTransmissionStart() and ackIsOK()): DATA falls and rises while SCK is high = transmission start; the next
     * 8 rising edges of SCK take the command bits (MSB first); after the falling edge of the 8th the sensor pulls DATA
     * low (acknowledge) until the falling edge of the 9th. DATA is low if the RP2350 enables its output (open drain,
     * latch 0) or the sensor pulls it.
     */
    struct SensorModel
    {
        bool clockHigh = false;
        bool masterLow = false;
        bool sensorLow = false;
        bool startFalling = false;
        bool addressed = false; // from a transmission start to the acknowledge
        uint32_t clocks = 0;
        uint8_t command = 0;
        uint32_t starts = 0;
        uint64_t lastStartUs = 0;
        std::vector<uint64_t> edgesUs; // SCK edges and the DATA edges of the RP2350

        bool dataLevel() const { return !masterLow && !sensorLow; }

        void onData(const bool output)
        {
            const bool wasHigh = dataLevel();
            masterLow = output;
            if (dataLevel() == wasHigh)
            {
                return;
            }
            edgesUs.push_back(sim::now());
            if (!clockHigh)
            {
                return;
            }
            if (!dataLevel())
            {
                startFalling = true;
            }
            else if (startFalling)
            {
                startFalling = false;
                ++starts;
                addressed = true;
                lastStartUs = sim::now();
                clocks = 0;
                command = 0;
            }
        }

        void onClock(const bool high)
        {
            clockHigh = high;
            edgesUs.push_back(sim::now());
            if (high)
            {
                ++clocks;
                if (clocks <= BitsPerByte)
                {
                    command = static_cast<uint8_t>((command << 1) | static_cast<uint8_t>(dataLevel()));
                }
                return;
            }
            sensorLow = addressed && (clocks == BitsPerByte);
            if (clocks > BitsPerByte)
            {
                addressed = false;
            }
        }
    };

    SensorModel sensor;

    struct Sht1xFixture
    {
        Sht1xFixture()
        {
            pinMode(DataPin, INPUT); // ends an open-drain emulation of an earlier test
            sim::reset();
            sensor = SensorModel();
            sim::onPinDirection(DataPin, [](const bool output) { sensor.onData(output); });
            sim::onPinChange(ClockPin, [](const bool level) { sensor.onClock(level); });
            sim::setInputModel(DataPin, []() { return sensor.dataLevel(); });
        }
    };

} // namespace

TEST_CASE_METHOD(Sht1xFixture, "SHT1x softReset() sends the command over the open-drain data pin", "[sht1x]")
{
    SHT1x sht(DataPin, ClockPin);
    REQUIRE(sht.softReset());
    // connectionReset() and sendCommandToSHT() each send a transmission start
    REQUIRE(sensor.starts == 2);
    REQUIRE(sensor.command == SoftResetCommand);
    REQUIRE(sensor.clocks == BitsPerByte + 1);
    // releaseDataPin(): an input again, pinMode(INPUT) ended the open-drain emulation with the value 1
    REQUIRE_FALSE(sim::pinConfig(DataPin).output);
    REQUIRE(sim::pinLevel(DataPin));
}

TEST_CASE_METHOD(Sht1xFixture, "SHT1x connectionReset() pauses at least 1 us between the edges", "[sht1x]")
{
    // The edges up to the last transmission start (connectionReset() and sendCommandToSHT()); shiftOut() of the
    // command bits (digital_pin_shift.cpp) has no pause of its own.
    SHT1x sht(DataPin, ClockPin);
    sht.softReset();
    std::vector<uint64_t> edges;
    for (const uint64_t t: sensor.edgesUs)
    {
        if (t <= sensor.lastStartUs)
        {
            edges.push_back(t);
        }
    }
    REQUIRE(edges.size() > 2 * 9);
    for (size_t i = 1; i < edges.size(); ++i)
    {
        INFO("edge " << i);
        CHECK(edges[i] - edges[i - 1] >= MinEdgePauseUs);
    }
}
