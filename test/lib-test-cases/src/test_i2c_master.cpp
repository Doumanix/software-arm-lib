/**
 * Unit tests of the I2C master driver (sblib/src/i2c_master.cpp with the transport sblib/src/lpc11xx/i2c_master.cpp)
 * with the host model of the I2C controller
 *
 * The transfers use the scenarios of test_i2c_scenarios.h and must produce the bus actions given there (DAT bytes,
 * START, repeated START, STOP and acknowledge as in UM10398 Table 236/237). Further cases are the time limit (no state
 * change, clock stretching), forced access to a busy bus (15.10.6.3), bus recovery with clock pulses and STOP
 * (15.10.6.4), arbitration lost without retry and invalid parameters, and the error handling for sensor drivers (one
 * recovery and one more attempt, see i2c_master.h). The recovery runs against the model of the lines SCL and SDA
 * (cpu-emu/i2c_line_model.h), which counts the clock pulses and the STOP.
 *
 * At the end the shared cases of all transports (test/common/i2c_master_cases.h) run against the models: the adapter
 * turns each case into a sequence of status codes and line levels and compares the result with the expectation for
 * the LPC111x.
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
#include "i2c_line_model.h"
#include "system_time_simulator.h"
#include "test_i2c_scenarios.h"
#include "wait_hook.h"
#include "../../common/i2c_master_cases.h"
#include <catch.hpp>
#include <functional>
#include <memory>
#include <string>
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
    constexpr uint32_t IoconFuncMask = 0x7;               // FUNC, bits 2:0 (UM10398 Table 116/117)
    constexpr uint32_t IoconFuncGpio = 0x0;               // FUNC 0x0: PIO0_4/PIO0_5 as GPIO
    constexpr uint32_t IoconI2cModeMask = 0x3u << 8;      // I2CMODE, bits 9:8 (Table 116/117)
    constexpr uint32_t IoconI2cModeStandardFast = 0;      // I2CMODE 0x0: Standard mode/Fast-mode I2C
    constexpr uint32_t IoconI2cModeFastPlus = 0x2u << 8;  // I2CMODE 0x2: Fast-mode Plus I2C

    /**
     * @brief Simulated time: one millisecond per wait of the driver in which the model did not act. The time stands
     *        still while the model answers, so only a state that does not change (stall, busy bus) ends a time limit.
     */
    class TestTime
    {
    public:
        TestTime() = default;
        ~TestTime() { stop(); }

        TestTime(const TestTime&) = delete;
        TestTime& operator=(const TestTime&) = delete;

        void start()
        {
            hook = std::make_unique<WaitHook>(
                    [](const bool modelActed)
                    {
                        if (!modelActed)
                        {
                            setMillis(millis() + 1);
                        }
                        return false;
                    });
        }

        void stop() { hook.reset(); }

    private:
        std::unique_ptr<WaitHook> hook;
    };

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
        TestTime time;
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

    SECTION("I2CMODE Fast-mode Plus before: Standard mode/Fast-mode after init()")
    {
        // The driver has 100 kHz and 400 kHz only (I2cMasterSpeed): I2CMODE 0x0 (Table 116/117)
        I2cBusModel::resetRegisters();
        LPC_IOCON->PIO0_4 = IoconI2cModeFastPlus;
        LPC_IOCON->PIO0_5 = IoconI2cModeFastPlus;
        i2cMaster.init(I2cMasterSpeed::Standard100kHz);
        REQUIRE((LPC_IOCON->PIO0_4 & IoconI2cModeMask) == IoconI2cModeStandardFast);
        REQUIRE((LPC_IOCON->PIO0_5 & IoconI2cModeMask) == IoconI2cModeStandardFast);
    }
}

