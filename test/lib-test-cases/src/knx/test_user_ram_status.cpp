/*
 *  test_user_ram_status.cpp - The system status of the user RAM at the absolute address 0060h
 *                             (KNX 3/5/1 4.26.3.2, 9/4/1 3.1.10.2.1.2 and 5.1.2.12.3, 6 4.4.1.1) for BCU 1, BCU 2
 *                             and mask 0701h; for mask 0705h and System B 0060h is our choice.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/bits.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/userRam.h>
#include <algorithm>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{

    using Data = std::vector<uint8_t>;

    constexpr uint32_t StatusAddress = 0x60;
    constexpr size_t BufferSize = 32;

    void (*scenario)() = nullptr; //!< test steps that run on the initialized BCU under test

    void runScenario([[maybe_unused]] void* state, [[maybe_unused]] const unsigned int param)
    {
        scenario();
    }

    void tcSetup(Telegram* tel, const uint16_t telCount)
    {
        bcuUnderTest->setOwnAddress(0xA000); // 10.0.0
        telegramPreparation(bcuUnderTest, tel, telCount);
    }

    Telegram scenarioTelegrams[] =
    {
        {LOOP, 0, 0, 0, runScenario, {}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Test_Case scenarioTestCase =
    {
        "user RAM status",
        0x0004, 0x2060, 0x01,
        0,       // powerOnDelay
        nullptr, // eepromSetup
        tcSetup,
        nullptr,
        nullptr,
        nullptr,
        scenarioTelegrams
    };

    /**
     * @brief Run test steps on a new BCU of the given type.
     * @param bcuType BCU type
     * @param steps   Test steps, they use @ref bcuUnderTest
     */
    void run(const BcuType bcuType, void (*steps)())
    {
        scenario = steps;
        executeTest(bcuType, &scenarioTestCase);
        scenario = nullptr;
    }

    UserRam& ram()
    {
        return *bcuUnderTest->userRam;
    }

    /** @return The RAM byte at the absolute @p address, without the status */
    uint8_t& ramByte(const uint32_t address)
    {
        return ram().userRamData[address - ram().startAddr()];
    }

    /**
     * @brief A_Memory_Read over processApci() like a received standard frame.
     * @return The octets of the A_Memory_Response, empty for a response with number 0
     */
    Data memoryRead(const uint32_t address, const uint8_t count)
    {
        uint8_t telegram[BufferSize] = {};
        uint8_t sendBuffer[BufferSize] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[7] = count;
        telegram[8] = HIGH_BYTE(address);
        telegram[9] = lowByte(address);
        REQUIRE(bcuUnderTest->processApci(APCI_MEMORY_READ_PDU, telegram, 10 + 1, sendBuffer));

        const uint8_t responseCount = sendBuffer[7] & 0x0f;
        REQUIRE(makeWord(sendBuffer[8], sendBuffer[9]) == address);
        return Data(&sendBuffer[10], &sendBuffer[10 + responseCount]);
    }

    /** @brief A_Memory_Write over processApci() like a received standard frame. */
    void memoryWrite(const uint32_t address, const Data& data)
    {
        uint8_t telegram[BufferSize] = {};
        uint8_t sendBuffer[BufferSize] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[7] = static_cast<uint8_t>(0x80 | data.size());
        telegram[8] = HIGH_BYTE(address);
        telegram[9] = lowByte(address);
        std::copy(data.begin(), data.end(), &telegram[10]);
        // the telegram length includes the checksum, like the one of a received telegram
        bcuUnderTest->processApci(APCI_MEMORY_WRITE_PDU, telegram, static_cast<TelegramLength>(10 + data.size() + 1),
                                  sendBuffer);
    }

    // a single byte at 0060h is the status, also with fill()
    void statusSingleByte()
    {
        ram().status() = 0x5A;
        CHECK(ram().read<uint8_t>(StatusAddress, ByteOrder::littleEndian) == 0x5A);
        CHECK(ram().getUInt8(StatusAddress) == 0x5A);

        CHECK(ram().write<uint8_t>(StatusAddress, 0xA5, ByteOrder::littleEndian));
        CHECK(ram().status() == 0xA5);

        const uint8_t value = 0x3C;
        CHECK(ram().write(StatusAddress, &value, 1));
        CHECK(ram().status() == 0x3C);

        CHECK(ram().fill(StatusAddress, 1, 0xC3));
        CHECK(ram().status() == 0xC3);
    }

    // A_Memory_Read/Write at 0060h access the status
    void statusMemoryService()
    {
        ram().status() = 0x5A;
        CHECK(memoryRead(StatusAddress, 1) == Data {0x5A});

        memoryWrite(StatusAddress, {0x2B});
        CHECK(ram().status() == 0x2B);
    }

    // BCU 1 and BCU 2: the status is part of a block of the user RAM
    void statusInBlock()
    {
        const Data bytes = {0xA1, 0xA2, 0xA3, 0xA8, 0xB0};
        for (uint32_t i = 0; i < bytes.size(); i++)
        {
            ramByte(0x5E + i) = bytes[i];
        }
        ram().status() = 0x5A;
        const Data expected = {0xA1, 0xA2, 0x5A, 0xA8, 0xB0};

        Data buffer(5);
        CHECK(ram().read(0x5E, buffer.data(), 5));
        CHECK(buffer == expected);
        CHECK(memoryRead(0x5E, 5) == expected);

        // only before and only behind the status
        CHECK(memoryRead(0x5C, 4) == Data {ramByte(0x5C), ramByte(0x5D), 0xA1, 0xA2});
        CHECK(memoryRead(0x61, 2) == Data {0xA8, 0xB0});
        buffer.resize(2);
        CHECK(ram().read(0x5E, buffer.data(), 2));
        CHECK(buffer == Data {0xA1, 0xA2});

        const Data written = {0x11, 0x12, 0x13, 0x18, 0x20};
        CHECK(ram().write(0x5E, written.data(), 5));
        CHECK(ram().status() == 0x13);
        CHECK(ramByte(0x5F) == 0x12);
        CHECK(ramByte(0x61) == 0x18);

        memoryWrite(0x5E, {0x21, 0x22, 0x23, 0x28, 0x30});
        CHECK(ram().status() == 0x23);
        CHECK(ramByte(0x5E) == 0x21);
        CHECK(ramByte(0x62) == 0x30);

        CHECK(ram().fill(0x5F, 3, 0x40));
        CHECK(ram().status() == 0x40);
        CHECK(ramByte(0x5F) == 0x40);
        CHECK(ramByte(0x61) == 0x40);
    }

    // MASK07xx and System B: the status lies in front of the user RAM, only a single byte reaches it
    void statusOutsideOfRam()
    {
        ram().status() = 0x5A;
        Data buffer(2);
        CHECK_FALSE(ram().read(StatusAddress, buffer.data(), 2));
        CHECK_FALSE(ram().write(StatusAddress, buffer.data(), 2));
        CHECK_FALSE(ram().fill(StatusAddress, 2, 0));
        CHECK(memoryRead(StatusAddress, 2).empty());
        CHECK(ram().status() == 0x5A);
    }

    // MASK07xx and System B: the RAM byte at offset 60h is a normal byte, not a second status address
    void ramByteAtStatusOffset()
    {
        const uint32_t hiddenAddress = ram().startAddr() + StatusAddress; // RAM byte at the offset of the status
        ramByte(hiddenAddress) = 0x11;
        ram().status() = 0x5A;

        CHECK(ram().read<uint8_t>(hiddenAddress, ByteOrder::littleEndian) == 0x11);
        CHECK(memoryRead(hiddenAddress, 1) == Data {0x11});
        CHECK(ram().write<uint8_t>(hiddenAddress, 0x22, ByteOrder::littleEndian));
        CHECK(ramByte(hiddenAddress) == 0x22);
        CHECK(ram().status() == 0x5A);

        // a block over the byte
        const Data written = {0x31, 0x32, 0x33, 0x34, 0x35};
        CHECK(ram().write(hiddenAddress - 2, written.data(), 5));
        CHECK(ramByte(hiddenAddress) == 0x33);
        CHECK(ram().status() == 0x5A);
        Data buffer(5);
        CHECK(ram().read(hiddenAddress - 2, buffer.data(), 5));
        CHECK(buffer == written);
        CHECK(memoryRead(hiddenAddress - 2, 5) == written);

        memoryWrite(hiddenAddress, {0x44});
        CHECK(ramByte(hiddenAddress) == 0x44);
        memoryWrite(hiddenAddress - 1, {0x51, 0x52, 0x53});
        CHECK(ramByte(hiddenAddress) == 0x52);
        CHECK(ram().status() == 0x5A);

        CHECK(ram().fill(hiddenAddress, 1, 0x66));
        CHECK(ramByte(hiddenAddress) == 0x66);
        CHECK(ram().status() == 0x5A);

        // the status written over 0060h does not show up at offset 60h
        memoryWrite(StatusAddress, {0x77});
        CHECK(ram().status() == 0x77);
        CHECK(memoryRead(hiddenAddress, 1) == Data {0x66});
    }

} // namespace

