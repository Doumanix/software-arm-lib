/*
 * Unit tests for class Serial: receiving in the UART interrupt and line errors
 *
 * The interrupt handler reads the IIR in a loop until no interrupt is pending. In the host emulation the registers are
 * plain memory: reading the RBR does not change the IIR. The handler calls the hook of Serial::testSetByteReadHook()
 * after each read of the RBR; there ReceiverModel hands over the next byte or clears the interrupt after the last one.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/platform.h>
#include <sblib/serial.h>
#include <sblib/serial_registers.h>

#include <numeric>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /** RingBuffer keeps one entry free, so the receive buffer of 128 bytes holds 127 (ring_buffer.h:161) */
    constexpr uint32_t RECEIVE_BUFFER_BYTES = 127;

    /** Line status of a received byte with an idle transmitter: RDR, THRE and TEMT (UM10398 Table 196) */
    constexpr uint32_t LSR_BYTE_RECEIVED = LSR_RDR | LSR_THRE | LSR_TEMT;

    /**
     * Line status of a valid byte that calls the error callback: an overrun error means that a later byte was lost,
     * the byte in the RBR is valid (UM10398 Table 196, OE).
     */
    constexpr uint32_t LSR_VALID_BYTE = LSR_BYTE_RECEIVED | LSR_OE;

    /** All line error bits of the callback (serial.h, SerialError) */
    constexpr uint8_t ALL_SERIAL_ERRORS =
            SERIAL_OVERRUN_ERROR | SERIAL_PARITY_ERROR | SERIAL_FRAME_ERROR | SERIAL_BREAK_INDICATION;

    /** The character of a break: the line is low for the whole character (UM10398 Table 196, BI) */
    constexpr uint8_t BREAK_CHARACTER = 0x00;

    /** Some received byte */
    constexpr uint8_t RECEIVED_BYTE = 0x5a;

    /** What read() returns with an empty receive buffer (serial.h) */
    constexpr int16_t NOTHING_RECEIVED = -1;

    /** One call of the error callback */
    struct LineError
    {
        uint8_t errorFlags;
        uint8_t faultyByte;
        void* context;
    };

    /**
     * A received byte with line errors. PE, FE and BI belong to the byte at the top of the Rx FIFO, with OE alone the
     * byte is valid and a later byte was lost (UM10398 Table 196).
     */
    struct ByteWithLineError
    {
        const char* name;
        uint32_t lineErrors; //!< Error bits in the LSR
        uint8_t errorFlags;  //!< Error flags the callback gets (serial.h, SerialError)
        uint8_t byte;        //!< The byte in the RBR
        int16_t read;        //!< What read() returns afterwards
    };

    /**
     * @brief Models the UART receiver for the interrupt handler of the global serial port.
     *
     * receive() makes the first byte readable, sets the interrupt pending and runs the handler. After each read of
     * the RBR the model makes the next byte readable; after the last byte it clears the interrupt, so the handler
     * loop ends. The model records each call of the error callback.
     */
    class ReceiverModel
    {
    public:
        ReceiverModel()
        {
            NVIC->ISPR[0] = 0;
            LPC_UART->LSR = LSR_THRE | LSR_TEMT; // Idle transmitter, nothing received
            serial.begin(SERIAL_BAUD_RATE_115200);
            serial.setErrorCallback(&ReceiverModel::onLineError, this);
            Serial::testSetByteReadHook(&ReceiverModel::onByteRead, this);
        }

        ~ReceiverModel()
        {
            Serial::testSetByteReadHook(nullptr, nullptr);
            serial.setErrorCallback(nullptr);
            serial.clearTxBuffer();
            serial.end();
            LPC_UART->LSR = LSR_THRE | LSR_TEMT;
            LPC_UART->IIR = IIR_INTSTATUS;
            LPC_UART->LCR = 0;
            NVIC->ISPR[0] = 0;
        }

        ReceiverModel(const ReceiverModel&) = delete;
        ReceiverModel& operator=(const ReceiverModel&) = delete;

        /**
         * @brief Receive bytes in one UART interrupt.
         *
         * @param interruptId IIR_INTID_RDA, IIR_INTID_CTI or IIR_INTID_RLS
         * @param bytes       The bytes, at least one
         * @param lineStatus  The LSR of each byte
         */
        void receive(const uint32_t interruptId, const std::vector<uint8_t>& bytes, const uint32_t lineStatus)
        {
            REQUIRE_FALSE(bytes.empty());

            pendingBytes = bytes;
            nextByte = 0;
            byteLineStatus = lineStatus;

            presentNextByte();
            LPC_UART->IIR = interruptId; // INTSTATUS clear: interrupt pending
            UART_IRQHandler();
        }

        std::vector<LineError> errors; //!< Calls of the error callback

    private:
        std::vector<uint8_t> pendingBytes;
        size_t nextByte = 0;
        uint32_t byteLineStatus = 0;

        static void onLineError(const uint8_t errorFlags, const uint8_t faultyByte, void* context)
        {
            auto* model = static_cast<ReceiverModel*>(context);
            model->errors.push_back({errorFlags, faultyByte, context});
        }

        static void onByteRead(void* context)
        {
            static_cast<ReceiverModel*>(context)->presentNextByte();
        }

        void presentNextByte()
        {
            if (nextByte < pendingBytes.size())
            {
                LPC_UART->RBR = pendingBytes[nextByte];
                LPC_UART->LSR = byteLineStatus;
                nextByte++;
                return;
            }

            // The handler read the last byte
            LPC_UART->LSR = LSR_THRE | LSR_TEMT;
            LPC_UART->IIR = IIR_INTSTATUS;
        }
    };

    std::vector<uint8_t> countingBytes(const size_t count, const uint8_t first)
    {
        std::vector<uint8_t> bytes(count);
        std::iota(bytes.begin(), bytes.end(), first);
        return bytes;
    }

    /** Reads the received bytes until read() returns -1, at most one more than the receive buffer holds */
    std::vector<uint8_t> readAll()
    {
        std::vector<uint8_t> bytes;
        for (uint32_t i = 0; i <= RECEIVE_BUFFER_BYTES; i++)
        {
            const int16_t ch = serial.read();
            if (ch < 0)
            {
                break;
            }
            bytes.push_back(static_cast<uint8_t>(ch));
        }
        return bytes;
    }
} // namespace

