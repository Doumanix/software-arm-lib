/**
 * Characterization of the LPCOpen I2C driver (sblib/src/i2c.cpp) with the host model of the I2C controller
 *
 * The tests record what the driver does today for the transfers its callers use (write, read, write then read with a
 * repeated START, NOT ACK on the address and on data, arbitration loss, bus error). They describe the behaviour, they
 * do not judge it. The new master driver is compared against the same scenarios (test_i2c_scenarios.h).
 *
 * On the host LPCOPEN_I2C is 0 (i2c.h), so the driver's file-static interface table i2c[] has no register block. This
 * translation unit therefore includes the unchanged i2c.cpp and points i2c[I2C0].ip to the emulated _LPC_I2C.
 *
 * Endless loops of the driver, documented and not tested (they would hang the test):
 *  - i2c.cpp:475 Chip_I2C_EventHandlerPolling() waits for the end of the transfer without a time limit: no state
 *    change after STA (bus busy, SCL held low, clock stretching without end) never returns.
 *  - i2c.cpp:553 Chip_I2C_MasterTransfer() waits for STO to be cleared without a time limit.
 *  - i2c.cpp:571, 586, 601, 612 Chip_I2C_MasterSend(), _MasterCmdRead(), _MasterWriteRead(), _MasterRead() repeat
 *    the transfer as long as the arbitration is lost.
 *  - i2c.cpp:459 Chip_I2C_EventHandler() (interrupt mode, not used) waits for the status without a time limit.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "../../../sblib/src/i2c.cpp"

#include "i2c_bus_model.h"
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

    /**
     * @brief Result of one driver call against the model.
     */
    struct OldDriverRun
    {
        std::vector<std::string> bus;
        std::vector<I2cModelRecord> records;
        size_t stepsUsed;
        bool overrun;
    };

    void initOldDriver()
    {
        I2cBusModel::resetRegisters();
        i2c[I2C0].ip = reinterpret_cast<LPC_I2C_T*>(&_LPC_I2C);
        i2c_initialized = false;
        i2c_lpcopen_init();
    }

    template<typename Call>
    OldDriverRun runOldDriver(const std::vector<I2cModelStep>& steps, Call call)
    {
        initOldDriver();
        I2cBusModel model(steps);
        model.start();
        call();
        const bool idle = model.waitIdle();
        model.stop();
        REQUIRE(idle);
        return {model.busActions(), model.records(), model.stepsUsed(), model.overrun()};
    }
} // namespace

TEST_CASE("LPCOpen I2C init: pins, clock and controller", "[i2c][lpcopen]")
{
    initOldDriver();

    REQUIRE((LPC_IOCON->PIO0_4 & 0x3F) == 0x01); // FUNC = SCL
    REQUIRE((LPC_IOCON->PIO0_5 & 0x3F) == 0x01); // FUNC = SDA
    REQUIRE((LPC_SYSCON->SYSAHBCLKCTRL & (1u << 5)) != 0);
    REQUIRE((LPC_SYSCON->PRESETCTRL & (1u << 1)) != 0);
    // 100 kHz from 48 MHz: 480 clocks per bit, split in halves
    REQUIRE(LPC_I2C->SCLH == 240);
    REQUIRE(LPC_I2C->SCLL == 240);
    REQUIRE(LPC_I2C->CONCLR == (ConAa | ConSi | ConSta | ConI2en));
    REQUIRE(Chip_I2C_GetMasterEventHandler(I2C0) == Chip_I2C_EventHandlerPolling);
}

