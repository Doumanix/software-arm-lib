/**
 * Scenarios for the I2C driver tests with the host model of the I2C controller (cpu-emu/i2c_bus_model.h)
 *
 * Each scenario is the sequence of status codes the controller presents (UM10398 chapter 15, Table 236 master
 * transmitter, Table 237 master receiver, Table 242 miscellaneous states) and the bus actions a driver has to take,
 * in the notation of I2cBusModel::busActions(). The tests of the LPCOpen driver (test_i2c_lpcopen.cpp) and of the
 * new master driver use the same tables.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_I2C_SCENARIOS_H_
#define SBLIB_TEST_I2C_SCENARIOS_H_

#include "i2c_bus_model.h"
#include <cstdint>
#include <string>
#include <vector>

namespace i2c_scenario
{
    /// 7-bit slave address of the scenarios: SLA+W 0x46, SLA+R 0x47
    constexpr uint8_t SlaveAddress = 0x23;

    inline const std::vector<uint8_t> TxBytes{0x01, 0x10, 0x7E};
    inline const std::vector<uint8_t> RxBytes{0xAB, 0xCD, 0x5A};

    /// Write two bytes: Table 236 0x08, 0x18, 0x28, 0x28 with STOP
    inline const std::vector<I2cModelStep> WriteSteps{{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x28, 0}};
    inline const std::vector<std::string> WriteBus{"S", "08:ADDR 46", "18:TX 01", "28:TX 10", "28:P"};

    /// Read two bytes: Table 237 0x08, 0x40 (ACK the first byte), 0x50 (NACK the last byte), 0x58 with STOP
    inline const std::vector<I2cModelStep> ReadSteps{{0x08, 0}, {0x40, 0}, {0x50, 0xAB}, {0x58, 0xCD}};
    inline const std::vector<std::string> ReadBus{"S", "08:ADDR 47", "40:ACK", "50:NACK", "58:P"};

    /// Read one byte: Table 237 0x08, 0x40 (NACK the only byte), 0x58 with STOP
    inline const std::vector<I2cModelStep> ReadOneSteps{{0x08, 0}, {0x40, 0}, {0x58, 0xAB}};
    inline const std::vector<std::string> ReadOneBus{"S", "08:ADDR 47", "40:NACK", "58:P"};

    /// Write one byte, repeated START, read two bytes: Table 236 0x08, 0x18, 0x28, 0x10, then Table 237
    inline const std::vector<I2cModelStep> WriteReadSteps{{0x08, 0}, {0x18, 0},    {0x28, 0},   {0x10, 0},
                                                          {0x40, 0}, {0x50, 0xAB}, {0x58, 0xCD}};
    inline const std::vector<std::string> WriteReadBus{"S",          "08:ADDR 46", "18:TX 01", "28:Sr",
                                                       "10:ADDR 47", "40:ACK",     "50:NACK",  "58:P"};

    /// NOT ACK on SLA+W: Table 236 0x20, STOP
    inline const std::vector<I2cModelStep> WriteAddressNakSteps{{0x08, 0}, {0x20, 0}};
    inline const std::vector<std::string> WriteAddressNakBus{"S", "08:ADDR 46", "20:P"};

    /// NOT ACK on SLA+R: Table 237 0x48, STOP
    inline const std::vector<I2cModelStep> ReadAddressNakSteps{{0x08, 0}, {0x48, 0}};
    inline const std::vector<std::string> ReadAddressNakBus{"S", "08:ADDR 47", "48:P"};

    /// Write three bytes, NOT ACK on the second: Table 236 0x30, STOP
    inline const std::vector<I2cModelStep> DataNakSteps{{0x08, 0}, {0x18, 0}, {0x28, 0}, {0x30, 0}};
    inline const std::vector<std::string> DataNakBus{"S", "08:ADDR 46", "18:TX 01", "28:TX 10", "30:P"};

    /// Arbitration lost after SLA+W: Table 236 0x38, bus released (STA = 0, STO = 0)
    inline const std::vector<I2cModelStep> ArbitrationLostSteps{{0x08, 0}, {0x38, 0}};
    inline const std::vector<std::string> ArbitrationLostBus{"S", "08:ADDR 46", "38:REL"};

    /// Bus error after SLA+W: Table 242 0x00, STO set and SI cleared (no STOP on the bus)
    inline const std::vector<I2cModelStep> BusErrorSteps{{0x08, 0}, {0x00, 0}};
    inline const std::vector<std::string> BusErrorBus{"S", "08:ADDR 46", "00:P"};
} // namespace i2c_scenario

#endif /* SBLIB_TEST_I2C_SCENARIOS_H_ */