TEST_CASE("Serial:: bytes received in the interrupt are read in order", "[serial]")
{
    ReceiverModel model;
    const std::vector<uint8_t> data = countingBytes(3, 1);

    SECTION("receive data available (RDA)")
    {
        model.receive(IIR_INTID_RDA, data, LSR_VALID_BYTE);
    }

    SECTION("character timeout (CTI)")
    {
        model.receive(IIR_INTID_CTI, data, LSR_VALID_BYTE);
    }

    CHECK(model.errors.size() == data.size());
    CHECK(serial.available() == data.size());
    CHECK(serial.peek() == data[0]);
    CHECK(serial.available() == data.size()); // peek() does not take the byte
    CHECK(serial.read() == data[0]);
    CHECK(serial.peek() == data[1]);
    CHECK(serial.read() == data[1]);
    CHECK(serial.read() == data[2]);
    CHECK(serial.available() == 0);
    CHECK(serial.read() == -1);
    CHECK(serial.peek() == -1);
}

TEST_CASE("Serial:: bytes without a line error are received without calling the error callback", "[serial]")
{
    ReceiverModel model;
    const std::vector<uint8_t> data = countingBytes(3, 1);

    SECTION("receive data available (RDA)")
    {
        model.receive(IIR_INTID_RDA, data, LSR_BYTE_RECEIVED);
    }

    SECTION("character timeout (CTI)")
    {
        model.receive(IIR_INTID_CTI, data, LSR_BYTE_RECEIVED);
    }

    CHECK(model.errors.empty());
    CHECK(serial.available() == data.size());
    CHECK(readAll() == data);
}

TEST_CASE("Serial:: a line error without an error callback ends the interrupt", "[serial]")
{
    ReceiverModel model;
    serial.setErrorCallback(nullptr);

    SECTION("parity error: the byte is dropped")
    {
        model.receive(IIR_INTID_RLS, {RECEIVED_BYTE}, LSR_BYTE_RECEIVED | LSR_PE);
        CHECK(serial.available() == 0);
    }

    SECTION("overrun error alone: the byte is kept")
    {
        model.receive(IIR_INTID_RLS, {RECEIVED_BYTE}, LSR_BYTE_RECEIVED | LSR_OE);
        CHECK(serial.read() == RECEIVED_BYTE);
        CHECK(serial.available() == 0);
    }

    // The next byte is received
    model.receive(IIR_INTID_RDA, {RECEIVED_BYTE}, LSR_BYTE_RECEIVED);
    CHECK(serial.read() == RECEIVED_BYTE);
}

TEST_CASE("Serial:: bytes of several interrupts are read in order across the end of the receive buffer", "[serial]")
{
    ReceiverModel model;
    const std::vector<uint8_t> first = countingBytes(100, 0);
    const std::vector<uint8_t> second = countingBytes(100, 100);

    model.receive(IIR_INTID_RDA, first, LSR_VALID_BYTE);
    CHECK(readAll() == first);

    model.receive(IIR_INTID_CTI, second, LSR_VALID_BYTE);
    CHECK(serial.available() == second.size());
    CHECK(readAll() == second);
}

TEST_CASE("Serial:: a full receive buffer keeps the older bytes and drops the newer", "[serial]")
{
    ReceiverModel model;
    const std::vector<uint8_t> data = countingBytes(RECEIVE_BUFFER_BYTES + 3, 0);

    model.receive(IIR_INTID_RDA, data, LSR_VALID_BYTE);

    CHECK(model.errors.size() == data.size()); // the handler reads every byte from the RBR
    CHECK(serial.available() == RECEIVE_BUFFER_BYTES);
    const std::vector<uint8_t> kept(data.begin(), data.begin() + RECEIVE_BUFFER_BYTES);
    CHECK(readAll() == kept);

    // With space again the next byte is kept
    model.receive(IIR_INTID_RDA, {RECEIVED_BYTE}, LSR_VALID_BYTE);
    CHECK(serial.read() == RECEIVED_BYTE);
}

