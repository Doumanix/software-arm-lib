/*
 * Unit tests for class Serial: write() with a transmitter that is idle, the use before begin() and after end(),
 * the baud rate registers, sendBreak() and clearTxBuffer(). The receiver is tested in test_serial_receive.cpp.
 *
 * The default emulation sends every byte as soon as write() puts it into the transmit buffer, so the buffer never
 * fills. These tests use Serial::testUseTransmitterModel() and model the NVIC and the UART transmitter in the waits
 * of write() (waitForInterrupt() runs the wait hooks, see cpu-emu/wait_hook.h).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/digital_pin.h>
#include <sblib/platform.h>
#include <sblib/serial.h>
#include <sblib/serial_registers.h>

#include <wait_hook.h>

#include <cmath>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /** RingBuffer keeps one entry free, so the transmit buffer of 128 bytes holds 127 (ring_buffer.h:161) */
    constexpr uint32_t TransmitBufferBytes = 127;

    /** Bit of the UART interrupt in the NVIC registers, as setPendingInterrupt() sets it (interrupt.h) */
    constexpr uint32_t UartIrqBit = uint32_t{1} << (UART_IRQn & 0x1f);

    /** Bound for running the interrupts after write(): far more than a transmit buffer needs */
    constexpr uint32_t MaxInterrupts = 1000;

    /**
     * @brief Models the NVIC and the UART transmitter while write() waits for space in the transmit buffer.
     *
     * In each wait:
     * - A UART interrupt set pending with setPendingInterrupt() runs first, on the target it runs before the WFI.
     * - Then the next interrupt wakes the CPU. While the Tx FIFO holds bytes, that is the THRE interrupt after they
     *   were sent. An idle transmitter raises no interrupt, the SysTick and the bus interrupt make no space in the
     *   transmit buffer: write() would wait until a byte is received. The model counts this as a stall and then runs
     *   the interrupt handler, as a received byte would, so the test ends.
     */
    class TransmitterModel
    {
    public:
        TransmitterModel() :
            hook([this](bool) { return waitForInterrupt(); })
        {
            Serial::testUseTransmitterModel(true);
            Serial::testClearSentBytes();
            NVIC->ISPR[0] = 0;
            LPC_UART->LSR = LSR_THRE | LSR_TEMT; // Idle transmitter, nothing received
            serial.begin(SERIAL_BAUD_RATE_115200);
        }

        ~TransmitterModel()
        {
            serial.clearTxBuffer();
            serial.end();
            NVIC->ISPR[0] = 0;
            Serial::testUseTransmitterModel(false);
            Serial::testClearSentBytes();
        }

        TransmitterModel(const TransmitterModel&) = delete;
        TransmitterModel& operator=(const TransmitterModel&) = delete;

        /**
         * @brief Run the interrupts after write() returned, until the transmitter is idle.
         */
        void runInterrupts()
        {
            for (uint32_t i = 0; i < MaxInterrupts && (uartInterruptPending() || txFifoBusy); i++)
            {
                if (uartInterruptPending())
                {
                    runPendingInterrupt();
                }
                else
                {
                    sendTxFifo();
                }
            }
        }

        uint32_t stalls = 0; //!< Waits in which no interrupt could make space in the transmit buffer

    private:
        WaitHook hook;
        bool txFifoBusy = false; //!< The interrupt handler wrote bytes to the Tx FIFO that are not sent yet

        static bool uartInterruptPending() { return (NVIC->ISPR[0] & UartIrqBit) != 0; }

        bool waitForInterrupt()
        {
            if (uartInterruptPending())
            {
                runPendingInterrupt();
            }

            if (txFifoBusy)
            {
                sendTxFifo();
            }
            else
            {
                stalls++;
                runHandler();
            }
            return true;
        }

        void runPendingInterrupt()
        {
            NVIC->ISPR[0] &= ~UartIrqBit;
            runHandler();
        }

        /** The Tx FIFO was sent: the THR is empty and the THRE interrupt is pending (IIR bit 0 low) */
        void sendTxFifo()
        {
            txFifoBusy = false;
            LPC_UART->LSR |= LSR_THRE;
            LPC_UART->IIR = IIR_INTID_THRE;
            runHandler();
        }

        void runHandler()
        {
            const size_t sentBefore = Serial::testGetSentBytes().size();
            UART_IRQHandler();
            if (Serial::testGetSentBytes().size() != sentBefore)
            {
                txFifoBusy = true;
            }

            // The THR is empty only when the Tx FIFO was sent
            if (txFifoBusy)
            {
                LPC_UART->LSR &= ~LSR_THRE;
            }
            else
            {
                LPC_UART->LSR |= LSR_THRE;
            }
        }
    };

    std::vector<uint8_t> testBytes(const uint32_t count, const uint8_t first)
    {
        std::vector<uint8_t> bytes;
        for (uint32_t i = 0; i < count; i++)
        {
            bytes.push_back(static_cast<uint8_t>(first + i));
        }
        return bytes;
    }

    /** Reset value of SYSAHBCLKDIV: the system clock is the main clock (UM10398 Table 20) */
    constexpr uint32_t SYSAHBCLKDIV_RESET_VALUE = 1;

    /** UARTCLKDIV that passes the main clock undivided to UART_PCLK (UM10398 Table 23) */
    constexpr uint32_t UARTCLKDIV_UNDIVIDED = 1;

    /** A baud rate without a fixed setting in begin() */
    constexpr uint32_t BAUD_RATE_WITHOUT_SETTING = 14400;

    /** UART_PCLK: main clock of the emulation (SystemCoreClock, cpu-emu/system_lpc11xx.cpp:36), UARTCLKDIV 1 */
    constexpr double UART_PCLK_HZ = 48000000.0;

    /** The baud rate generator divides UART_PCLK by 16 (UM10398 13.5.15, formula of the baud rate) */
    constexpr double PCLK_CYCLES_PER_BIT = 16.0;

    /** Position of MULVAL in the FDR (UM10398 Table 200); serial_registers.h names only the masks */
    constexpr uint32_t FDR_MULVAL_Pos = 4;

    /** Smallest DLL with an active fractional divider and DLM 0 (UM10398 13.5.15) */
    constexpr uint32_t MIN_DLL_WITH_FRACTIONAL_DIVIDER = 3;

    /**
     * Largest relative deviation of the baud rate from the requested rate. The divider algorithm of the manual
     * reaches less than 1.1 % (UM10398 13.5.15.1), a fixed setting must not be worse.
     */
    constexpr double MAX_BAUD_RATE_DEVIATION = 0.011;

    /** Function bits FUNC and hysteresis bit HYS of an IOCON pin register (UM10398 Table 112, Table 113) */
    constexpr uint32_t IOCON_FUNC_Msk = 0x07;
    constexpr uint32_t IOCON_HYS_Msk = 1 << 5;

    /** FUNC value of RXD on PIO2_7 and of TXD on PIO2_8 (UM10398 Table 112, Table 113) */
    constexpr uint32_t IOCON_PIO2_7_FUNC_RXD = 0x2;
    constexpr uint32_t IOCON_PIO2_8_FUNC_TXD = 0x2;

    /** RXD_LOC value that selects PIO2_7 for RXD (UM10398 Table 158) */
    constexpr uint32_t IOCON_RXD_LOC_PIO2_7 = 0x1;

    /** Duration of the break in sendBreak(); the host emulation does not measure it */
    constexpr uint32_t BREAK_MICROSECONDS = 1000;

    /** Waits of sendBreak() until the model empties the transmitter */
    constexpr uint32_t WAITS_UNTIL_TRANSMITTER_EMPTY = 3;

    /**
     * @brief Stops the serial port before and after a test case and sets SYSAHBCLKDIV to its reset value, as
     *        begin() computes the divisor latch from it.
     */
    class StoppedSerialPort
    {
    public:
        StoppedSerialPort() :
            savedAhbClockDivider(LPC_SYSCON->SYSAHBCLKDIV)
        {
            stop();
            LPC_SYSCON->SYSAHBCLKDIV = SYSAHBCLKDIV_RESET_VALUE;
        }

        ~StoppedSerialPort()
        {
            stop();
            LPC_SYSCON->SYSAHBCLKDIV = savedAhbClockDivider;
        }

        StoppedSerialPort(const StoppedSerialPort&) = delete;
        StoppedSerialPort& operator=(const StoppedSerialPort&) = delete;

    private:
        const uint32_t savedAhbClockDivider;

        static void stop()
        {
            serial.clearTxBuffer();
            serial.end();
            NVIC->ISPR[0] = 0;
            LPC_UART->LSR = LSR_THRE | LSR_TEMT; // Idle transmitter, nothing received
            LPC_UART->IIR = IIR_INTSTATUS;
            LPC_UART->LCR = 0;
            Serial::testClearSentBytes();
        }
    };

    /**
     * @brief Saves the registers that setRxPin(PIO2_7) and setTxPin(PIO2_8) change and restores them.
     */
    class SavedUartPins
    {
    public:
        SavedUartPins() :
            rxIocon(*ioconPointer(PIO2_7)),
            txIocon(*ioconPointer(PIO2_8)),
            rxLocation(LPC_IOCON->RXD_LOC),
            port2Direction(LPC_GPIO2->DIR)
        {}

        ~SavedUartPins()
        {
            *ioconPointer(PIO2_7) = rxIocon;
            *ioconPointer(PIO2_8) = txIocon;
            LPC_IOCON->RXD_LOC = rxLocation;
            LPC_GPIO2->DIR = port2Direction;
        }

        SavedUartPins(const SavedUartPins&) = delete;
        SavedUartPins& operator=(const SavedUartPins&) = delete;

    private:
        const uint32_t rxIocon;
        const uint32_t txIocon;
        const uint32_t rxLocation;
        const uint32_t port2Direction;
    };

    /**
     * @brief Records the break control bit in each wait of sendBreak() and empties the transmitter after
     *        a number of waits.
     */
    class BreakObserver
    {
    public:
        explicit BreakObserver(const uint32_t waitsUntilTransmitterEmpty) :
            waitsUntilTransmitterEmpty(waitsUntilTransmitterEmpty),
            hook([this](bool) { return onWait(); })
        {}

        uint32_t waits = 0;                  //!< Waits of sendBreak(), in the transmitter loop and in the delay
        uint32_t waitsWithBreak = 0;         //!< Waits with the break control bit set
        uint32_t breakWhileTransmitting = 0; //!< Waits with the break control bit set and TEMT clear

    private:
        const uint32_t waitsUntilTransmitterEmpty;
        WaitHook hook;

        bool onWait()
        {
            waits++;
            const bool breakOn = (LPC_UART->LCR & LCR_BC) != 0;
            const bool transmitterEmpty = (LPC_UART->LSR & LSR_TEMT) != 0;
            if (breakOn)
            {
                waitsWithBreak++;
            }
            if (breakOn && !transmitterEmpty)
            {
                breakWhileTransmitting++;
            }

            // Bound of the wait for TEMT in sendBreak()
            if (waits >= waitsUntilTransmitterEmpty)
            {
                LPC_UART->LSR |= LSR_TEMT;
            }
            return false;
        }
    };

    /**
     * @brief Baud rate from the registers (UM10398 13.5.15), with DLM 0.
     */
    double baudRateFromRegisters(const uint32_t divisorLatchLow, const uint32_t fractionalDivider)
    {
        const double divAddVal = fractionalDivider & FDR_DIVADDVAL_MASK;
        const double mulVal = (fractionalDivider & FDR_MULVAL_MASK) >> FDR_MULVAL_Pos;
        return UART_PCLK_HZ / (PCLK_CYCLES_PER_BIT * divisorLatchLow * (1.0 + divAddVal / mulVal));
    }
} // namespace

