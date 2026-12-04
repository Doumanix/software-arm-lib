/*
 *  bus_test_support.h - Helpers of the KNX bus host tests (test_bus*.cpp): bus start on the
 *                       simulated line, decoding of the TX pin, sending of other devices.
 *                       Implemented in bus_test_support.cpp.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_BUS_TEST_SUPPORT_H_
#define SBLIB_TEST_RP2350_BUS_TEST_SUPPORT_H_

#include <sblib/eib/bus.h>
#include <sblib/eib/bcu_const.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace bustest
{

    constexpr uint32_t BitTime = 104;       // bus.cpp BIT_TIME
    constexpr uint32_t PulseTime = 35;      // bus.cpp BIT_PULSE_TIME
    constexpr uint32_t CharBits = 13;       // start, 8 data, parity, stop, 2 pause
    constexpr uint16_t OwnAddress = 0x1165; // 1.1.101
    constexpr uint16_t GroupAddress = 100;  // 0/0/100

    // Start bit to start bit of our characters: KNX 03_02_02 2.3.1, Figure 39 (tcp) allows 13 bit times - 2 us to
    // 13 bit times + 5 us (1352.2 to 1359.2 us). The library sends on its raster of BIT_TIME = 104 us: 10 bit times
    // up to the stop bit and 313 us (3 bit times of 1/9600 s, rounded) to the next start bit, always 1353 us.
    constexpr uint32_t CharTimeUs = 10 * BitTime + 313;
    constexpr uint32_t AckDelayUs = 1563;               // BIT_TIMES_DELAY(15) after the end of the stop bit

    // n bit times of 1/9600 s (KNX 03_02_02 1.2.2.8, Figure 22) in us, rounded to the nearest us
    constexpr int64_t bitTimesUs(const int64_t n)
    {
        return (n * 1000000 + 4800) / 9600;
    }

    class TestCallback : public CallbackBus
    {
    public:
        void finishedSendingTelegram(const bool successful) override
        {
            ++finished;
            lastSuccessful = successful;
        }
        [[nodiscard]] uint8_t getLayerStatus() const override
        {
            return layerStatus;
        }

        uint8_t layerStatus = BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
        int finished = 0;
        bool lastSuccessful = false;
    };

    // Knows GroupAddress. With a table (tableLength is its first byte, as in BCU1/BCU2) it knows it only from 2 entries on
    class TestAddrTables : public AddrTables
    {
    public:
        int indexOfAddr(const int addr) override
        {
            if (addr == GroupAddress && (!hasTable || tableLength >= 2))
            {
                return 1;
            }
            return -1;
        }
        uint8_t* addrTable() override
        {
            if (hasTable)
            {
                return &tableLength;
            }
            return nullptr;
        }
        uint8_t* assocTable() override { return nullptr; }
        bool readAssocTable(uint32_t, uint8_t*, uint32_t) override { return false; }
        bool readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length) override
        {
            // the table holds only its length byte
            if (!hasTable || (offset + length > 1))
            {
                return false;
            }
            if (length == 1)
            {
                buffer[0] = tableLength;
            }
            return true;
        }

        bool hasTable = false;
        uint8_t tableLength = 0;
    };

    extern TestAddrTables addrTables;
    extern TestCallback callback;
    extern std::unique_ptr<Bus> bus;

    // A decoded character sent by us (from the TX pin)
    struct SentChar
    {
        uint64_t startUs; // start of the start bit pulse
        uint8_t value;
        bool parityOk;
        int maxBitOffsetUs; // largest deviation of a pulse from the 104 us raster
        std::vector<uint32_t> widths;
    };

    struct Pulse
    {
        uint64_t startUs;
        uint32_t widthUs;
    };

    std::vector<Pulse> txPulses();
    // Decode characters from TX pulses (a pulse within +-20 us of the bit raster is a 0 bit)
    std::vector<SentChar> decodePulses(const std::vector<Pulse>& pulses);
    // Decode the characters on the TX pin
    std::vector<SentChar> decodeTx();
    // Another device sends the bytes, first start bit at startUs, 13 bit times per character
    void remoteSend(uint64_t startUs, const std::vector<uint8_t>& bytes);
    std::vector<uint8_t> withChecksum(std::vector<uint8_t> tel);
    // Fresh simulation, bus started and idle
    void startBus(uint32_t echoDelayUs = 2);
    // Duration of the timer interrupt handler of the bus before and after bus.cpp (busy wait), like
    // bus.cpp running from the flash with cache misses (up to about 40 us on the test board)
    extern uint32_t handlerBeforeUs;
    extern uint32_t handlerAfterUs;

    // A group telegram (0/0/100, GroupValueWrite 1) without checksum; sender is set by the bus
    std::vector<uint8_t> groupWrite();
    // Queue a telegram for sending, returns the expected bytes incl. sender and checksum
    std::vector<uint8_t> send(const std::vector<uint8_t>& tel);
    // Run until we sent at least count characters (or maxUs passed)
    std::vector<SentChar> runUntilSent(size_t count, uint64_t maxUs = 100000);
    uint64_t endOfStopBit(uint64_t charStartUs);
    void checkFrame(const std::vector<SentChar>& chars, size_t first, const std::vector<uint8_t>& expected);

} // namespace bustest

#endif /* SBLIB_TEST_RP2350_BUS_TEST_SUPPORT_H_ */
