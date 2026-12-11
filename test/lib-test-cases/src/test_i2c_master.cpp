/**
 * Unit tests of the I2C master driver (sblib/src/i2c_master.cpp with the transport sblib/src/lpc11xx/i2c_master.cpp)
 * with the host model of the I2C controller (cpu-emu/i2c_bus_model.h)
 *
 * The shared cases of all transports (test/common/i2c_master_cases.h) run against the model. The adapter turns each
 * case into status codes (UM10398 Table 236/237/242) and checks, besides the shared expectation, the bus actions and
 * the control register writes of the LPC111x. The other cases check what no shared case shows: init(), a status code
 * outside the master tables, the time limit of the header, and the pins and the controller around the bus recovery
 * (cpu-emu/i2c_line_model.h).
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
#include "wait_hook.h"
#include "../../common/i2c_master_cases.h"
#include <catch.hpp>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
    namespace cases = i2c_master_cases;

    constexpr uint32_t ConAa = 1u << 2;
    constexpr uint32_t ConSi = 1u << 3;
    constexpr uint32_t ConSto = 1u << 4;
    constexpr uint32_t ConSta = 1u << 5;
    constexpr uint32_t ConI2en = 1u << 6;
    constexpr uint32_t PinScl = 1u << 4;
    constexpr uint32_t PinSda = 1u << 5;
    constexpr uint32_t IoconFuncMask = 0x7;               // FUNC, bits 2:0 (UM10398 Table 116/117)
    constexpr uint32_t IoconFuncGpio = 0x0;               // FUNC 0x0: PIO0_4/PIO0_5 as GPIO
    constexpr uint32_t IoconFuncI2c = 0x1;                // FUNC 0x1: SCL/SDA
    constexpr uint32_t IoconI2cModeMask = 0x3u << 8;      // I2CMODE, bits 9:8 (Table 116/117)
    constexpr uint32_t IoconI2cModeStandardFast = 0;      // I2CMODE 0x0: Standard mode/Fast-mode I2C
    constexpr uint32_t IoconI2cModeFastPlus = 0x2u << 8;  // I2CMODE 0x2: Fast-mode Plus I2C

    void initMaster(const I2cMasterSpeed speed = I2cMasterSpeed::Standard100kHz)
    {
        I2cBusModel::resetRegisters();
        LPC_GPIO0->DATA = PinScl | PinSda; // both lines high (pull-ups)
        LPC_GPIO0->DIR = 0;
        i2cMaster.init(speed);
    }
} // namespace

TEST_CASE("I2C master init: pins, clock and controller", "[i2c][i2c_master]")
{
    SECTION("100 kHz")
    {
        initMaster(I2cMasterSpeed::Standard100kHz);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x307) == IoconFuncI2c); // FUNC = SCL, I2CMODE = Standard/Fast-mode
        REQUIRE((LPC_IOCON->PIO0_5 & 0x307) == IoconFuncI2c); // FUNC = SDA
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

TEST_CASE("I2C master status code outside Table 236 and 237", "[i2c][i2c_master]")
{
    // 0x68 is a slave receiver state (Table 240), no master state; i2c_master.h: BusError for an unexpected state
    constexpr uint8_t StatusSlaveAddressedAfterArbitration = 0x68;
    initMaster();
    I2cBusModel model({{0x08, 0}, {StatusSlaveAddressedAfterArbitration, 0}});
    model.start();
    REQUIRE(i2cMaster.write(cases::SlaveAddress, cases::TxBytes, 1) == I2cMasterResult::BusError);
}

TEST_CASE("I2C master time limit of 1 ms", "[i2c][i2c_master]")
{
    // i2c_master.h: InvalidParameter for a time limit below 2 ms. The shared cases take the limit from MinTimeoutMs,
    // this case the value of the header.
    constexpr uint32_t LimitBelowTwoMs = 1;
    uint8_t data[2]{0, 0};
    initMaster();
    // No model answers here: a call the driver takes as valid waits for the controller. The time runs, so such a
    // call ends with Timeout instead of waiting for ever.
    SystemTimeSimulator time(1);
    time.start();
    REQUIRE(i2cMaster.write(cases::SlaveAddress, data, 1, LimitBelowTwoMs) == I2cMasterResult::InvalidParameter);
    REQUIRE(i2cMaster.read(cases::SlaveAddress, data, 1, LimitBelowTwoMs) == I2cMasterResult::InvalidParameter);
    REQUIRE(i2cMaster.writeRead(cases::SlaveAddress, data, 1, data, 1, LimitBelowTwoMs) ==
            I2cMasterResult::InvalidParameter);
    REQUIRE(i2cMaster.recoverBus(LimitBelowTwoMs) == I2cMasterResult::InvalidParameter);
    REQUIRE(i2cMaster.writeWithRetry(cases::SlaveAddress, data, 1, LimitBelowTwoMs) ==
            I2cMasterResult::InvalidParameter);
    REQUIRE(i2cMaster.readWithRetry(cases::SlaveAddress, data, 1, LimitBelowTwoMs) ==
            I2cMasterResult::InvalidParameter);
    REQUIRE(i2cMaster.writeReadWithRetry(cases::SlaveAddress, data, 1, data, 1, LimitBelowTwoMs) ==
            I2cMasterResult::InvalidParameter);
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

namespace
{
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
     * @brief Status codes of one transfer attempt (Table 236/237/242).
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

    /**
     * @brief Bus actions of the LPC111x per shared case (notation of I2cBusModel::busActions()): the action the driver
     *        takes in each state of Table 236 (master transmitter), Table 237 (master receiver) and Table 242.
     */
    const std::map<std::string, std::string> LpcBus{
        {"write two bytes", "S, 08:ADDR 46, 18:TX 01, 28:TX 10, 28:P"},
        {"read two bytes", "S, 08:ADDR 47, 40:ACK, 50:NACK, 58:P"},
        {"read one byte", "S, 08:ADDR 47, 40:NACK, 58:P"},
        {"writeRead with repeated START", "S, 08:ADDR 46, 18:TX 01, 28:Sr, 10:ADDR 47, 40:ACK, 50:NACK, 58:P"},
        {"write to the highest address", "S, 08:ADDR FE, 18:TX 01, 28:P"},
        {"write: address NAK", "S, 08:ADDR 46, 20:P"},
        {"read: address NAK", "S, 08:ADDR 47, 48:P"},
        {"writeRead: address NAK on SLA+W", "S, 08:ADDR 46, 20:P"},
        {"writeRead: address NAK on SLA+R", "S, 08:ADDR 46, 18:TX 01, 28:Sr, 10:ADDR 47, 48:P"},
        {"write: data NAK on the second byte", "S, 08:ADDR 46, 18:TX 01, 28:TX 10, 30:P"},
        {"write: data NAK on the first byte", "S, 08:ADDR 46, 18:TX 01, 30:P"},
        {"writeRead: data NAK, no read", "S, 08:ADDR 46, 18:TX 01, 30:P"},
        {"write: SCL stretched beyond the limit", "S, 08:ADDR 46"},
        {"write: SCL stretched, smallest limit", "S, 08:ADDR 46"},
        {"read: SCL stretched beyond the limit", "S, 08:ADDR 47"},
        {"writeRead: SCL stretched in the read", "S, 08:ADDR 46, 18:TX 01, 28:Sr, 10:ADDR 47, 40:ACK"},
        {"write: bus error", "S, 08:ADDR 46, 00:P"},
        {"write: arbitration lost", "S, 08:ADDR 46, 38:REL"},
        {"write: busy bus, forced access", "S, FORCE, 08:ADDR 46, 18:TX 01, 28:P"},
        {"retry: Ok, one attempt", "S, 08:ADDR 46, 18:TX 01, 28:TX 10, 28:P"},
        {"retry: Timeout, recovery, then Ok", "S, 08:ADDR 46, S, 08:ADDR 46, 18:TX 01, 28:P"},
        {"retry: Timeout twice, no third attempt", "S, 08:ADDR 47, S, 08:ADDR 47"},
        {"retry: writeRead Timeout in the read, recovery, then Ok",
         "S, 08:ADDR 46, 18:TX 01, 28:Sr, 10:ADDR 47, 40:ACK, S, 08:ADDR 46, 18:TX 01, 28:Sr, 10:ADDR 47, 40:ACK, "
         "50:NACK, 58:P"},
        {"retry: bus error, recovery, then Ok", "S, 08:ADDR 46, 00:P, S, 08:ADDR 46, 18:TX 01, 28:P"},
        {"retry: arbitration lost, then Ok", "S, 08:ADDR 46, 38:REL, S, 08:ADDR 46, 18:TX 01, 28:P"},
        {"retry: arbitration lost twice, no third attempt", "S, 08:ADDR 46, 38:REL, S, 08:ADDR 46, 38:REL"},
        {"retry: address NAK, no further attempt", "S, 08:ADDR 47, 48:P"},
        {"retry: writeRead address NAK on SLA+R, no further attempt",
         "S, 08:ADDR 46, 18:TX 01, 28:Sr, 10:ADDR 47, 48:P"},
        {"retry: data NAK, no further attempt", "S, 08:ADDR 46, 18:TX 01, 28:TX 10, 30:P"},
    };

    bool endsWith(const std::string& text, const std::string& end)
    {
        return (text.size() >= end.size()) && (text.compare(text.size() - end.size(), end.size(), end) == 0);
    }

    /**
     * @brief Check the control register writes of a transfer: before each START request CONCLR clears STA, SI and AA
     *        (master mode, 15.8.1, Table 232); CONCLR bit 4 is reserved and never written (Table 227).
     */
    void requireControlWrites(const std::vector<I2cModelRecord>& records)
    {
        constexpr uint32_t MasterModeCleared = ConSta | ConSi | ConAa;
        for (const auto& record: records)
        {
            if ((record.status == I2cModelNoState) && !record.forced)
            {
                REQUIRE((record.conclr & MasterModeCleared) == MasterModeCleared);
            }
            REQUIRE((record.conclr & ConSto) == 0);
        }
    }

    /**
     * @brief Run a transfer case against the model of the controller.
     *
     * @details The model advances the time by the time limit when it stalls, and the time runs one more millisecond
     *          per stall: a call that keeps the limit ends 1 ms after it (elapsed() > limit). While the bus is busy the
     *          time runs freely until the forced access.
     */
    void runTransfer(I2cMaster& master, const cases::Case& c, uint8_t* rx, cases::Observed& observed)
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
        LPC_I2C->CONCLR = 0; // init() wrote these bits, each START request has to write them again
        model.start();
        time.start();
        const uint32_t start = millis();
        observed.result = cases::callMaster(master, c, rx);
        const uint32_t duration = millis() - start;
        time.stop();
        const bool idle = model.waitIdle();
        model.stop();
        REQUIRE(idle);
        REQUIRE_FALSE(model.overrun());
        requireControlWrites(model.records());

        std::string actions;
        for (const auto& action: model.busActions())
        {
            if (action == "S")
            {
                ++observed.attempts;
            }
            if (endsWith(action, ":Sr"))
            {
                observed.repeatedStart = true;
            }
            if (!actions.empty())
            {
                actions += ", ";
            }
            actions += action;
        }
        if (observed.attempts > 0)
        {
            const auto expected = LpcBus.find(c.name);
            INFO("case \"" << c.name << "\": bus " << actions);
            REQUIRE(expected != LpcBus.end());
            REQUIRE(actions == expected->second);
        }
        // A STOP on the bus: STO in a state other than 0x00 (Table 242: STO there sends no STOP)
        observed.stop = endsWith(actions, ":P") && !endsWith(actions, "00:P");
        observed.endedAtLimit = (duration == (c.timeoutMs + 1));
        if (c.attempts[0] == cases::Bus::BusBusy)
        {
            // i2c_master.h: forced access if no START is possible within half the time limit (millis() in 1 ms steps)
            REQUIRE(duration >= (c.timeoutMs / 2));
            REQUIRE(duration <= ((c.timeoutMs / 2) + 1));
        }
        // resetController() writes CONCLR and CONSET last; every other end of a transfer leaves the model's CONSET
        // value (with its marker bit) or another driver value
        observed.resetAtEnd = (LPC_I2C->CONCLR == (ConAa | ConSi | ConSta | ConI2en)) && (LPC_I2C->CONSET == ConI2en);
    }

    /**
     * @brief Run a shared case against the models. The model of the lines (cpu-emu/i2c_line_model.h) holds SDA as the
     *        case says (sdaReleasedAfter, over all recovery runs of the call) and SCL if sclHeld is set; it counts the
     *        recovery runs, the clock pulses and the STOP of recoverBus().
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
            observed.stop = lines.stops() > 0;
        }
        else
        {
            runTransfer(*master, c, rx, observed);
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

TEST_CASE("I2C master bus recovery", "[i2c][i2c_master]")
{
    // Pulses are counted only while the pins have the GPIO function (cpu-emu/i2c_line_model.h). A STOP with SDA high
    // after it ends a recovery with Ok (RP2350 datasheet 12.2.13.1 step 2, i2c_master.h), SDA low after the STOP with
    // BusError; no STOP ends one with BusError or Timeout. Result, pulses and STOP of each way out are checked by the
    // shared cases "recovery: ..." (test/common/i2c_master_cases.h); here the pins and the controller.
    SECTION("SDA high: controller off during the recovery, pins back to I2C")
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
        i2cMaster.recoverBus();
        REQUIRE(gpioSeen);
        REQUIRE((conclrWhileGpio & ConI2en) != 0);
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

    SECTION("SDA held low: pins back to I2C")
    {
        initMaster();
        const I2cLineModel lines(I2cLineModel::Never);
        i2cMaster.recoverBus();
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SDA released after 1 pulse: no START, pins back to I2C")
    {
        initMaster();
        const I2cLineModel lines(1);
        i2cMaster.recoverBus();
        REQUIRE(lines.starts() == 0);
        REQUIRE((LPC_IOCON->PIO0_4 & 0x7) == 0x01);
        REQUIRE((LPC_GPIO0->DIR & (PinScl | PinSda)) == 0);
    }

    SECTION("SDA released after 10 pulses: pins back to I2C")
    {
        initMaster();
        const I2cLineModel lines(I2cMaster::RecoveryPulsesMax + 1);
        i2cMaster.recoverBus();
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }

    SECTION("SCL held low: pins back to I2C")
    {
        constexpr uint32_t LimitMs = 5;
        initMaster();
        const I2cLineModel lines(I2cLineModel::Never, true);
        SystemTimeSimulator time(1);
        time.start();
        i2cMaster.recoverBus(LimitMs);
        time.stop();
        REQUIRE((LPC_IOCON->PIO0_5 & 0x7) == 0x01);
        REQUIRE(LPC_I2C->CONSET == ConI2en);
    }
}