TEST_CASE("Serial:: write(data, count) of more than the transmit buffer with an idle transmitter", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> data = testBytes(200, 0);

    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == data.size());
    model.runInterrupts();

    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == data);
}

TEST_CASE("Serial:: write(data, count) of exactly the transmit buffer with an idle transmitter", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> data = testBytes(TransmitBufferBytes, 1);

    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == data.size());
    model.runInterrupts();

    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == data);
}

TEST_CASE("Serial:: write(data, count) of one byte more than the transmit buffer with an idle transmitter", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> data = testBytes(TransmitBufferBytes + 1, 2);

    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == data.size());
    model.runInterrupts();

    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == data);
}

TEST_CASE("Serial:: write(ch) and write(data, count) mixed with an idle transmitter", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> data = testBytes(150, 3);

    CHECK(serial.write('a') == 1);
    model.runInterrupts();
    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == data.size());
    CHECK(serial.write('z') == 1);
    model.runInterrupts();

    std::vector<uint8_t> expected{'a'};
    expected.insert(expected.end(), data.begin(), data.end());
    expected.push_back('z');
    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == expected);
}

TEST_CASE("Serial:: write(data, count) of more than the transmit buffer into a partly filled ring", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> first = testBytes(40, 10);
    const std::vector<uint8_t> data = testBytes(200, 100);

    CHECK(serial.write(first.data(), static_cast<uint32_t>(first.size())) == first.size());
    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == data.size());
    model.runInterrupts();

    std::vector<uint8_t> expected = first;
    expected.insert(expected.end(), data.begin(), data.end());
    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == expected);
}

