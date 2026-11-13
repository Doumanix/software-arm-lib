/**
 * Unit tests of the I2C master driver (sblib/src/i2c_master.cpp) with the host model of the I2C controller
 *
 * The transfers use the scenarios of the LPCOpen characterization (test_i2c_scenarios.h) and must produce the same
 * bus actions (same DAT bytes, START, repeated START, STOP and acknowledge as in UM10398 Table 236/237). Added are
 * the cases the LPCOpen driver cannot handle: time limit (no state change, clock stretching), forced access to a busy
 * bus (15.10.6.3), bus recovery with clock pulses (15.10.6.4), arbitration lost without retry and invalid parameters.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/i2c_master.h"
#include "sblib/platform.h"
#include "sblib/timer.h"
#include "i2c_bus_model.h"
#include "system_time_simulator.h"
#include "test_i2c_scenarios.h"
#include <catch.hpp>
#include <vector>

namespace
{
    constexpr uint32_t ConAa = 1u << 2;
    constexpr uint32_t ConSi = 1u << 3;
    constexpr uint32_t ConSto = 1u << 4;
    constexpr uint32_t ConSta = 1u << 5;
    constexpr uint32_t ConI2en = 1u << 6;
    constexpr uint32_t PinScl = 1u << 4;
    constexpr uint32_t PinSda = 1u << 5;

    // One simulated millisecond per real millisecond: the model thread has to answer a forced access before the
    // driver's time limit ends
    constexpr uint32_t TimeTickNs = 1000000;

    /**
     * @brief Result of one driver call against the model.
     */
    struct MasterRun
    {
        I2cMasterResult result;
        std::vector<std::string> bus;
        std::vector<I2cModelRecord> records;
        size_t stepsUsed;
        bool overrun;
    };

    void initMaster(const I2cMasterSpeed speed = I2cMasterSpeed::Standard100kHz)
    {
        I2cBusModel::resetRegisters();
        LPC_GPIO0->DATA = PinScl | PinSda; // both lines high (pull-ups)
        LPC_GPIO0->DIR = 0;
        i2cMaster.init(speed);
    }

    template<typename Call>
    MasterRun runMaster(const std::vector<I2cModelStep>& steps, Call call, const bool advanceTime = false)
    {
        initMaster();
        I2cBusModel model(steps);
        SystemTimeSimulator time(TimeTickNs, 1);
        model.start();
        if (advanceTime)
        {
            time.start();
        }
        const I2cMasterResult result = call();
        time.stop();
        const bool idle = model.waitIdle();
        model.stop();
        REQUIRE(idle);
        return {result, model.busActions(), model.records(), model.stepsUsed(), model.overrun()};
    }

    void requireNoStoInConclr(const std::vector<I2cModelRecord>& records)
    {
        // CONCLR bit 4 is reserved (Table 227), the driver never writes it
        for (const auto& record: records)
        {
            REQUIRE((record.conclr & ConSto) == 0);
        }
    }
} // namespace

TEST_CASE("I2C master init: pins, clock and controller", "[i2c][i2c_master]")
{
    SECTION("100 kHz")
    {
        initMaster(I2cMasterSpeed::Standard100kHz);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x307) == 0x01); // FUNC = SCL, I2CMODE = Standard/Fast-mode
        REQUIRE((LPC_IOCON->PIO0_5 & 0x307) == 0x01); // FUNC = SDA
        REQUIRE((LPC_SYSCON->SYSAHBCLKCTRL & (1u << 5)) != 0);
        REQUIRE((LPC_SYSCON->PRESETCTRL & (1u << 1)) != 0);
        // 48 MHz / 100 kHz = 480 = SCLH + SCLL (Table 226)
        REQUIRE(LPC_I2C->SCLH == 240);
        REQUIRE(LPC_I2C->SCLL == 240);
        REQUIRE(LPC_I2C->CONCLR == (ConAa | ConSi | ConSta | ConI2en));
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("400 kHz")
    {
        initMaster(I2cMasterSpeed::Fast400kHz);
        // 48 MHz / 400 kHz = 120, LOW period longer than HIGH period
        REQUIRE(LPC_I2C->SCLH == 40);
        REQUIRE(LPC_I2C->SCLL == 80);
    }
}

TEST_CASE("I2C master write two bytes", "[i2c][i2c_master]")
{
    const uint8_t data[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
    const auto run =
            runMaster(i2c_scenario::WriteSteps, [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 2); });

    REQUIRE(run.result == I2cMasterResult::Ok);
    REQUIRE(run.bus == i2c_scenario::WriteBus);
    REQUIRE_FALSE(run.overrun);
    REQUIRE(run.records[0].conset == (ConI2en | ConSta));
    requireNoStoInConclr(run.records);
}