TEST_CASE("I2C master write two bytes", "[i2c][i2c_master]")
{
    // Master mode (15.8.1, Table 232): STA, SI and AA are 0 before the START
    constexpr uint32_t MasterModeCleared = ConSta | ConSi | ConAa;
    const uint8_t data[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
    const auto run = runMaster(i2c_scenario::WriteSteps,
                               [&]()
                               {
                                   LPC_I2C->CONCLR = 0; // init() wrote these bits, the transfer has to write them again
                                   return i2cMaster.write(i2c_scenario::SlaveAddress, data, 2);
                               });

    REQUIRE(run.result == I2cMasterResult::Ok);
    REQUIRE(run.bus == i2c_scenario::WriteBus);
    REQUIRE_FALSE(run.overrun);
    REQUIRE((run.records[0].conclr & MasterModeCleared) == MasterModeCleared);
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

TEST_CASE("I2C master status code outside Table 236 and 237", "[i2c][i2c_master]")
{
    // 0x68 is a slave receiver state (Table 240), no master state; i2c_master.h: BusError for an unexpected state
    constexpr uint8_t StatusSlaveAddressedAfterArbitration = 0x68;
    const std::vector<I2cModelStep> steps{{0x08, 0}, {StatusSlaveAddressedAfterArbitration, 0}};
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    const auto run = runMaster(steps, [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 1); });

    REQUIRE(run.result == I2cMasterResult::BusError);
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
                    duration = millis() - start;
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
    // 15.10.6.3, Fig 59: no START within half the time limit, STO with STA still set, then the START follows.
    // The simulated time runs only while the bus is busy, after the forced access the model answers each wait.
    // The duration of the call is therefore the time of the forced access.
    constexpr uint32_t LimitMs = 20;
    // i2c_master.h: forced access if no START is possible within half the time limit; millis() counts in 1 ms steps
    constexpr uint32_t ForcedAfterMs = LimitMs / 2;
    constexpr uint32_t MillisStepMs = 1;
    const std::vector<I2cModelStep> steps{{I2cModelBusBusy, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    uint32_t forcedAtMs = 0;
    const auto run = runMaster(
            steps,
            [&]()
            {
                const uint32_t start = millis();
                const I2cMasterResult result = i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, LimitMs);
                forcedAtMs = millis() - start;
                return result;
            },
            true);

    REQUIRE(run.result == I2cMasterResult::Ok);
    REQUIRE(run.bus == std::vector<std::string>{"S", "FORCE", "08:ADDR 46", "18:TX 01", "28:P"});
    REQUIRE(run.records[1].conset == ConSto);
    REQUIRE((run.records[1].control & ConSta) != 0);
    REQUIRE(forcedAtMs >= ForcedAfterMs);
    REQUIRE(forcedAtMs <= (ForcedAfterMs + MillisStepMs));
}

TEST_CASE("I2C master bus recovery", "[i2c][i2c_master]")
{
    // Pulses are counted only while the pins have the GPIO function (cpu-emu/i2c_line_model.h). A STOP with SDA high
    // after it ends a recovery with Ok (RP2350 datasheet 12.2.13.1 step 2, i2c_master.h), SDA low after the STOP with
    // BusError; no STOP ends one with BusError or Timeout.
    SECTION("SDA high: no pulse, STOP, pins back to I2C")
    {
        initMaster();
        const I2cLineModel lines(0);
        // i2c_master.h, recoverBus(): the controller is enabled again at the end, so it is off while the pins are GPIO
        LPC_I2C->CONCLR = 0; // init() wrote I2EN, the recovery has to write it again
        bool gpioSeen = false;
        uint32_t conclrWhileGpio = 0;
        const WaitHook observer(
                [&](bool)
                {
                    if ((LPC_IOCON->PIO0_4 & IoconFuncMask) == IoconFuncGpio)
                    {
                        gpioSeen = true;
                        conclrWhileGpio |= LPC_I2C->CONCLR;
                    }
                    return false;
                });
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(gpioSeen);
        REQUIRE((conclrWhileGpio & ConI2en) != 0);
        REQUIRE(lines.pulses() == 0);
        REQUIRE(lines.stops() == 1);
        REQUIRE(lines.starts() == 0);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SDA low again after the STOP: BusError after a STOP, pins back to I2C")
    {
        // A slave that takes the clock of the STOP as one more bit still blocks the bus
        initMaster();
        I2cLineModel lines(1);
        lines.holdSdaAfterStop();
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(lines.pulses() == 1);
        REQUIRE(lines.stops() == 1);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SDA held low: 9 clock pulses, then BusError without STOP")
    {
        initMaster();
        const I2cLineModel lines(I2cLineModel::Never);
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(lines.pulses() == I2cMaster::RecoveryPulsesMax);
        REQUIRE(lines.stops() == 0);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SDA released after 1 pulse: Ok after 1 pulse and a STOP")
    {
        initMaster();
        const I2cLineModel lines(1);
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(lines.pulses() == 1);
        REQUIRE(lines.stops() == 1);
        REQUIRE(lines.starts() == 0);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
    }

    SECTION("SDA released after 9 pulses: Ok after 9 pulses and a STOP")
    {
        initMaster();
        const I2cLineModel lines(I2cMaster::RecoveryPulsesMax);
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(lines.pulses() == I2cMaster::RecoveryPulsesMax);
        REQUIRE(lines.stops() == 1);
    }

    SECTION("SDA released after 10 pulses: BusError after 9 pulses without STOP")
    {
        initMaster();
        const I2cLineModel lines(I2cMaster::RecoveryPulsesMax + 1);
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(lines.pulses() == I2cMaster::RecoveryPulsesMax);
        REQUIRE(lines.stops() == 0);
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SCL held low: Timeout without pulse and STOP")
    {
        initMaster();
        const I2cLineModel lines(I2cLineModel::Never, true);
        SystemTimeSimulator time(1);
        time.start();
        const I2cMasterResult result = i2cMaster.recoverBus(5);
        time.stop();
        REQUIRE(result == I2cMasterResult::Timeout);
        REQUIRE(lines.pulses() == 0);
        REQUIRE(lines.stops() == 0);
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
        // No model answers here: a call the driver takes as valid waits for the controller. The time runs, so such a
        // call ends with Timeout instead of waiting for ever.
        SystemTimeSimulator time(1);
        time.start();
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
        // Time limit below MinTimeoutMs
        REQUIRE(i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.read(i2c_scenario::SlaveAddress, data, 1, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeRead(i2c_scenario::SlaveAddress, data, 1, data, 1, 1) ==
                I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.recoverBus(1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.readWithRetry(i2c_scenario::SlaveAddress, data, 1, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeReadWithRetry(i2c_scenario::SlaveAddress, data, 1, data, 1, 1) ==
                I2cMasterResult::InvalidParameter);
        // Arguments of the calls with retry
        REQUIRE(i2cMaster.writeWithRetry(0x80, data, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, nullptr, 1) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.readWithRetry(i2c_scenario::SlaveAddress, data, 0) == I2cMasterResult::InvalidParameter);
        REQUIRE(i2cMaster.writeReadWithRetry(i2c_scenario::SlaveAddress, data, 1, nullptr, 1) ==
                I2cMasterResult::InvalidParameter);
        // No register access: no START requested
        REQUIRE(LPC_I2C->CONSET == 0);
    }
}

TEST_CASE("I2C master tells whether it is initialized", "[i2c][i2c_master]")
{
    I2cMaster fresh;
    REQUIRE_FALSE(fresh.isInitialized());
    I2cBusModel::resetRegisters();
    fresh.init(I2cMasterSpeed::Fast400kHz);
    REQUIRE(fresh.isInitialized());
    // The bit rate of the application stays as long as nobody calls init() again
    REQUIRE(LPC_I2C->SCLH == 40);
    REQUIRE(LPC_I2C->SCLL == 80);
}

TEST_CASE("I2C master error handling for sensor drivers", "[i2c][i2c_master]")
{
    constexpr uint32_t TimeoutMs = 20;
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};

    SECTION("Ok: one attempt, no recovery")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        const uint8_t two[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
        const auto run = runMaster(i2c_scenario::WriteSteps,
                                   [&]()
                                   {
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, two, 2);
                                   });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(run.bus == i2c_scenario::WriteBus);
        REQUIRE(lines.pulses() == 0);
    }

    SECTION("Timeout: recovery, then the second attempt succeeds")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        const std::vector<I2cModelStep> steps{{0x08, 0}, {I2cModelStall, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(
                steps,
                [&]()
                {
                    return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1, TimeoutMs);
                },
                true);

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(lines.pulses() == 1);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46", "S", "08:ADDR 46", "18:TX 01", "28:P"});
        REQUIRE_FALSE(run.overrun);
    }

    SECTION("Timeout twice: one recovery, one more attempt, then Timeout")
    {
        const I2cLineModel lines(I2cLineModel::Never);
        const std::vector<I2cModelStep> steps{{0x08, 0}, {I2cModelStall, 0}, {0x08, 0}, {I2cModelStall, 0}};
        const auto run = runMaster(
                steps,
                [&]()
                {
                    return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1, TimeoutMs);
                },
                true);

        REQUIRE(run.result == I2cMasterResult::Timeout);
        // SDA stays low: the recovery gives up after RecoveryPulsesMax pulses, the second attempt follows anyway
        REQUIRE(lines.pulses() == I2cMaster::RecoveryPulsesMax);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46", "S", "08:ADDR 46"});
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("BusError: recovery, then the second attempt succeeds")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x00, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1);
                                   });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(lines.pulses() == 1);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46", "00:P", "S", "08:ADDR 46", "18:TX 01", "28:P"});
    }

    SECTION("ArbitrationLost: second attempt without recovery")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x38, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1);
                                   });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(lines.pulses() == 0);
        REQUIRE(run.bus ==
                std::vector<std::string>{"S", "08:ADDR 46", "38:REL", "S", "08:ADDR 46", "18:TX 01", "28:P"});
    }

    SECTION("ArbitrationLost twice: only one more attempt")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x38, 0}, {0x08, 0}, {0x38, 0},
                                              {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1);
                                   });

        REQUIRE(run.result == I2cMasterResult::ArbitrationLost);
        REQUIRE(run.stepsUsed == 4);
        REQUIRE(lines.pulses() == 0);
    }

    SECTION("AddressNak: no further attempt")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        uint8_t rx[2]{0, 0};
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x48, 0}, {0x08, 0}, {0x40, 0}, {0x50, 0x12}, {0x58, 0x34}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       return i2cMaster.readWithRetry(i2c_scenario::SlaveAddress, rx, 2);
                                   });

        REQUIRE(run.result == I2cMasterResult::AddressNak);
        REQUIRE(run.stepsUsed == 2);
        REQUIRE(lines.pulses() == 0);
    }

    SECTION("DataNak: no further attempt")
    {
        const I2cLineModel lines(1); // SDA held: a recovery would count pulses
        const uint8_t tx[3]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1], i2c_scenario::TxBytes[2]};
        std::vector<I2cModelStep> steps = i2c_scenario::DataNakSteps;
        steps.insert(steps.end(), i2c_scenario::WriteSteps.begin(), i2c_scenario::WriteSteps.end());
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, tx, 3);
                                   });

        REQUIRE(run.result == I2cMasterResult::DataNak);
        REQUIRE(run.stepsUsed == i2c_scenario::DataNakSteps.size());
        REQUIRE(lines.pulses() == 0);
    }

    SECTION("writeRead: Timeout while receiving, recovery, second attempt")
    {
        const I2cLineModel lines(2);
        const uint8_t command[1]{i2c_scenario::TxBytes[0]};
        uint8_t rx[2]{0, 0};
        std::vector<I2cModelStep> steps{{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0}, {I2cModelStall, 0}};
        steps.insert(steps.end(), i2c_scenario::WriteReadSteps.begin(), i2c_scenario::WriteReadSteps.end());
        const auto run = runMaster(
                steps,
                [&]()
                {
                    return i2cMaster.writeReadWithRetry(i2c_scenario::SlaveAddress, command, 1, rx, 2, TimeoutMs);
                },
                true);

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(lines.pulses() == 2);
        REQUIRE(lines.stops() == 1);
        REQUIRE(rx[0] == i2c_scenario::RxBytes[0]);
        REQUIRE(rx[1] == i2c_scenario::RxBytes[1]);
        REQUIRE_FALSE(run.overrun);
    }
}