TEST_CASE("LPCOpen I2C write two bytes", "[i2c][lpcopen]")
{
    const uint8_t data[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
    int sent = -1;
    const auto run = runOldDriver(i2c_scenario::WriteSteps,
                                  [&]() { sent = Chip_I2C_MasterSend(I2C0, i2c_scenario::SlaveAddress, data, 2); });

    REQUIRE(sent == 2);
    REQUIRE(run.bus == i2c_scenario::WriteBus);
    REQUIRE_FALSE(run.overrun);

    // START: CONCLR first (SIC, STAC, AAC and bit 4), then I2EN and STA in CONSET
    REQUIRE(run.records[0].conset == (ConI2en | ConSta));
    REQUIRE(run.records[0].conclr == (ConAa | ConSi | ConSto | ConSta));
    // Each state: CONSET with the bits to keep, CONCLR with all other flags; bit 4 is reserved in CONCLR (Table 227)
    for (size_t i = 1; i < run.records.size(); ++i)
    {
        REQUIRE(run.records[i].consetWritten);
        REQUIRE((run.records[i].conset | run.records[i].conclr) == (ConAa | ConSi | ConSto | ConSta));
    }
    REQUIRE(run.records[1].conclr == (ConAa | ConSi | ConSto | ConSta));
    REQUIRE(run.records[4].conset == ConSto);
}

TEST_CASE("LPCOpen I2C read two bytes", "[i2c][lpcopen]")
{
    uint8_t data[2]{0, 0};
    int received = -1;
    const auto run = runOldDriver(i2c_scenario::ReadSteps,
                                  [&]() { received = Chip_I2C_MasterRead(I2C0, i2c_scenario::SlaveAddress, data, 2); });

    REQUIRE(received == 2);
    REQUIRE(data[0] == i2c_scenario::RxBytes[0]);
    REQUIRE(data[1] == i2c_scenario::RxBytes[1]);
    REQUIRE(run.bus == i2c_scenario::ReadBus);
    REQUIRE_FALSE(run.overrun);
}

TEST_CASE("LPCOpen I2C read one byte", "[i2c][lpcopen]")
{
    uint8_t data[1]{0};
    int received = -1;
    const auto run = runOldDriver(i2c_scenario::ReadOneSteps,
                                  [&]() { received = Chip_I2C_MasterRead(I2C0, i2c_scenario::SlaveAddress, data, 1); });

    REQUIRE(received == 1);
    REQUIRE(data[0] == i2c_scenario::RxBytes[0]);
    REQUIRE(run.bus == i2c_scenario::ReadOneBus);
}

TEST_CASE("LPCOpen I2C write then read with repeated START", "[i2c][lpcopen]")
{
    SECTION("Chip_I2C_MasterCmdRead")
    {
        uint8_t data[2]{0, 0};
        int received = -1;
        const auto run = runOldDriver(i2c_scenario::WriteReadSteps,
                                      [&]()
                                      {
                                          received = Chip_I2C_MasterCmdRead(I2C0, i2c_scenario::SlaveAddress,
                                                                            i2c_scenario::TxBytes[0], data, 2);
                                      });

        REQUIRE(received == 2);
        REQUIRE(data[0] == i2c_scenario::RxBytes[0]);
        REQUIRE(data[1] == i2c_scenario::RxBytes[1]);
        REQUIRE(run.bus == i2c_scenario::WriteReadBus);
        REQUIRE_FALSE(run.overrun);
    }

    SECTION("Chip_I2C_MasterWriteRead")
    {
        uint8_t command[1]{i2c_scenario::TxBytes[0]};
        uint8_t data[2]{0, 0};
        int received = -1;
        const auto run = runOldDriver(
                i2c_scenario::WriteReadSteps,
                [&]() { received = Chip_I2C_MasterWriteRead(I2C0, i2c_scenario::SlaveAddress, command, data, 1, 2); });

        REQUIRE(received == 2);
        REQUIRE(run.bus == i2c_scenario::WriteReadBus);
    }
}

TEST_CASE("LPCOpen I2C NOT ACK on the address", "[i2c][lpcopen]")
{
    SECTION("SLA+W")
    {
        const uint8_t data[2]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1]};
        int sent = -1;
        const auto run = runOldDriver(i2c_scenario::WriteAddressNakSteps,
                                      [&]() { sent = Chip_I2C_MasterSend(I2C0, i2c_scenario::SlaveAddress, data, 2); });

        REQUIRE(sent == 0);
        REQUIRE(run.bus == i2c_scenario::WriteAddressNakBus);
    }

    SECTION("SLA+R")
    {
        uint8_t data[2]{0, 0};
        int received = -1;
        const auto run = runOldDriver(i2c_scenario::ReadAddressNakSteps, [&]()
                                      { received = Chip_I2C_MasterRead(I2C0, i2c_scenario::SlaveAddress, data, 2); });

        REQUIRE(received == 0);
        REQUIRE(run.bus == i2c_scenario::ReadAddressNakBus);
    }

    SECTION("status of the transfer")
    {
        const uint8_t data[1]{i2c_scenario::TxBytes[0]};
        I2C_XFER_T xfer{};
        xfer.slaveAddr = i2c_scenario::SlaveAddress;
        xfer.txBuff = data;
        xfer.txSz = 1;
        int status = -1;
        runOldDriver(i2c_scenario::WriteAddressNakSteps, [&]() { status = Chip_I2C_MasterTransfer(I2C0, &xfer); });

        REQUIRE(status == I2C_STATUS_NAK);
    }
}