TEST_CASE("I2C master read", "[i2c][i2c_master]")
{
    SECTION("two bytes")
    {
        uint8_t data[2]{0, 0};
        const auto run = runMaster(i2c_scenario::ReadSteps,
                                   [&]() { return i2cMaster.read(i2c_scenario::SlaveAddress, data, 2); });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(data[0] == i2c_scenario::RxBytes[0]);
        REQUIRE(data[1] == i2c_scenario::RxBytes[1]);
        REQUIRE(run.bus == i2c_scenario::ReadBus);
        REQUIRE_FALSE(run.overrun);
        requireNoStoInConclr(run.records);
    }

    SECTION("one byte")
    {
        uint8_t data[1]{0};
        const auto run = runMaster(i2c_scenario::ReadOneSteps,
                                   [&]() { return i2cMaster.read(i2c_scenario::SlaveAddress, data, 1); });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(data[0] == i2c_scenario::RxBytes[0]);
        REQUIRE(run.bus == i2c_scenario::ReadOneBus);
    }
}

TEST_CASE("I2C master write then read with repeated START", "[i2c][i2c_master]")
{
    const uint8_t command[1]{i2c_scenario::TxBytes[0]};
    uint8_t data[2]{0, 0};
    const auto run = runMaster(i2c_scenario::WriteReadSteps,
                               [&]() { return i2cMaster.writeRead(i2c_scenario::SlaveAddress, command, 1, data, 2); });

    REQUIRE(run.result == I2cMasterResult::Ok);
    REQUIRE(data[0] == i2c_scenario::RxBytes[0]);
    REQUIRE(data[1] == i2c_scenario::RxBytes[1]);
    REQUIRE(run.bus == i2c_scenario::WriteReadBus);
    REQUIRE_FALSE(run.overrun);
    requireNoStoInConclr(run.records);
}

TEST_CASE("I2C master NOT ACK on the address", "[i2c][i2c_master]")
{
    SECTION("SLA+W")
    {
        const uint8_t data[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
        const auto run = runMaster(i2c_scenario::WriteAddressNakSteps,
                                   [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 2); });

        REQUIRE(run.result == I2cMasterResult::AddressNak);
        REQUIRE(run.bus == i2c_scenario::WriteAddressNakBus);
    }

    SECTION("SLA+R")
    {
        uint8_t data[2]{0, 0};
        const auto run = runMaster(i2c_scenario::ReadAddressNakSteps,
                                   [&]() { return i2cMaster.read(i2c_scenario::SlaveAddress, data, 2); });

        REQUIRE(run.result == I2cMasterResult::AddressNak);
        REQUIRE(run.bus == i2c_scenario::ReadAddressNakBus);
    }
}

TEST_CASE("I2C master NOT ACK on data", "[i2c][i2c_master]")
{
    const uint8_t data[3]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1], i2c_scenario::TxBytes[2]};
    const auto run = runMaster(i2c_scenario::DataNakSteps,
                               [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 3); });

    REQUIRE(run.result == I2cMasterResult::DataNak);
    REQUIRE(run.bus == i2c_scenario::DataNakBus);
}

TEST_CASE("I2C master arbitration lost", "[i2c][i2c_master]")
{
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    const auto run = runMaster(i2c_scenario::ArbitrationLostSteps,
                               [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 1); });

    // Bus released, no retry: the caller decides
    REQUIRE(run.result == I2cMasterResult::ArbitrationLost);
    REQUIRE(run.bus == i2c_scenario::ArbitrationLostBus);
    REQUIRE(run.stepsUsed == i2c_scenario::ArbitrationLostSteps.size());
    REQUIRE_FALSE(run.overrun);
}

TEST_CASE("I2C master bus error", "[i2c][i2c_master]")
{
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    const auto run = runMaster(i2c_scenario::BusErrorSteps,
                               [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 1); });

    // Table 242: STO set and SI cleared, the controller releases the bus without a STOP
    REQUIRE(run.result == I2cMasterResult::BusError);
    REQUIRE(run.bus == i2c_scenario::BusErrorBus);
    REQUIRE(run.records[2].conset == ConSto);
}

