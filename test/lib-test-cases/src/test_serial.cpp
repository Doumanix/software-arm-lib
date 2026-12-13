/*
 * Unit tests for class Serial: write() with a transmitter that is idle
 *
 * The default emulation sends every byte as soon as write() puts it into the transmit buffer, so the buffer never
 * fills. These tests use Serial::testUseTransmitterModel() and model the NVIC and the UART transmitter in the waits
 * of write() (waitForInterrupt() runs the wait hooks, see cpu-emu/wait_hook.h).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/platform.h>
#include <sblib/serial.h>
#include <sblib/serial_registers.h>

#include <wait_hook.h>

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
