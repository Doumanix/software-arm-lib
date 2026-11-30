/**
 * I2C-bus master, see i2c_master.h
 *
 * The parameter checks of write(), read(), writeRead() and the error handling of the ...WithRetry() functions are
 * the same for all MCUs. Each MCU has its own transport: init(), transfer() and recoverBus(). The transport of the
 * LPC111x I2C-bus controller is in this file, the one of the RP2350 in rp2350/i2c_master.cpp.
 *
 * LPC111x source: NXP user manual UM10398 (Rev. 12.4, 22 December 2016), chapter 15. Each master state handled below names
 * its status code and table:
 *   0x08 START sent                   Table 236/237   address with direction bit into DAT, clear STA
 *   0x10 repeated START sent          Table 236/237   as 0x08, direction read after the bytes to send
 *   0x18 SLA+W sent, ACK              Table 236       load the next byte, or repeated START, or STOP
 *   0x20 SLA+W sent, NOT ACK          Table 236       STOP -> AddressNak
 *   0x28 data sent, ACK               Table 236       as 0x18
 *   0x30 data sent, NOT ACK           Table 236       STOP -> DataNak
 *   0x38 arbitration lost             Table 236/237   STA = 0, STO = 0: bus released -> ArbitrationLost
 *   0x40 SLA+R sent, ACK              Table 237       AA = 1 if more than one byte follows, else AA = 0
 *   0x48 SLA+R sent, NOT ACK          Table 237       STOP -> AddressNak
 *   0x50 data received, ACK sent      Table 237       read DAT; AA = 0 before the last byte
 *   0x58 data received, NOT ACK sent  Table 237       read DAT, STOP -> Ok
 *   0x00 bus error                    Table 242       STO = 1 and SI = 0: no STOP on the bus, not addressed slave
 * Slave states cannot occur, AA stays 0 outside the master receiver states (15.8.1, Table 232). A state that is
 * not in the list resets the controller (BusError).
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/i2c_master.h"
#include "sblib/platform.h"
#include "sblib/timer.h"

I2cMaster i2cMaster;

#if defined(SBLIB_PLATFORM_LPC11XX)

#ifdef IAP_EMULATION
void (*i2cMasterRecoveryPulseHook)(uint32_t pulse) = nullptr;
#endif

namespace
{
    // Control bits, CONSET Table 220 and CONCLR Table 227. CONCLR bit 4 is reserved: STO is cleared by the hardware.
    constexpr uint32_t ConAa = 1u << 2;
    constexpr uint32_t ConSi = 1u << 3;
    constexpr uint32_t ConSto = 1u << 4;
    constexpr uint32_t ConSta = 1u << 5;
    constexpr uint32_t ConI2en = 1u << 6;

    // STAT bits 7:3 hold the status code, Table 221
    constexpr uint32_t StatusCodeMask = 0xF8;

    // Status codes of the master modes
    constexpr uint32_t StatusBusError = 0x00;          // Table 242
    constexpr uint32_t StatusStartSent = 0x08;         // Table 236/237
    constexpr uint32_t StatusRepeatedStartSent = 0x10; // Table 236/237
    constexpr uint32_t StatusAddressWriteAck = 0x18;   // Table 236
    constexpr uint32_t StatusAddressWriteNak = 0x20;   // Table 236
    constexpr uint32_t StatusDataSentAck = 0x28;       // Table 236
    constexpr uint32_t StatusDataSentNak = 0x30;       // Table 236
    constexpr uint32_t StatusArbitrationLost = 0x38;   // Table 236/237
    constexpr uint32_t StatusAddressReadAck = 0x40;    // Table 237
    constexpr uint32_t StatusAddressReadNak = 0x48;    // Table 237
    constexpr uint32_t StatusDataReceivedAck = 0x50;   // Table 237
    constexpr uint32_t StatusDataReceivedNak = 0x58;   // Table 237

    // Direction bit after the 7-bit address, 15.8.1/15.8.2
    constexpr uint8_t AddressReadBit = 0x01;
    constexpr uint8_t AddressMax = 0x7F;

    // Pins (15.6, Table 218): IOCON_PIO0_4 = SCL, IOCON_PIO0_5 = SDA, chapter 8, Table 116 and Table 117
    constexpr uint32_t IoconFuncMask = 0x7;
    constexpr uint32_t IoconFuncGpio = 0x0;
    constexpr uint32_t IoconFuncI2c = 0x1;
    constexpr uint32_t IoconI2cModeMask = 0x3u << 8; // I2CMODE 00: Standard-mode/Fast-mode I2C
    constexpr uint32_t PinSclMask = 1u << 4;         // PIO0_4 in the GPIO port 0 registers, chapter 12, Table 173
    constexpr uint32_t PinSdaMask = 1u << 5;         // PIO0_5

    // Clock and reset of the block (15.2): SYSAHBCLKCTRL bit 5, Table 21; PRESETCTRL I2C_RST_N bit 1, Table 9
    constexpr uint32_t SysAhbClkCtrlI2c = 1u << 5;
    constexpr uint32_t PresetCtrlI2cRstN = 1u << 1;

    // SCLH and SCLL, 15.7.5.1: each at least 4
    constexpr uint32_t SclCountMin = 4;

    // Bus recovery, 15.10.6.4: up to 9 clock pulses; half period of 100 kHz
    constexpr uint32_t RecoveryPulsesMax = 9;
    constexpr uint32_t RecoveryHalfPeriodUs = 5;

    /**
     * @brief One transfer: bytes to send, then bytes to receive after a repeated START.
     */
    struct Transfer
    {
        uint8_t address;
        const uint8_t* txData;
        uint32_t txLength;
        uint32_t txDone;
        uint8_t* rxData;
        uint32_t rxLength;
        uint32_t rxDone;
        bool receiving;
    };

    bool timeUp(const uint32_t start, const uint32_t limitMs)
    {
        return elapsed(start) > limitMs;
    }

    void setPinFunction(const uint32_t function)
    {
        LPC_IOCON->PIO0_4 = (LPC_IOCON->PIO0_4 & ~(IoconFuncMask | IoconI2cModeMask)) | function;
        LPC_IOCON->PIO0_5 = (LPC_IOCON->PIO0_5 & ~(IoconFuncMask | IoconI2cModeMask)) | function;
    }

    /**
     * @brief Bring the controller into the idle master state: all flags off, I2EN cleared and set again.
     *        With I2EN = 0 the block is in the "not addressed" slave state and STO is forced to 0 (15.7.1).
     */
    void resetController()
    {
        LPC_I2C->CONCLR = ConAa | ConSi | ConSta | ConI2en;
        LPC_I2C->CONSET = ConI2en;
    }

    /**
     * @brief Finish the handling of a state: set the requested control bits, clear the others, clear SI last.
     *        CONSET is always written; writing 0 has no effect (Table 220).
     */
    void continueWith(const uint32_t setBits, const uint32_t clearBits)
    {
        LPC_I2C->CONSET = setBits;
        LPC_I2C->CONCLR = clearBits | ConSi;
    }

    bool waitForStateChange(const uint32_t start, const uint32_t limitMs)
    {
        while ((LPC_I2C->CONSET & ConSi) == 0)
        {
            if (timeUp(start, limitMs))
            {
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Request a STOP and wait until the hardware has cleared STO (15.7.1).
     */
    I2cMasterResult stopWith(const I2cMasterResult result, const uint32_t start, const uint32_t limitMs)
    {
        continueWith(ConSto, ConSta | ConAa);
        while ((LPC_I2C->CONSET & ConSto) != 0)
        {
            if (timeUp(start, limitMs))
            {
                resetController();
                return I2cMasterResult::Timeout;
            }
        }
        return result;
    }

    uint8_t addressByte(const Transfer& transfer)
    {
        uint8_t value = static_cast<uint8_t>(transfer.address << 1);
        if (transfer.receiving)
        {
            value |= AddressReadBit;
        }
        return value;
    }

    /**
     * @brief Set AA for the next received byte: acknowledge it, or not if it is the last one (Table 237).
     */
    void acknowledgeNext(const Transfer& transfer)
    {
        if ((transfer.rxDone + 1) < transfer.rxLength)
        {
            continueWith(ConAa, 0);
        }
        else
        {
            continueWith(0, ConAa);
        }
    }

    void storeReceived(Transfer& transfer)
    {
        const uint8_t value = static_cast<uint8_t>(LPC_I2C->DAT);
        if (transfer.rxDone < transfer.rxLength)
        {
            transfer.rxData[transfer.rxDone] = value;
            ++transfer.rxDone;
        }
    }

    /**
     * @brief Run the master state machine until the transfer ends.
     */
    I2cMasterResult runTransfer(Transfer& transfer, const uint32_t timeoutMs)
    {
        const uint32_t start = millis();

        // Master mode (15.8.1, Table 232): STA, SI and AA cleared, then STA set; the START follows when the bus is free
        LPC_I2C->CONCLR = ConSi | ConSta | ConAa;
        LPC_I2C->CONSET = ConI2en | ConSta;

        if (!waitForStateChange(start, timeoutMs / 2))
        {
            // No START within half the time limit: forced access (15.10.6.3, Fig 59). STO with STA still set sends
            // no STOP; the controller acts as if a STOP was received and transmits the START.
            LPC_I2C->CONSET = ConSto;
            if (!waitForStateChange(start, timeoutMs))
            {
                resetController();
                return I2cMasterResult::Timeout;
            }
        }

        while (true)
        {
            const uint32_t status = LPC_I2C->STAT & StatusCodeMask;
            if ((status == StatusStartSent) || (status == StatusRepeatedStartSent))
            {
                LPC_I2C->DAT = addressByte(transfer);
                continueWith(0, ConSta);
            }
            else if ((status == StatusAddressWriteAck) || (status == StatusDataSentAck))
            {
                if (transfer.txDone < transfer.txLength)
                {
                    LPC_I2C->DAT = transfer.txData[transfer.txDone];
                    ++transfer.txDone;
                    continueWith(0, 0);
                }
                else if (transfer.rxLength > 0)
                {
                    transfer.receiving = true;
                    continueWith(ConSta, 0);
                }
                else
                {
                    return stopWith(I2cMasterResult::Ok, start, timeoutMs);
                }
            }
            else if ((status == StatusAddressWriteNak) || (status == StatusAddressReadNak))
            {
                return stopWith(I2cMasterResult::AddressNak, start, timeoutMs);
            }
            else if (status == StatusDataSentNak)
            {
                return stopWith(I2cMasterResult::DataNak, start, timeoutMs);
            }
            else if (status == StatusArbitrationLost)
            {
                continueWith(0, ConSta | ConAa);
                return I2cMasterResult::ArbitrationLost;
            }
            else if (status == StatusAddressReadAck)
            {
                acknowledgeNext(transfer);
            }
            else if (status == StatusDataReceivedAck)
            {
                storeReceived(transfer);
                acknowledgeNext(transfer);
            }
            else if (status == StatusDataReceivedNak)
            {
                storeReceived(transfer);
                return stopWith(I2cMasterResult::Ok, start, timeoutMs);
            }
            else if (status == StatusBusError)
            {
                return stopWith(I2cMasterResult::BusError, start, timeoutMs);
            }
            else
            {
                resetController();
                return I2cMasterResult::BusError;
            }

            if (!waitForStateChange(start, timeoutMs))
            {
                resetController();
                return I2cMasterResult::Timeout;
            }
        }
    }

    bool waitPinHigh(const uint32_t pinMask, const uint32_t start, const uint32_t limitMs)
    {
        while ((LPC_GPIO0->DATA & pinMask) == 0)
        {
            if (timeUp(start, limitMs))
            {
                return false;
            }
        }
        return true;
    }

    /**
     * @brief Pull an open-drain line low (true) or release it (false), then wait half a clock period of the recovery.
     */
    void pullLow(const uint32_t pinMask, const bool low)
    {
        if (low)
        {
            LPC_GPIO0->DIR |= pinMask;
        }
        else
        {
            LPC_GPIO0->DIR &= ~pinMask;
        }
        delayMicroseconds(RecoveryHalfPeriodUs);
    }
} // namespace

void I2cMaster::init(const I2cMasterSpeed speed)
{
    setPinFunction(IoconFuncI2c);
    LPC_SYSCON->SYSAHBCLKCTRL |= SysAhbClkCtrlI2c;
    LPC_SYSCON->PRESETCTRL |= PresetCtrlI2cRstN;

    // 15.7.5.1, equation 4 and Table 226: SCLH + SCLL = I2C_PCLK / bit rate. Fast-mode gets a longer LOW than HIGH
    // period, as 15.7.5 notes for the I2C-bus specification.
    const uint32_t clocksPerBit = SystemCoreClock / static_cast<uint32_t>(speed);
    uint32_t high = clocksPerBit / 2;
    if (speed == I2cMasterSpeed::Fast400kHz)
    {
        high = clocksPerBit / 3;
    }
    if (high < SclCountMin)
    {
        high = SclCountMin;
    }
    uint32_t low = SclCountMin;
    if (clocksPerBit > (high + SclCountMin))
    {
        low = clocksPerBit - high;
    }
    LPC_I2C->SCLH = high;
    LPC_I2C->SCLL = low;

    resetController();
    initialized = true;
}

#endif // SBLIB_PLATFORM_LPC11XX

bool I2cMaster::isInitialized() const
{
    return initialized;
}

I2cMasterResult I2cMaster::write(const uint8_t address, const uint8_t* data, const uint32_t length,
                                 const uint32_t timeoutMs)
{
    if ((data == nullptr) || (length == 0))
    {
        return I2cMasterResult::InvalidParameter;
    }
    return transfer(address, data, length, nullptr, 0, timeoutMs);
}

I2cMasterResult I2cMaster::read(const uint8_t address, uint8_t* data, const uint32_t length, const uint32_t timeoutMs)
{
    if ((data == nullptr) || (length == 0))
    {
        return I2cMasterResult::InvalidParameter;
    }
    return transfer(address, nullptr, 0, data, length, timeoutMs);
}

I2cMasterResult I2cMaster::writeRead(const uint8_t address, const uint8_t* txData, const uint32_t txLength,
                                     uint8_t* rxData, const uint32_t rxLength, const uint32_t timeoutMs)
{
    if ((txData == nullptr) || (txLength == 0) || (rxData == nullptr) || (rxLength == 0))
    {
        return I2cMasterResult::InvalidParameter;
    }
    return transfer(address, txData, txLength, rxData, rxLength, timeoutMs);
}

#if defined(SBLIB_PLATFORM_LPC11XX)

I2cMasterResult I2cMaster::transfer(const uint8_t address, const uint8_t* txData, const uint32_t txLength,
                                    uint8_t* rxData, const uint32_t rxLength, const uint32_t timeoutMs)
{
    if (!initialized || (address > AddressMax) || (timeoutMs < MinTimeoutMs))
    {
        return I2cMasterResult::InvalidParameter;
    }
    Transfer job{address, txData, txLength, 0, rxData, rxLength, 0, txLength == 0};
    return runTransfer(job, timeoutMs);
}

#endif // SBLIB_PLATFORM_LPC11XX

I2cMasterResult I2cMaster::writeWithRetry(const uint8_t address, const uint8_t* data, const uint32_t length,
                                          const uint32_t timeoutMs)
{
    if ((data == nullptr) || (length == 0))
    {
        return I2cMasterResult::InvalidParameter;
    }
    return transferWithRetry(address, data, length, nullptr, 0, timeoutMs);
}

I2cMasterResult I2cMaster::readWithRetry(const uint8_t address, uint8_t* data, const uint32_t length,
                                         const uint32_t timeoutMs)
{
    if ((data == nullptr) || (length == 0))
    {
        return I2cMasterResult::InvalidParameter;
    }
    return transferWithRetry(address, nullptr, 0, data, length, timeoutMs);
}

I2cMasterResult I2cMaster::writeReadWithRetry(const uint8_t address, const uint8_t* txData, const uint32_t txLength,
                                              uint8_t* rxData, const uint32_t rxLength, const uint32_t timeoutMs)
{
    if ((txData == nullptr) || (txLength == 0) || (rxData == nullptr) || (rxLength == 0))
    {
        return I2cMasterResult::InvalidParameter;
    }
    return transferWithRetry(address, txData, txLength, rxData, rxLength, timeoutMs);
}

I2cMasterResult I2cMaster::transferWithRetry(const uint8_t address, const uint8_t* txData, const uint32_t txLength,
                                             uint8_t* rxData, const uint32_t rxLength, const uint32_t timeoutMs)
{
    I2cMasterResult result = transfer(address, txData, txLength, rxData, rxLength, timeoutMs);
    if ((result == I2cMasterResult::Timeout) || (result == I2cMasterResult::BusError))
    {
        // After a time limit in the middle of a read the slave can still hold SDA low; the controller reset sends
        // no STOP. The second attempt follows whatever the recovery returns.
        recoverBus(timeoutMs);
        result = transfer(address, txData, txLength, rxData, rxLength, timeoutMs);
    }
    else if (result == I2cMasterResult::ArbitrationLost)
    {
        result = transfer(address, txData, txLength, rxData, rxLength, timeoutMs);
    }
    return result;
}

#if defined(SBLIB_PLATFORM_LPC11XX)

// Bus recovery, the same sequence as in rp2350/i2c_master.cpp. Sources: UM10398 15.10.6.4 with Fig 60 (software forces
// up to 9 clock pulses on SCL until the slave releases SDA; SCL held low can only be resolved by the device that holds
// it), RP2350 datasheet 12.2.13.1 step 1 (up to nine clock pulses until SDA is recovered) and step 2 (then a STOP to
// release the bus; step 3, SDA still low after nine pulses, is left to the caller as BusError), UM10204 Rev. 7.0
// 3.1.16 "Bus clear" (nine clock pulses). The START of the next transfer synchronizes the slaves (15.10.6.4).
I2cMasterResult I2cMaster::recoverBus(const uint32_t timeoutMs)
{
    if (!initialized || (timeoutMs < MinTimeoutMs))
    {
        return I2cMasterResult::InvalidParameter;
    }
    const uint32_t start = millis();

    // Controller off, pins as GPIO (open-drain): output latch low, both lines released (direction input)
    LPC_I2C->CONCLR = ConAa | ConSi | ConSta | ConI2en;
    LPC_GPIO0->MASKED_ACCESS[PinSclMask | PinSdaMask] = 0;
    LPC_GPIO0->DIR &= ~(PinSclMask | PinSdaMask);
    setPinFunction(IoconFuncGpio);

    I2cMasterResult result = I2cMasterResult::Ok;
    uint32_t pulses = 0;
    while ((LPC_GPIO0->DATA & PinSdaMask) == 0)
    {
        if (pulses >= RecoveryPulsesMax)
        {
            result = I2cMasterResult::BusError;
            break;
        }
        // SCL held low by a device cannot be resolved by the master (15.10.6.4)
        if (!waitPinHigh(PinSclMask, start, timeoutMs))
        {
            result = I2cMasterResult::Timeout;
            break;
        }
        pullLow(PinSclMask, true);
#ifdef IAP_EMULATION
        if (i2cMasterRecoveryPulseHook != nullptr)
        {
            i2cMasterRecoveryPulseHook(pulses + 1);
        }
#endif
        pullLow(PinSclMask, false);
        ++pulses;
    }

    if (result == I2cMasterResult::Ok)
    {
        if (!waitPinHigh(PinSclMask, start, timeoutMs))
        {
            result = I2cMasterResult::Timeout;
        }
        else
        {
            // STOP: SDA low while SCL is low, SCL released, then SDA released while SCL is high
            pullLow(PinSclMask, true);
            pullLow(PinSdaMask, true);
            LPC_GPIO0->DIR &= ~PinSclMask;
            if (!waitPinHigh(PinSclMask, start, timeoutMs))
            {
                result = I2cMasterResult::Timeout;
            }
            delayMicroseconds(RecoveryHalfPeriodUs);
            pullLow(PinSdaMask, false);
        }
    }

    setPinFunction(IoconFuncI2c);
    resetController();
    return result;
}

#endif // SBLIB_PLATFORM_LPC11XX
