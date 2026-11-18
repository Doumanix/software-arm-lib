/**
 * Unit tests of the I2C master driver (sblib/src/i2c_master.cpp) with the host model of the I2C controller
 *
 * The transfers use the scenarios of test_i2c_scenarios.h and must produce the bus actions given there (DAT bytes,
 * START, repeated START, STOP and acknowledge as in UM10398 Table 236/237). Further cases are the time limit (no state
 * change, clock stretching), forced access to a busy bus (15.10.6.3), bus recovery with clock pulses (15.10.6.4),
 * arbitration lost without retry and invalid parameters, and the error handling for sensor drivers (one recovery and
 * one more attempt, see i2c_master.h).
 *
 * At the end the shared cases of all transports (test/common/i2c_master_cases.h) run against the model: the adapter
 * turns each case into a sequence of status codes and compares the result with the expectation for the LPC111x.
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
#include "../../common/i2c_master_cases.h"
#include <catch.hpp>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>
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

    // One simulated millisecond per real millisecond
    constexpr uint32_t TimeTickNs = 1000000;

    // Real time after which a held simulated time runs again (see TestTime)
    constexpr auto TimeHoldLimit = std::chrono::seconds(2);

    // Bus recovery hook: SCL pulses so far, SDA released after this pulse (0: never), SCL driven low in every pulse
    std::atomic<uint32_t> recoveryPulses{0};
    uint32_t releaseSdaAfterPulse = 0;
    bool sclLowInEveryPulse = true;

    void countRecoveryPulse(const uint32_t pulse)
    {
        recoveryPulses.store(pulse);
        if (((LPC_GPIO0->DIR & PinScl) == 0) || ((LPC_IOCON->PIO0_4 & 0x7) != 0))
        {
            sclLowInEveryPulse = false;
        }
        if (pulse == releaseSdaAfterPulse)
        {
            LPC_GPIO0->DATA |= PinSda;
        }
    }

    /**
     * @brief Installs the recovery hook for one test case and removes it at the end.
     */
    struct RecoveryPulseCounter
    {
        explicit RecoveryPulseCounter(const uint32_t releaseAfter)
        {
            recoveryPulses.store(0);
            releaseSdaAfterPulse = releaseAfter;
            sclLowInEveryPulse = true;
            i2cMasterRecoveryPulseHook = countRecoveryPulse;
        }

        ~RecoveryPulseCounter() { i2cMasterRecoveryPulseHook = nullptr; }

        RecoveryPulseCounter(const RecoveryPulseCounter&) = delete;
        RecoveryPulseCounter& operator=(const RecoveryPulseCounter&) = delete;
    };

    /**
     * @brief Simulated time: one millisecond per real millisecond until holdWhen() is true, then the time stands
     *        still. A held time ends no time limit, so the model may answer at any speed. After TimeHoldLimit real
     *        time the time runs again: a model that never answers ends in a Timeout instead of a hang.
     */
    class TestTime
    {
    public:
        explicit TestTime(std::function<bool()> holdWhen) :
            hold(std::move(holdWhen)),
            running(false)
        {}

        ~TestTime() { stop(); }

        TestTime(const TestTime&) = delete;
        TestTime& operator=(const TestTime&) = delete;

        void start()
        {
            running.store(true);
            worker = std::thread([this]() { run(); });
        }

        void stop()
        {
            running.store(false);
            if (worker.joinable())
            {
                worker.join();
            }
        }

    private:
        void run()
        {
            bool held = false;
            auto heldSince = std::chrono::steady_clock::now();
            while (running.load())
            {
                std::this_thread::sleep_for(std::chrono::nanoseconds(TimeTickNs));
                if (!held && hold && hold())
                {
                    held = true;
                    heldSince = std::chrono::steady_clock::now();
                }
                if (!held || ((std::chrono::steady_clock::now() - heldSince) > TimeHoldLimit))
                {
                    setMillis(millis() + 1);
                }
            }
        }

        std::function<bool()> hold;
        std::atomic<bool> running;
        std::thread worker;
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
    MasterRun runMaster(const std::vector<I2cModelStep>& steps, Call call, const bool advanceTime = false,
                        const std::function<bool(I2cBusModel&)>& holdTimeWhen = nullptr)
    {
        initMaster();
        I2cBusModel model(steps);
        std::function<bool()> hold = nullptr;
        if (holdTimeWhen)
        {
            hold = [&]() { return holdTimeWhen(model); };
        }
        TestTime time(hold);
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

    bool recoveryStarted(I2cBusModel&)
    {
        return recoveryPulses.load() > 0;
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
    // 15.10.6.3, Fig 59: no START within half the time limit, STO with STA still set, then the START follows.
    // The simulated time stops once the driver has forced the access, so the model may answer at any speed.
    const std::vector<I2cModelStep> steps{{I2cModelBusBusy, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    const auto forcedAccessSeen = [](I2cBusModel& model)
    {
        // The driver's STO without the model marker, or the model's record of it
        if (LPC_I2C->CONSET == ConSto)
        {
            return true;
        }
        for (const auto& record: model.records())
        {
            if (record.forced)
            {
                return true;
            }
        }
        return false;
    };
    const auto run = runMaster(
            steps, [&]() { return i2cMaster.write(i2c_scenario::SlaveAddress, data, 1, 20); }, true, forcedAccessSeen);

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
        const RecoveryPulseCounter pulses(0);
        LPC_GPIO0->DATA = PinScl;
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(recoveryPulses.load() == 9);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SDA released after 1 pulse: Ok after 1 pulse")
    {
        initMaster();
        const RecoveryPulseCounter pulses(1);
        LPC_GPIO0->DATA = PinScl;
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(recoveryPulses.load() == 1);
        REQUIRE(sclLowInEveryPulse);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
    }

    SECTION("SDA released after 9 pulses: Ok after 9 pulses")
    {
        initMaster();
        const RecoveryPulseCounter pulses(9);
        LPC_GPIO0->DATA = PinScl;
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::Ok);
        REQUIRE(recoveryPulses.load() == 9);
        REQUIRE(sclLowInEveryPulse);
    }

    SECTION("SDA released after 10 pulses: BusError after 9 pulses")
    {
        initMaster();
        const RecoveryPulseCounter pulses(10);
        LPC_GPIO0->DATA = PinScl;
        REQUIRE(i2cMaster.recoverBus() == I2cMasterResult::BusError);
        REQUIRE(recoveryPulses.load() == 9);
        REQUIRE(sclLowInEveryPulse);
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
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
        const RecoveryPulseCounter pulses(1);
        const uint8_t two[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
        const auto run = runMaster(i2c_scenario::WriteSteps,
                                   [&]()
                                   {
                                       LPC_GPIO0->DATA = PinScl; // SDA low: a recovery would count pulses
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, two, 2);
                                   });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(run.bus == i2c_scenario::WriteBus);
        REQUIRE(recoveryPulses.load() == 0);
    }

    SECTION("Timeout: recovery, then the second attempt succeeds")
    {
        const RecoveryPulseCounter pulses(1);
        const std::vector<I2cModelStep> steps{{0x08, 0}, {I2cModelStall, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(
                steps,
                [&]()
                {
                    LPC_GPIO0->DATA = PinScl;
                    return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1, TimeoutMs);
                },
                true, recoveryStarted);

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(recoveryPulses.load() == 1);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46", "S", "08:ADDR 46", "18:TX 01", "28:P"});
        REQUIRE_FALSE(run.overrun);
    }

    SECTION("Timeout twice: one recovery, one more attempt, then Timeout")
    {
        const RecoveryPulseCounter pulses(0);
        const std::vector<I2cModelStep> steps{{0x08, 0}, {I2cModelStall, 0}, {0x08, 0}, {I2cModelStall, 0}};
        const auto run = runMaster(
                steps,
                [&]()
                {
                    LPC_GPIO0->DATA = PinScl;
                    return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1, TimeoutMs);
                },
                true);

        REQUIRE(run.result == I2cMasterResult::Timeout);
        // SDA stays low: the recovery gives up after 9 pulses, the second attempt follows anyway
        REQUIRE(recoveryPulses.load() == 9);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46", "S", "08:ADDR 46"});
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("BusError: recovery, then the second attempt succeeds")
    {
        const RecoveryPulseCounter pulses(1);
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x00, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       LPC_GPIO0->DATA = PinScl;
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1);
                                   });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(recoveryPulses.load() == 1);
        REQUIRE(run.bus == std::vector<std::string>{"S", "08:ADDR 46", "00:P", "S", "08:ADDR 46", "18:TX 01", "28:P"});
    }

    SECTION("ArbitrationLost: second attempt without recovery")
    {
        const RecoveryPulseCounter pulses(1);
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x38, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       LPC_GPIO0->DATA = PinScl;
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1);
                                   });

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(recoveryPulses.load() == 0);
        REQUIRE(run.bus ==
                std::vector<std::string>{"S", "08:ADDR 46", "38:REL", "S", "08:ADDR 46", "18:TX 01", "28:P"});
    }

    SECTION("ArbitrationLost twice: only one more attempt")
    {
        const RecoveryPulseCounter pulses(1);
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x38, 0}, {0x08, 0}, {0x38, 0},
                                              {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       LPC_GPIO0->DATA = PinScl;
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, data, 1);
                                   });

        REQUIRE(run.result == I2cMasterResult::ArbitrationLost);
        REQUIRE(run.stepsUsed == 4);
        REQUIRE(recoveryPulses.load() == 0);
    }

    SECTION("AddressNak: no further attempt")
    {
        const RecoveryPulseCounter pulses(1);
        uint8_t rx[2]{0, 0};
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x48, 0}, {0x08, 0}, {0x40, 0}, {0x50, 0x12}, {0x58, 0x34}};
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       LPC_GPIO0->DATA = PinScl;
                                       return i2cMaster.readWithRetry(i2c_scenario::SlaveAddress, rx, 2);
                                   });

        REQUIRE(run.result == I2cMasterResult::AddressNak);
        REQUIRE(run.stepsUsed == 2);
        REQUIRE(recoveryPulses.load() == 0);
    }

    SECTION("DataNak: no further attempt")
    {
        const RecoveryPulseCounter pulses(1);
        const uint8_t tx[3]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1], i2c_scenario::TxBytes[2]};
        std::vector<I2cModelStep> steps = i2c_scenario::DataNakSteps;
        steps.insert(steps.end(), i2c_scenario::WriteSteps.begin(), i2c_scenario::WriteSteps.end());
        const auto run = runMaster(steps,
                                   [&]()
                                   {
                                       LPC_GPIO0->DATA = PinScl;
                                       return i2cMaster.writeWithRetry(i2c_scenario::SlaveAddress, tx, 3);
                                   });

        REQUIRE(run.result == I2cMasterResult::DataNak);
        REQUIRE(run.stepsUsed == i2c_scenario::DataNakSteps.size());
        REQUIRE(recoveryPulses.load() == 0);
    }

    SECTION("writeRead: Timeout while receiving, recovery, second attempt")
    {
        const RecoveryPulseCounter pulses(2);
        const uint8_t command[1]{i2c_scenario::TxBytes[0]};
        uint8_t rx[2]{0, 0};
        std::vector<I2cModelStep> steps{{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x10, 0}, {0x40, 0}, {I2cModelStall, 0}};
        steps.insert(steps.end(), i2c_scenario::WriteReadSteps.begin(), i2c_scenario::WriteReadSteps.end());
        const auto run = runMaster(
                steps,
                [&]()
                {
                    LPC_GPIO0->DATA = PinScl;
                    return i2cMaster.writeReadWithRetry(i2c_scenario::SlaveAddress, command, 1, rx, 2, TimeoutMs);
                },
                true, recoveryStarted);

        REQUIRE(run.result == I2cMasterResult::Ok);
        REQUIRE(recoveryPulses.load() == 2);
        REQUIRE(sclLowInEveryPulse);
        REQUIRE(rx[0] == i2c_scenario::RxBytes[0]);
        REQUIRE(rx[1] == i2c_scenario::RxBytes[1]);
        REQUIRE_FALSE(run.overrun);
    }
}

