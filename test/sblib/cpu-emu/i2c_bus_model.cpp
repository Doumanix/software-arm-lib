/**
 * Host model of the LPC111x I2C-bus controller in master mode, see i2c_bus_model.h
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "i2c_bus_model.h"
#include "LPC11xx.h"
#include "sblib/timer.h"
#include <catch.hpp>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace
{
    // Control register bits, UM10398 Table 220 (CONSET) and Table 227 (CONCLR)
    constexpr uint32_t ConAa = 1u << 2;
    constexpr uint32_t ConSi = 1u << 3;
    constexpr uint32_t ConSto = 1u << 4;
    constexpr uint32_t ConSta = 1u << 5;
    constexpr uint32_t ConI2en = 1u << 6;
    constexpr uint32_t ConMask = ConAa | ConSi | ConSto | ConSta | ConI2en;

    // Marks values written by the model (reserved bits, Table 220 and Table 222)
    constexpr uint32_t ConsetModelMarker = 1u << 31;
    constexpr uint32_t DatModelMarker = 0xA5A50000u;
    constexpr uint32_t DatDriverMask = 0xFFFF0000u;

    // Status codes the bus actions depend on (Table 236/237/242)
    constexpr uint8_t StatStart = 0x08;
    constexpr uint8_t StatRepeatedStart = 0x10;
    constexpr uint8_t StatArbitrationLost = 0x38;
    constexpr uint8_t StatAddressReadAck = 0x40;
    constexpr uint8_t StatDataReceivedAck = 0x50;

    void writeStat(const uint32_t value)
    {
        // STAT is read-only for the driver (__I), the model is the hardware
        *const_cast<volatile uint32_t*>(&_LPC_I2C.STAT) = value;
    }

    std::string hexByte(const uint32_t value)
    {
        char text[8];
        snprintf(text, sizeof(text), "%02X", static_cast<unsigned>(value & 0xFFu));
        return text;
    }
} // namespace

void I2cBusModel::resetRegisters()
{
    _LPC_I2C.CONSET = 0;
    writeStat(I2cModelNoState);
    _LPC_I2C.DAT = 0;
    _LPC_I2C.SCLH = 4;
    _LPC_I2C.SCLL = 4;
    _LPC_I2C.CONCLR = 0;
    _LPC_SYSCON.SYSAHBCLKCTRL &= ~(1u << 5);
    _LPC_SYSCON.PRESETCTRL &= ~(1u << 1);
    _LPC_IOCON.PIO0_4 = 0;
    _LPC_IOCON.PIO0_5 = 0;
}

I2cBusModel::I2cBusModel(std::vector<I2cModelStep> steps) :
    scenario(std::move(steps)),
    nextStep(0),
    phase(Phase::Idle),
    lastStatus(I2cModelNoState),
    control(0),
    overrunSeen(false),
    millisPerState(0),
    millisPerStall(0),
    running(false),
    idle(true),
    watchEnd(false)
{}

I2cBusModel::~I2cBusModel()
{
    stop();
}

void I2cBusModel::start()
{
    if (running.load())
    {
        return;
    }
    // CON keeps what the driver set during init (I2EN); CONSET carries the marker from now on
    control = _LPC_I2C.CONSET & ConMask & ~ConSi;
    _LPC_I2C.CONSET = control | ConsetModelMarker;
    _LPC_I2C.DAT = DatModelMarker;
    writeStat(I2cModelNoState);
    running.store(true);
    worker = std::thread([this]() { run(); });

    // Read in the test thread, the watchdog only prints it
    testName = Catch::getResultCapture().getCurrentTestName();
    {
        std::lock_guard<std::mutex> guard(watchLock);
        watchEnd = false;
    }
    watchdog = std::thread([this]() { watch(); });
}

void I2cBusModel::stop()
{
    {
        std::lock_guard<std::mutex> guard(watchLock);
        watchEnd = true;
    }
    watchWake.notify_all();
    if (watchdog.joinable())
    {
        watchdog.join();
    }
    running.store(false);
    if (worker.joinable())
    {
        worker.join();
    }
}

bool I2cBusModel::waitIdle(const uint32_t timeoutMs)
{
    const auto limit = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!idle.load())
    {
        if (std::chrono::steady_clock::now() > limit)
        {
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}

std::vector<I2cModelRecord> I2cBusModel::records()
{
    std::lock_guard<std::mutex> guard(lock);
    return recorded;
}

std::vector<std::string> I2cBusModel::busActions()
{
    std::vector<std::string> actions;
    for (const auto& record: records())
    {
        if (record.forced)
        {
            actions.emplace_back("FORCE");
            continue;
        }
        if (record.status == I2cModelNoState)
        {
            actions.emplace_back("S");
            continue;
        }

        std::string text = hexByte(record.status) + ":";
        std::string separator;
        if (record.datWritten)
        {
            if ((record.status == StatStart) || (record.status == StatRepeatedStart))
            {
                text += "ADDR " + hexByte(record.dat);
            }
            else
            {
                text += "TX " + hexByte(record.dat);
            }
            separator = " ";
        }

        const bool sta = (record.control & ConSta) != 0;
        const bool sto = (record.control & ConSto) != 0;
        if (sto && sta)
        {
            text += separator + "P S";
        }
        else if (sto)
        {
            text += separator + "P";
        }
        else if (sta)
        {
            text += separator + "Sr";
        }
        else if ((record.status == StatAddressReadAck) || (record.status == StatDataReceivedAck))
        {
            if ((record.control & ConAa) != 0)
            {
                text += separator + "ACK";
            }
            else
            {
                text += separator + "NACK";
            }
        }
        else if (!record.datWritten)
        {
            text += "REL";
        }
        actions.push_back(text);
    }
    return actions;
}

size_t I2cBusModel::stepsUsed()
{
    std::lock_guard<std::mutex> guard(lock);
    return nextStep;
}

bool I2cBusModel::overrun()
{
    std::lock_guard<std::mutex> guard(lock);
    return overrunSeen;
}

void I2cBusModel::setMillisPerState(const uint32_t ms)
{
    std::lock_guard<std::mutex> guard(lock);
    millisPerState = ms;
}

void I2cBusModel::setMillisPerStall(const uint32_t ms)
{
    std::lock_guard<std::mutex> guard(lock);
    millisPerStall = ms;
}

void I2cBusModel::run()
{
    while (running.load())
    {
        {
            std::lock_guard<std::mutex> guard(lock);
            switch (phase)
            {
                case Phase::Idle:
                    handleStartRequest();
                    break;

                case Phase::Active:
                    handleStep();
                    break;

                case Phase::Busy:
                    handleForcedAccess();
                    break;

                case Phase::Stalled:
                    handleRestart();
                    break;
            }
        }
        std::this_thread::yield();
    }
}

void I2cBusModel::watch()
{
    std::unique_lock<std::mutex> guard(watchLock);
    if (watchWake.wait_for(guard, std::chrono::milliseconds(RealTimeLimitMs), [this]() { return watchEnd; }))
    {
        return;
    }

    // The test thread hangs in the driver call. The model thread holds its lock only for one step.
    size_t used = 0;
    unsigned status = 0;
    bool overrunNow = false;
    {
        std::lock_guard<std::mutex> modelGuard(lock);
        used = nextStep;
        status = lastStatus;
        overrunNow = overrunSeen;
    }
    fprintf(stderr,
            "I2C model: real time limit of %u ms exceeded in test case \"%s\": scenario of %u steps, %u used, "
            "last status 0x%02X, overrun %d, millis() %u\n",
            static_cast<unsigned>(RealTimeLimitMs), testName.c_str(), static_cast<unsigned>(scenario.size()),
            static_cast<unsigned>(used), status, static_cast<int>(overrunNow),static_cast<unsigned>(millis()));
    fflush(stderr);
    std::_Exit(RealTimeLimitExitCode);
}

void I2cBusModel::handleStartRequest()
{
    // The driver clears flags in CONCLR first and then sets STA in CONSET
    const uint32_t conset = _LPC_I2C.CONSET;
    if (((conset & ConsetModelMarker) != 0) || ((conset & ConSta) == 0))
    {
        return;
    }
    const uint32_t conclr = _LPC_I2C.CONCLR;
    control = ((control & ~conclr) | (conset & ConMask)) & ~ConSi;
    idle.store(false);
    addRecord({I2cModelNoState, true, conset, conclr, false, 0, control, false});
    presentNext();
}

void I2cBusModel::handleStep()
{
    // The driver writes DAT and CONSET first and clears SI in CONCLR last
    const uint32_t conclr = _LPC_I2C.CONCLR;
    if ((conclr & ConSi) == 0)
    {
        return;
    }
    const uint32_t conset = _LPC_I2C.CONSET;
    const uint32_t dat = _LPC_I2C.DAT;

    if ((lastStatus == StatArbitrationLost) &&
        ((conset & (ConsetModelMarker | ConSta | ConI2en)) == (ConSta | ConI2en)))
    {
        // The driver released the bus (CONSET 0, STA and AA cleared) and has already requested the next START
        // (retry) before the model saw the release; that request cleared the same bits with SI.
        control = (control & ~conclr) & ~ConSi;
        addRecord({lastStatus, true, 0, conclr, false, 0, control, false});
        writeStat(I2cModelNoState);
        phase = Phase::Idle;
        handleStartRequest();
        return;
    }

    I2cModelRecord record{lastStatus, false, 0, conclr, false, 0, 0, false};
    if ((conset & ConsetModelMarker) == 0)
    {
        record.consetWritten = true;
        record.conset = conset;
    }
    if ((dat & DatDriverMask) == 0)
    {
        record.datWritten = true;
        record.dat = static_cast<uint8_t>(dat);
    }
    control = ((control | (record.conset & ConMask)) & ~conclr) & ~ConSi;
    record.control = control;
    addRecord(record);

    if ((control & ConSto) != 0)
    {
        // STOP sent (or, in state 0x00, internal recovery); the hardware clears STO (15.7.1, Table 242)
        control &= ~ConSto;
        if ((control & ConSta) == 0)
        {
            endTransfer();
            return;
        }
    }
    else if ((lastStatus == StatArbitrationLost) && ((control & ConSta) == 0))
    {
        // Bus released, not addressed slave (Table 236/237 0x38). The driver does not wait for the model here,
        // so the model writes nothing the driver could be writing at the same time.
        writeStat(I2cModelNoState);
        phase = Phase::Idle;
        idle.store(true);
        return;
    }
    presentNext();
}

void I2cBusModel::handleForcedAccess()
{
    const uint32_t conset = _LPC_I2C.CONSET;
    if (((conset & ConsetModelMarker) != 0) || ((conset & ConSto) == 0))
    {
        return;
    }
    // CONCLR still holds the value of the START request, the driver only sets STO here
    const uint32_t conclr = _LPC_I2C.CONCLR;
    control = (control | (conset & ConMask)) & ~ConSi;
    addRecord({I2cModelNoState, true, conset, conclr, false, 0, control, true});
    // No STOP on the bus, the controller acts as if a STOP was received and sends the START (Fig 59)
    control &= ~ConSto;
    presentNext();
}

void I2cBusModel::presentNext()
{
    if (nextStep >= scenario.size())
    {
        overrunSeen = true;
        enterStall();
        return;
    }

    const I2cModelStep step = scenario[nextStep];
    ++nextStep;
    if (step.status == I2cModelStall)
    {
        enterStall();
        return;
    }
    if (step.status == I2cModelBusBusy)
    {
        phase = Phase::Busy;
        return;
    }

    if (millisPerState > 0)
    {
        // Before SI: the driver reads the new time together with the new state
        setMillis(millis() + millisPerState);
    }
    lastStatus = step.status;
    writeStat(step.status);
    _LPC_I2C.DAT = DatModelMarker | step.rxByte;
    _LPC_I2C.CONCLR = 0;
    control |= ConSi;
    phase = Phase::Active;
    // SI last, the driver reads STAT and DAT after it sees SI
    _LPC_I2C.CONSET = control | ConsetModelMarker;
}

void I2cBusModel::enterStall()
{
    phase = Phase::Stalled;
    idle.store(true);
    if (millisPerStall > 0)
    {
        // The driver waits for SI and reads only the time
        setMillis(millis() + millisPerStall);
    }
    // No SI: the driver keeps waiting. The marker tells a later START request of the driver (retry after the time
    // limit) apart from the CONSET value it wrote before the stall.
    _LPC_I2C.CONSET = (control & ~ConSi) | ConsetModelMarker;
}

void I2cBusModel::handleRestart()
{
    // After the time limit the driver resets the controller and may request a new START (I2EN and STA in CONSET)
    const uint32_t conset = _LPC_I2C.CONSET;
    if (((conset & ConsetModelMarker) != 0) || ((conset & (ConSta | ConI2en)) != (ConSta | ConI2en)))
    {
        return;
    }
    phase = Phase::Idle;
    handleStartRequest();
}

void I2cBusModel::endTransfer()
{
    lastStatus = I2cModelNoState;
    writeStat(I2cModelNoState);
    _LPC_I2C.DAT = DatModelMarker;
    _LPC_I2C.CONCLR = 0;
    phase = Phase::Idle;
    idle.store(true);
    // STO cleared last, the driver waits for it
    _LPC_I2C.CONSET = control | ConsetModelMarker;
}

void I2cBusModel::addRecord(const I2cModelRecord& record)
{
    recorded.push_back(record);
}