TEST_CASE("LPCOpen I2C NOT ACK on data", "[i2c][lpcopen]")
{
    const uint8_t data[3]{i2c_scenario::TxBytes[0], i2c_scenario::TxBytes[1], i2c_scenario::TxBytes[2]};
    int sent = -1;
    const auto run = runOldDriver(i2c_scenario::DataNakSteps,
                                  [&]() { sent = Chip_I2C_MasterSend(I2C0, i2c_scenario::SlaveAddress, data, 3); });

    // The byte with NOT ACK counts as sent: the count drops when the byte is loaded into DAT
    REQUIRE(sent == 2);
    REQUIRE(run.bus == i2c_scenario::DataNakBus);
}

TEST_CASE("LPCOpen I2C arbitration lost", "[i2c][lpcopen]")
{
    SECTION("one transfer: bus released, status ARBLOST")
    {
        const uint8_t data[1]{i2c_scenario::TxBytes[0]};
        I2C_XFER_T xfer{};
        xfer.slaveAddr = i2c_scenario::SlaveAddress;
        xfer.txBuff = data;
        xfer.txSz = 1;
        int status = -1;
        const auto run = runOldDriver(i2c_scenario::ArbitrationLostSteps,
                                      [&]() { status = Chip_I2C_MasterTransfer(I2C0, &xfer); });

        REQUIRE(status == I2C_STATUS_ARBLOST);
        REQUIRE(run.bus == i2c_scenario::ArbitrationLostBus);
        REQUIRE(run.records[2].conset == 0);
    }

    SECTION("Chip_I2C_MasterSend repeats the transfer")
    {
        // Lost once, then a complete transfer of one byte. The test ends because the scenario lets the second try
        // succeed; with arbitration lost on every try the call would not return (i2c.cpp:571).
        const std::vector<I2cModelStep> steps{{0x08, 0}, {0x38, 0}, {0x08, 0}, {0x18, 0}, {0x28, 0}};
        const uint8_t data[1]{i2c_scenario::TxBytes[0]};
        int sent = -1;
        const auto run =
                runOldDriver(steps, [&]() { sent = Chip_I2C_MasterSend(I2C0, i2c_scenario::SlaveAddress, data, 1); });

        REQUIRE(sent == 1);
        REQUIRE(run.stepsUsed == steps.size());
        REQUIRE_FALSE(run.overrun);
        REQUIRE(run.bus.back() == "28:P");
    }
}

TEST_CASE("LPCOpen I2C bus error", "[i2c][lpcopen]")
{
    const uint8_t data[1]{i2c_scenario::TxBytes[0]};
    I2C_XFER_T xfer{};
    xfer.slaveAddr = i2c_scenario::SlaveAddress;
    xfer.txBuff = data;
    xfer.txSz = 1;
    int status = -1;
    const auto run =
            runOldDriver(i2c_scenario::BusErrorSteps, [&]() { status = Chip_I2C_MasterTransfer(I2C0, &xfer); });

    REQUIRE(status == I2C_STATUS_BUSERR);
    REQUIRE(run.bus == i2c_scenario::BusErrorBus);
}