namespace
{
    namespace cases = i2c_master_cases;

    // Recovery of a shared case: pulses of all runs, runs (pulse 1 of each run), SDA released after this many pulses
    std::atomic<uint32_t> casePulses{0};
    std::atomic<uint32_t> caseRecoveries{0};
    uint32_t caseSdaReleasedAfter = 0;

    // Value of the output latch of SCL and SDA before a shared case; recoverBus() sets it to 0
    constexpr uint32_t RecoveryMarker = 0xA5A5A5A5u;

    void countCasePulse(const uint32_t pulse)
    {
        if (pulse == 1)
        {
            ++caseRecoveries;
        }
        const uint32_t total = ++casePulses;
        if (total == caseSdaReleasedAfter)
        {
            LPC_GPIO0->DATA |= PinSda;
        }
    }

    /**
     * @brief Installs the hook of the shared cases and removes it at the end, also if a check fails.
     */
    struct CasePulseHook
    {
        CasePulseHook() { i2cMasterRecoveryPulseHook = countCasePulse; }
        ~CasePulseHook() { i2cMasterRecoveryPulseHook = nullptr; }

        CasePulseHook(const CasePulseHook&) = delete;
        CasePulseHook& operator=(const CasePulseHook&) = delete;
    };

    /**
     * @brief Simulated time of a shared case: one millisecond per real millisecond whenever tickWhen() is true.
     */
    class CaseTime
    {
    public:
        explicit CaseTime(std::function<bool()> tickWhen) :
            tick(std::move(tickWhen)),
            running(false)
        {}