TEST_CASE("Serial:: two write(data, count) of more than the transmit buffer in a row", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> first = testBytes(TransmitBufferBytes + 80, 20);
    const std::vector<uint8_t> second = testBytes(TransmitBufferBytes + 80, 150);

    CHECK(serial.write(first.data(), static_cast<uint32_t>(first.size())) == first.size());
    CHECK(serial.write(second.data(), static_cast<uint32_t>(second.size())) == second.size());
    model.runInterrupts();

    std::vector<uint8_t> expected = first;
    expected.insert(expected.end(), second.begin(), second.end());
    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == expected);
}

TEST_CASE("Serial:: write(data, count) with a count of zero writes nothing", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> data = testBytes(8, 50);

    CHECK(serial.write(data.data(), 0) == 0);
    CHECK((NVIC->ISPR[0] & UartIrqBit) == 0); // does not start the transmitter
    model.runInterrupts();
    CHECK(Serial::testGetSentBytes().empty());

    CHECK(serial.write('a') == 1);
    model.runInterrupts();
    CHECK(serial.write(data.data(), 0) == 0);
    model.runInterrupts();

    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == std::vector<uint8_t>{'a'});
}

TEST_CASE("Serial:: clearTxBuffer() drops the bytes that were not sent yet", "[serial]")
{
    TransmitterModel model;
    const std::vector<uint8_t> data = testBytes(10, 60);

    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == data.size());
    serial.clearTxBuffer();
    model.runInterrupts();
    CHECK(Serial::testGetSentBytes().empty());

    CHECK(serial.write('b') == 1);
    model.runInterrupts();

    CHECK(model.stalls == 0);
    CHECK(Serial::testGetSentBytes() == std::vector<uint8_t>{'b'});
}