TEST_CASE("I2C master time limit", "[i2c][i2c_master]")
{
    constexpr uint32_t TimeoutMs = 20;

    SECTION("status stays after SLA+W (clock stretching without end)")
    {
        const std::vector<I2cModelStep> steps{{0x08, 0}, {I2cModelStall, 0}};
        const uint8_t data[1]{i2c_scenario::TxBytes[0]};
        uint32_t start = 0;
        uint32_t duration = 0;
        const auto run = runMaster(
                steps,
                [&]()
                {
                    start = millis();
                    const I2cMasterResult result = i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, TimeoutMs);
                    duration = elapsed(start);
                    return result;
                },
                true);

        REQUIRE(run.result == I2cMasterResult::Timeout);
        REQUIRE(duration >= TimeoutMs);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46"});
        // Controller reset to the idle master state
        REQUIRE(LPC_I2C->CONCLR == (ConAa | ConSi | ConSta | ConI2en));
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("status stays while receiving")
    {
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x40, 0}, {I2cModelStall, 0}};
        uint8_t data[2]{0, 0};
        const auto run = runMaster(
                steps, [&]() { return i2cMaster.read(i2c_scenario::SlaveAddress, data, 2, TimeoutMs); }, true);

        REQUIRE(run.result == I2cMasterResult::Timeout);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("no START, forced access does not help either")
    {
        const std::vector<I2cModelStep> steps{{I2cModelBusBusy, 0}, {I2cModelStall, 0}};
        const uint8_t data[1]{i2c_scenario::TxBytes[0]};
        const auto run = runMaster(
                steps, [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, TimeoutMs); }, true);

        REQUIRE(run.result == I2cMasterResult::Timeout);
        REQUIRE(run.bus == std::vector<std::string>{"S", "FORCE"});
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }
}

TEST_CASE("I2C master forced access to a busy bus", "[i2c][i2c_master]")
{
    // 15.10.6.3, Fig 59: no START within half the time limit, STO with STA still set, then the START follows
    const std::vector<I2cModelStep> steps{{I2cModelBusBusy, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    const auto run = runMaster(steps, [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, 20); }, true);

    REQUIRE(run.result == I2cMasterResult::Ok);
    REQUIRE(run.bus == std::vector<std::string>{"S", "FORCE", "08:ADDR 46", "18:TX 01", "28:P"});
    REQUIRE(run.records[1].conset == ConSto);
    REQUIRE((run.records[1].control & ConSta) != 0);
}

TEST_CASE("I2C master bus recovery", "[i2c][i2c_master]")
{
    SECTION("SDA high: nothing to do, pins back to I2C")
    {
        initMaster();
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::Ok);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SDA held low: 9 clock pulses, then BusError")
    {
        initMaster();
        LPC_GPIO0->DATA = PinScl;
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::BusError);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SCL held low: Timeout")
    {
        initMaster();
        LPC_GPIO0->DATA = 0;
        SystemTimeSimulator time(TimeTickNs, 1);
        time.start();
        const I2cMasterResult result = i2cMaster.recoverBus(5);
        time.stop();
        REQUIRE(result == I2cMasterResult::Timeout);
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }
}

TEST_CASE("I2C master invalid parameters", "[i2c][i2c_master]")
{
    uint8_t data[2]{0, 0};

    SECTION("not initialized")
    {
        I2cMaster fresh;
        REQUIRE(fresh.write(i2c_scenario::SlaveAddress, data, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(fresh.read(i2c_scenario::SlaveAddress, data, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(fresh.writeRead(i2c_scenario::SlaveAddress, data, 1, data, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(fresh.recoverBus() == I2cMasterResult::InvalidParameter);
    }

    SECTION("arguments")
    {
        initMaster();
        LPC_I2C->CONSET = 0;
        REQUIRE(i2cMaster.write(0x80, data, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.write(i2c_scenario::SlaveAddress, nullptr, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.write(i2c_scenario::SlaveAddress, data, 0) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, 0) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.read(i2c_scenario::SlaveAddress, nullptr, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.read(i2c_scenario::SlaveAddress, data, 0) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeRead(i2c_scenario::SlaveAddress, nullptr, 1, data, 1) ==
                I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeRead(i2c_scenario::SlaveAddress, data, 0, data, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeRead(i2c_scenario::SlaveAddress, data, 1, nullptr, 1) ==
                I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeRead(i2c_scenario::SlaveAddress, data, 1, data, 0) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.recoverBus(0) == I2cMasterResult::InvalidParameter);
        // No register access: no START requested
        REQUIRE(LPC_I2C->CONSET == 0);
    }
}