        ~CaseTime() { stop(); }

        CaseTime(const CaseTime&) = delete;
        CaseTime& operator=(const CaseTime&) = delete;

        void start()
        {
            running.store(true);
            worker = std::thread([this]() { run(); });
        }

        void stop()
        {
            running.store(false);
            if (worker.joinable())
            {
                worker.join();
            }
        }

    private:
        void run()
        {
            while (running.load())
            {
                std::this_thread::sleep_for(std::chrono::nanoseconds(TimeTickNs));
                if (tick())
                {
                    setMillis(millis() + 1);
                }
            }
        }

        std::function<bool()> tick;
        std::atomic<bool> running;
        std::thread worker;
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
     * @details The GPIO registers of the host are plain memory and only recoverBus() uses them. SDA is low there if
     *          the case says the slave holds it (sdaReleasedAfter). The hook counts the runs with pulses; a run with
     *          SDA free shows as the cleared output latch (MASKED_ACCESS of SCL and SDA, written only by
     *          recoverBus()) and counts as one run. The model advances the time by the time limit when it stalls, and
     *          the time runs one more millisecond per stall: a call that keeps the limit ends 1 ms after it
     *          (elapsed() > limit). While the bus is busy the time runs freely until the forced access.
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

        uint32_t lines = PinScl | PinSda;
        if (c.sdaReleasedAfter != 0)
        {
            lines &= ~PinSda;
        }
        if (c.sclHeld)
        {
            lines &= ~PinScl;
        }
        LPC_GPIO0->DATA = lines;
        LPC_GPIO0->MASKED_ACCESS[PinScl | PinSda] = RecoveryMarker;
        casePulses.store(0);
        caseRecoveries.store(0);
        caseSdaReleasedAfter = c.sdaReleasedAfter;
        const CasePulseHook hook;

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
            const uint32_t duration = elapsed(start);
            time.stop();
            // The time runs freely here: after the limit, and at most once the limit later
            observed.endedAtLimit = (duration > c.timeoutMs) && (duration <= ((2 * c.timeoutMs) + 1));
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
            const uint32_t duration = elapsed(start);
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
        observed.recoveries = caseRecoveries.load();
        if ((observed.recoveries == 0) && (LPC_GPIO0->MASKED_ACCESS[PinScl | PinSda] != RecoveryMarker))
        {
            // A recovery without pulses (SDA free): it cleared the output latch, the hook was not called
            observed.recoveries = 1;
        }
        observed.pulses = casePulses.load();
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
            if (!c.lpc.mapped)
            {
                // The catalog gives the reason why the model cannot show the case
                INFO("case \"" << c.name << "\": " << c.lpc.source);
                REQUIRE(std::string(c.lpc.source).rfind("not mappable: ", 0) == 0);
            }
            else
            {
                i2c_master_cases::requireExpected(c, c.lpc, runLpcCase(c));
            }
        }
    }
}