TEST_CASE("Serial:: read, peek, available and write before begin() and after end()", "[serial]")
{
    StoppedSerialPort port;
    const std::vector<uint8_t> data = testBytes(3, 1);

    SECTION("before begin()")
    {
        // The test cases end the global serial port, so here it was not begun or ended as in the other section
    }

    SECTION("after end()")
    {
        serial.begin(SERIAL_BAUD_RATE_115200);
        REQUIRE(serial.enabled());
        serial.end();
        CHECK((LPC_SYSCON->SYSAHBCLKCTRL & UART_CLOCK_ENABLE) == 0);
    }

    // Without buffers these return at once
    serial.clearBuffers();
    serial.flush();

    CHECK_FALSE(serial.enabled());
    CHECK_FALSE(static_cast<bool>(serial));
    CHECK(serial.read() == -1);
    CHECK(serial.peek() == -1);
    CHECK(serial.available() == 0);
    CHECK(serial.write('a') == 0);
    CHECK(serial.write(data.data(), static_cast<uint32_t>(data.size())) == 0);
    CHECK(Serial::testGetSentBytes().empty());
}

TEST_CASE("Serial:: setRxPin() and setTxPin() end a running serial port", "[serial]")
{
    StoppedSerialPort port;
    SavedUartPins pins;
    serial.begin(SERIAL_BAUD_RATE_115200);
    REQUIRE(serial.enabled());

    SECTION("setRxPin()")
    {
        serial.setRxPin(PIO2_7);
        CHECK((*ioconPointer(PIO2_7) & IOCON_FUNC_Msk) == IOCON_PIO2_7_FUNC_RXD);
        CHECK((*ioconPointer(PIO2_7) & IOCON_HYS_Msk) != 0);
        CHECK(LPC_IOCON->RXD_LOC == IOCON_RXD_LOC_PIO2_7);
    }

    SECTION("setTxPin()")
    {
        serial.setTxPin(PIO2_8);
        CHECK((*ioconPointer(PIO2_8) & IOCON_FUNC_Msk) == IOCON_PIO2_8_FUNC_TXD);
    }

    // The serial port stays ended until the next begin()
    CHECK_FALSE(serial.enabled());
    CHECK((LPC_SYSCON->SYSAHBCLKCTRL & UART_CLOCK_ENABLE) == 0);
    CHECK(serial.available() == 0);
    CHECK(serial.read() == -1);
    CHECK(serial.write('a') == 0);
}