namespace
{
    namespace cases = i2c_master_cases;

    /**
     * @brief Simulated time of a shared case: one millisecond per wait of the driver whenever tickWhen() is true.
     */
    class CaseTime
    {
    public:
        explicit CaseTime(std::function<bool()> tickWhen) :
            tick(std::move(tickWhen))
        {}

        ~CaseTime() { stop(); }

        CaseTime(const CaseTime&) = delete;
        CaseTime& operator=(const CaseTime&) = delete;

        void start()
        {
            hook = std::make_unique<WaitHook>(
                    [this](bool)
                    {
                        if (tick())
                        {
                            setMillis(millis() + 1);
                        }
                        return false;
                    });
        }

        void stop() { hook.reset(); }

    private:
        std::function<bool()> tick;
        std::unique_ptr<WaitHook> hook;
    };

    /**
     * @brief Status codes of the receive part: Table 237 0x40, 0x50 for every byte but the last, 0x58 for the last.
     */
    void appendRead(std::vector<I2cModelStep>& steps, const uint32_t length, const cases::Bus bus)
    {
        if (bus == cases::Bus::ReadAddressNak)
        {
            steps.push_back({0x48, 0});
            return;
        }
        steps.push_back({0x40, 0});
        if (bus == cases::Bus::SclStretchedRead)
        {
            steps.push_back({I2cModelStall, 0});
            return;
        }
        for (uint32_t i = 0; i < length; ++i)
        {
            uint8_t status = 0x58;
            if ((i + 1) < length)
            {
                status = 0x50;
            }
            steps.push_back({status, cases::RxBytes[i]});
        }
    }