// KNX 3/5/1 4.26.3 places the status at 0060h for the realisation type 2 (masks 0012h, 0020h, 0021h, 0701h),
// 9/4/1 3.1.10.2.1.2 (BCU 1) and 5.1.2.12.3 (BCU 2) agree. The specification says nothing about mask 0705h and
// System B; that their status is at 0060h as well is our choice.

TEST_CASE("User RAM status at 0060h as a single byte", "[memory_api][user_ram][no_eeprom_pointer]")
{
    SECTION("BCU 1, BCU 2 and mask 0701h (KNX 3/5/1 4.26.3)")
    {
        run(GENERATE(BCU_1, BCU_2, BCU_0701), statusSingleByte);
    }
    SECTION("mask 0705h and System B (our choice)")
    {
        run(GENERATE(BCU_0705, BCU_07B0), statusSingleByte);
    }
}

TEST_CASE("User RAM status at 0060h with A_Memory_Read/Write", "[protocol][APCI][user_ram]")
{
    SECTION("BCU 1, BCU 2 and mask 0701h (KNX 3/5/1 4.26.3)")
    {
        run(GENERATE(BCU_1, BCU_2, BCU_0701), statusMemoryService);
    }
    SECTION("mask 0705h and System B (our choice)")
    {
        run(GENERATE(BCU_0705, BCU_07B0), statusMemoryService);
    }
}

TEST_CASE("User RAM status inside of a block of the user RAM", "[memory_api][user_ram][no_eeprom_pointer]")
{
    // BCU 1 and BCU 2 (KNX 9/4/1 3.1.10.2.1.2, 5.1.2.12.3)
    run(GENERATE(BCU_1, BCU_2), statusInBlock);
}

TEST_CASE("User RAM status in front of the user RAM", "[memory_api][user_ram][no_eeprom_pointer]")
{
    SECTION("mask 0701h (KNX 3/5/1 4.26.3)")
    {
        run(BCU_0701, statusOutsideOfRam);
    }
    SECTION("mask 0705h and System B (our choice)")
    {
        run(GENERATE(BCU_0705, BCU_07B0), statusOutsideOfRam);
    }
}

TEST_CASE("User RAM byte at offset 60h is not the status", "[memory_api][user_ram][no_eeprom_pointer]")
{
    SECTION("mask 0701h (KNX 3/5/1 4.26.3)")
    {
        run(BCU_0701, ramByteAtStatusOffset);
    }
    SECTION("mask 0705h and System B (our choice)")
    {
        run(GENERATE(BCU_0705, BCU_07B0), ramByteAtStatusOffset);
    }
}