TEST_CASE("Serial:: begin() sets the clock, the line control and the baud rate registers", "[serial]")
{
    StoppedSerialPort port;

    /**
     * DLL and FDR of today's settings (serial.cpp:169-194). DLM is not checked: in the host emulation DLM and IER
     * are one word (lpc11xx_registers.h), and begin() writes IER after DLM. 1200 to 9600 baud have a divisor latch
     * of 256 or more, their DLL is the low byte.
     */
    struct BaudRateRegisters
    {
        SerialBaudRate baudRate;
        uint32_t divisorLatchLow;
        uint32_t fractionalDivider;
    };

    const std::vector<BaudRateRegisters> settings = {
            {SERIAL_BAUD_RATE_1200, 0xc4, 0x10}, {SERIAL_BAUD_RATE_2400, 0xe2, 0x10},
            {SERIAL_BAUD_RATE_4800, 0x71, 0x10}, {SERIAL_BAUD_RATE_9600, 0x38, 0x10},
            {SERIAL_BAUD_RATE_19200, 156, 0x10}, {SERIAL_BAUD_RATE_28800, 104, 0x10},
            {SERIAL_BAUD_RATE_38400, 78, 0x10},  {SERIAL_BAUD_RATE_57600, 52, 0x10},
            {SERIAL_BAUD_RATE_76800, 39, 0x10},  {SERIAL_BAUD_RATE_115200, 26, 0x10},
            {SERIAL_BAUD_RATE_230400, 13, 0x10}, {SERIAL_BAUD_RATE_460800, 5, 0xa3},
            {SERIAL_BAUD_RATE_576000, 3, 0xfb},  {SERIAL_BAUD_RATE_661765, 4, 0xf2},
            {SERIAL_BAUD_RATE_750000, 4, 0x10},  {SERIAL_BAUD_RATE_921600, 3, 0xc1},
            {SERIAL_BAUD_RATE_1000000, 3, 0x10}, {SERIAL_BAUD_RATE_1500000, 2, 0x10},
    };

    for (const BaudRateRegisters& setting: settings)
    {
        CAPTURE(setting.baudRate);
        serial.begin(setting.baudRate, SERIAL_8E1);

        CHECK(serial.enabled());
        CHECK((LPC_SYSCON->SYSAHBCLKCTRL & UART_CLOCK_ENABLE) != 0);
        CHECK(LPC_SYSCON->UARTCLKDIV == UARTCLKDIV_UNDIVIDED);
        CHECK(LPC_UART->LCR == SERIAL_8E1); // DLAB is clear again
        CHECK(LPC_UART->DLL == setting.divisorLatchLow);
        CHECK(LPC_UART->FDR == setting.fractionalDivider);
    }
}