    /**
     * @brief Status codes of one transfer attempt (Table 236/237/242), as the scenarios in test_i2c_scenarios.h.
     */
    void appendAttempt(std::vector<I2cModelStep>& steps, const cases::Case& c, const cases::Bus bus)
    {
        if (bus == cases::Bus::BusBusy)
        {
            // No START until the forced access (15.10.6.3), then the transfer
            steps.push_back({I2cModelBusBusy, 0});
            appendAttempt(steps, c, cases::Bus::Ack);
            return;
        }
        steps.push_back({0x08, 0});
        if (bus == cases::Bus::AddressNak)
        {
            if (c.call == cases::Call::Read)
            {
                steps.push_back({0x48, 0});
            }
            else
            {
                steps.push_back({0x20, 0});
            }
            return;
        }
        if (bus == cases::Bus::SclStretched)
        {
            steps.push_back({I2cModelStall, 0});
            return;
        }
        if (bus == cases::Bus::ArbitrationLost)
        {
            steps.push_back({0x38, 0});
            return;
        }
        if (bus == cases::Bus::BusError)
        {
            steps.push_back({0x00, 0});
            return;
        }
        if (c.call == cases::Call::Read)
        {
            appendRead(steps, c.rxLength, bus);
            return;
        }
        steps.push_back({0x18, 0});
        if (bus == cases::Bus::DataNak)
        {
            for (uint32_t i = 0; i < c.nakAt; ++i)
            {
                steps.push_back({0x28, 0});
            }
            steps.push_back({0x30, 0});
            return;
        }
        for (uint32_t i = 0; i < c.txLength; ++i)
        {
            steps.push_back({0x28, 0});
        }
        if (c.call == cases::Call::WriteRead)
        {
            steps.push_back({0x10, 0});
            appendRead(steps, c.rxLength, bus);
        }
    }