TEST_CASE("Serial:: clearRxBuffer() drops the received bytes", "[serial]")
{
    ReceiverModel model;
    const std::vector<uint8_t> data = countingBytes(3, 1);
    model.receive(IIR_INTID_RDA, data, LSR_VALID_BYTE);
    REQUIRE(serial.available() == data.size());

    serial.clearRxBuffer();
    CHECK(serial.available() == 0);
    CHECK(serial.read() == -1);
    CHECK(serial.peek() == -1);

    model.receive(IIR_INTID_RDA, {RECEIVED_BYTE}, LSR_VALID_BYTE);
    CHECK(serial.read() == RECEIVED_BYTE);
}

TEST_CASE("Serial:: a second begin() drops the received bytes and sets the new line control", "[serial]")
{
    ReceiverModel model;
    const std::vector<uint8_t> data = countingBytes(3, 1);
    model.receive(IIR_INTID_RDA, data, LSR_VALID_BYTE);
    REQUIRE(serial.available() == data.size());

    serial.begin(SERIAL_BAUD_RATE_9600, SERIAL_7E1);
    CHECK(serial.enabled());
    CHECK(LPC_UART->LCR == SERIAL_7E1);
    CHECK(serial.available() == 0);
    CHECK(serial.read() == -1);

    model.receive(IIR_INTID_RDA, {RECEIVED_BYTE}, LSR_VALID_BYTE);
    CHECK(serial.read() == RECEIVED_BYTE);
}

TEST_CASE("Serial:: a line status interrupt passes the error, the faulty byte and the context", "[serial]")
{
    ReceiverModel model;
    uint32_t lineStatus = 0;
    uint8_t expectedError = 0;
    uint8_t faultyByte = RECEIVED_BYTE;

    SECTION("parity error")
    {
        lineStatus = LSR_BYTE_RECEIVED | LSR_PE;
        expectedError = SERIAL_PARITY_ERROR;
    }

    SECTION("framing error")
    {
        lineStatus = LSR_BYTE_RECEIVED | LSR_FE;
        expectedError = SERIAL_FRAME_ERROR;
    }

    SECTION("break")
    {
        lineStatus = LSR_BYTE_RECEIVED | LSR_BI;
        expectedError = SERIAL_BREAK_INDICATION;
        faultyByte = BREAK_CHARACTER;
    }

    model.receive(IIR_INTID_RLS, {faultyByte}, lineStatus);

    REQUIRE(model.errors.size() == 1);
    CHECK(model.errors[0].errorFlags == expectedError);
    CHECK(model.errors[0].faultyByte == faultyByte);
    CHECK(model.errors[0].context == &model);
    CHECK(serial.available() == 0); // the faulty byte is not received
}

TEST_CASE("Serial:: each receive interrupt keeps a byte with an overrun error alone and drops one with PE, FE or BI",
          "[serial]")
{
    const uint32_t interruptId = GENERATE(as<uint32_t>{}, IIR_INTID_RLS, IIR_INTID_RDA, IIR_INTID_CTI);
    const ByteWithLineError byteWithError = GENERATE(values<ByteWithLineError>({
        {"overrun", LSR_OE, SERIAL_OVERRUN_ERROR, RECEIVED_BYTE, RECEIVED_BYTE},
        {"parity", LSR_PE, SERIAL_PARITY_ERROR, RECEIVED_BYTE, NOTHING_RECEIVED},
        {"framing", LSR_FE, SERIAL_FRAME_ERROR, RECEIVED_BYTE, NOTHING_RECEIVED},
        {"break", LSR_BI, SERIAL_BREAK_INDICATION, BREAK_CHARACTER, NOTHING_RECEIVED},
        {"overrun and parity", LSR_OE | LSR_PE, SERIAL_OVERRUN_ERROR | SERIAL_PARITY_ERROR, RECEIVED_BYTE,
         NOTHING_RECEIVED},
    }));
    CAPTURE(interruptId, byteWithError.name);
    ReceiverModel model;

    model.receive(interruptId, {byteWithError.byte}, LSR_BYTE_RECEIVED | byteWithError.lineErrors);

    REQUIRE(model.errors.size() == 1);
    CHECK(model.errors[0].errorFlags == byteWithError.errorFlags);
    CHECK(model.errors[0].faultyByte == byteWithError.byte);
    CHECK(serial.read() == byteWithError.read);
    CHECK(serial.read() == NOTHING_RECEIVED);
}

TEST_CASE("Serial:: the error callback gets only the line error bits of the LSR", "[serial]")
{
    ReceiverModel model;
    const uint32_t lineStatus = LSR_BYTE_RECEIVED | LSR_OE | LSR_PE | LSR_FE | LSR_BI | LSR_RXFE;

    model.receive(IIR_INTID_RLS, {RECEIVED_BYTE}, lineStatus);

    REQUIRE(model.errors.size() == 1);
    CHECK(model.errors[0].errorFlags == ALL_SERIAL_ERRORS);
}