TEST_CASE("Serial:: the baud rate from the registers is within 1.1 percent of the requested rate", "[serial]")
{
    StoppedSerialPort port;

    // Rates with a divisor latch below 256, so that DLM is 0 (see the test case above), and one without a fixed setting
    const std::vector<uint32_t> baudRates = {
            SERIAL_BAUD_RATE_19200,   SERIAL_BAUD_RATE_28800,   SERIAL_BAUD_RATE_38400,    SERIAL_BAUD_RATE_57600,
            SERIAL_BAUD_RATE_76800,   SERIAL_BAUD_RATE_115200,  SERIAL_BAUD_RATE_230400,   SERIAL_BAUD_RATE_460800,
            SERIAL_BAUD_RATE_576000,  SERIAL_BAUD_RATE_661765,  SERIAL_BAUD_RATE_750000,   SERIAL_BAUD_RATE_921600,
            SERIAL_BAUD_RATE_1000000, SERIAL_BAUD_RATE_1500000, BAUD_RATE_WITHOUT_SETTING,
    };

    for (const uint32_t baudRate: baudRates)
    {
        CAPTURE(baudRate);
        serial.begin(baudRate);

        const uint32_t divisorLatchLow = LPC_UART->DLL;
        const uint32_t fractionalDivider = LPC_UART->FDR;
        const uint32_t divAddVal = fractionalDivider & FDR_DIVADDVAL_MASK;
        const uint32_t mulVal = (fractionalDivider & FDR_MULVAL_MASK) >> FDR_MULVAL_Pos;

        // Conditions of UM10398 13.5.15
        REQUIRE(mulVal >= 1);
        CHECK(divAddVal < mulVal);
        CHECK((divAddVal == 0 || divisorLatchLow >= MIN_DLL_WITH_FRACTIONAL_DIVIDER));
        REQUIRE(divisorLatchLow > 0);

        const double deviation = baudRateFromRegisters(divisorLatchLow, fractionalDivider) / baudRate - 1.0;
        CAPTURE(deviation);
        CHECK(std::fabs(deviation) < MAX_BAUD_RATE_DEVIATION);
    }
}

TEST_CASE("Serial:: sendBreak() sets the break control bit after the transmitter is empty", "[serial]")
{
    StoppedSerialPort port;
    serial.begin(SERIAL_BAUD_RATE_115200, SERIAL_8E1);

    SECTION("transmitter empty")
    {
        BreakObserver observer(0);
        serial.sendBreak(BREAK_MICROSECONDS);

        CHECK(observer.waits == 1); // only the delay of the break
        CHECK(observer.waitsWithBreak == 1);
    }

    SECTION("transmitter still sending")
    {
        LPC_UART->LSR = LSR_THRE; // TEMT clear: the shift register is sending
        BreakObserver observer(WAITS_UNTIL_TRANSMITTER_EMPTY);
        serial.sendBreak(BREAK_MICROSECONDS);

        CHECK(observer.waits == WAITS_UNTIL_TRANSMITTER_EMPTY + 1);
        CHECK(observer.waitsWithBreak == 1);
        CHECK(observer.breakWhileTransmitting == 0);
    }

    CHECK(LPC_UART->LCR == SERIAL_8E1); // break control clear, the line control unchanged
}