    bool endsWith(const std::string& text, const std::string& end)
    {
        return (text.size() >= end.size()) && (text.compare(text.size() - end.size(), end.size(), end) == 0);
    }

    /**
     * @brief Run a shared case against the model.
     *
     * @details The model of the lines (cpu-emu/i2c_line_model.h) holds SDA as the case says (sdaReleasedAfter, over
     *          all recovery runs of the call) and SCL if sclHeld is set; it counts the recovery runs, the clock pulses
     *          and the STOP of recoverBus(). The model of the controller advances the time by the time limit when it
     *          stalls, and the time runs one more millisecond per stall: a call that keeps the limit ends 1 ms after
     *          it (elapsed() > limit). While the bus is busy the time runs freely until the forced access.
     */
    cases::Observed runLpcCase(const cases::Case& c)
    {
        I2cMaster fresh;
        I2cMaster* master = &fresh;
        initMaster();
        if (c.initialized)
        {
            master = &i2cMaster;
        }
        else
        {
            I2cBusModel::resetRegisters();
        }

        const I2cLineModel lines(c.sdaReleasedAfter, c.sclHeld);

        uint8_t rx[sizeof(cases::RxBytes)]{};
        cases::Observed observed{};
        if (c.call == cases::Call::RecoverBus)
        {
            CaseTime time([]() { return true; });
            if (c.sclHeld)
            {
                time.start();
            }
            const uint32_t start = millis();
            observed.result = cases::callMaster(*master, c, rx);
            const uint32_t duration = millis() - start;
            time.stop();
            // The time runs freely here: after the limit, and at most once the limit later
            observed.endedAtLimit = (duration > c.timeoutMs) && (duration <= ((2 * c.timeoutMs) + 1));
            // The STOP of the recovery, on the lines
            observed.stop = lines.stops() > 0;
        }
        else
        {
            std::vector<I2cModelStep> steps;
            for (const cases::Bus bus: c.attempts)
            {
                if (bus == cases::Bus::None)
                {
                    break;
                }
                appendAttempt(steps, c, bus);
            }
            I2cBusModel model(steps);
            model.setMillisPerStall(c.timeoutMs);
            size_t tickedAt = 0;
            CaseTime time(
                    [&]()
                    {
                        const size_t used = model.stepsUsed();
                        if ((used == 0) || (used > steps.size()))
                        {
                            return false;
                        }
                        const uint8_t status = steps[used - 1].status;
                        if (status == I2cModelBusBusy)
                        {
                            return true;
                        }
                        if ((status == I2cModelStall) && (used != tickedAt))
                        {
                            tickedAt = used;
                            return true;
                        }
                        return false;
                    });
            model.start();
            time.start();
            const uint32_t start = millis();
            observed.result = cases::callMaster(*master, c, rx);
            const uint32_t duration = millis() - start;
            time.stop();
            const bool idle = model.waitIdle();
            model.stop();
            REQUIRE(idle);
            REQUIRE_FALSE(model.overrun());

            const std::vector<std::string> bus = model.busActions();
            for (const auto& action: bus)
            {
                if (action == "S")
                {
                    ++observed.attempts;
                }
                if (endsWith(action, ":Sr"))
                {
                    observed.repeatedStart = true;
                }
            }
            // A STOP on the bus: STO in a state other than 0x00 (Table 242: STO there sends no STOP)
            observed.stop = !bus.empty() && endsWith(bus.back(), ":P") && (bus.back().compare(0, 3, "00:") != 0);
            observed.endedAtLimit = (duration == (c.timeoutMs + 1));
            // resetController() writes CONCLR and CONSET last; every other end of a transfer leaves the model's
            // CONSET value (with its marker bit) or another driver value
            observed.resetAtEnd =
                    (LPC_I2C->CONCLR == (ConAa | ConSi | ConSta | ConI2en)) && (LPC_I2C->CONSET == ConI2en);
        }
        observed.recoveries = lines.recoveries();
        observed.pulses = lines.pulses();
        observed.received = cases::receivedAll(rx, c.rxLength);
        return observed;
    }
} // namespace

TEST_CASE("I2C master shared cases on the LPC111x model", "[i2c][i2c_master][i2c_shared]")
{
    for (const auto& c: i2c_master_cases::Cases)
    {
        DYNAMIC_SECTION(c.name)
        {
            if (!c.lpc().mapped)
            {
                // The catalog gives the reason why the model cannot show the case
                INFO("case \"" << c.name << "\": " << c.lpc().source);
                REQUIRE(std::string(c.lpc().source).rfind("not mappable: ", 0) == 0);
            }
            else
            {
                i2c_master_cases::requireExpected(c, c.lpc(), runLpcCase(c));
            }
        }
    }
}
