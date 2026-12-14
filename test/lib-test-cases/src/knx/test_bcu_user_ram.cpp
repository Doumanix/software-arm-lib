/*
 *  test_bcu_user_ram.cpp - The user RAM seen from the bus: the system status at the absolute address 0060h with
 *                          A_Memory_Read/Write (KNX 3/5/1 4.26.3.2, 9/4/1 3.1.10.2.1.2 and 5.1.2.12.3, 6 4.4.1.1),
 *                          run state, device control and PEI type as properties without a user RAM address
 *                          (KNX 3/5/1 4.2.6, 4.2.14, 4.2.16 and 4.24.2/4.24.3).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
// The bcu headers come before protocol.h, so the test sees only the public members of the bcu classes
#include <sblib/eib/bus.h>
#include <sblib/eib/bcu1.h>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/mask0705.h>
#include <sblib/eib/systemb.h>
#include <sblib/bits.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/eib/userRam.h>
#include <algorithm>
#include <cstdint>
#include <vector>
#include <protocol.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using Data = std::vector<uint8_t>;

    constexpr uint32_t StatusAddress = 0x0060;     //!< Absolute address of the system status (userRamBCU1.h:38)
    constexpr uint32_t RunStateOffset = 0x61;      //!< RAM offset of the run state in the BCU layout
    constexpr uint32_t DeviceControlOffset = 0x62; //!< RAM offset of the device control in the BCU layout
    constexpr uint8_t PeiTypeInRam = 0x14;         //!< a PEI type written into the user RAM at offset 63h
    constexpr uint32_t AppRamStart = 0x03FC;       //!< user RAM start of an application like out-cs-bim112
    constexpr int DeviceObject = 0;
    constexpr uint16_t SystemBMaskVersion = 0x07B0;
    constexpr int SystemBApplicationObject = 4;     //!< index of the application (program 1) object of System B
    constexpr uint8_t MemoryWriteCountFlag = 0x80;  //!< bit of the octet count that makes an A_Memory_Write
    constexpr uint8_t MemoryResponseCountMask = 0x0F;
    constexpr uint32_t ApduCountIndex = 7;          //!< octet count of an A_Memory_Read/Write/Response
    constexpr uint32_t ApduDataIndex = 10;          //!< first data octet of an A_Memory_Write/Response
    constexpr size_t BufferSize = 32;
    // A_PropertyValue_Write of one element at start index 1 (KNX 3/3/7 3.4.4.2, like mask0701_fixture.cpp:245-250)
    constexpr uint32_t PropertyObjectIndex = 8;     //!< octet of the object index
    constexpr uint32_t PropertyIdIndex = 9;         //!< octet of the property id
    constexpr uint32_t PropertyCountIndex = 10;     //!< octet with the number of elements in its high nibble
    constexpr uint32_t PropertyStartIndex = 11;     //!< octet with the low byte of the start index
    constexpr uint32_t PropertyDataIndex = 12;      //!< first data octet
    constexpr uint8_t OneElement = 1 << 4;          //!< one element in the high nibble of the octet count
    constexpr uint8_t FirstElement = 1;
    constexpr uint8_t RunStateReady = 2;            //!< KNX 3/5/1 4.24.2.3 Table 95
    constexpr uint8_t RunStateTerminated = 3;       //!< KNX 3/5/1 4.24.2.3 Table 95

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
        "user RAM over the bcu",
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

    /** @return The index of the application (program 1) object */
    int appObject()
    {
        if (bcuUnderTest->getMaskVersion() == SystemBMaskVersion)
        {
            return SystemBApplicationObject;
        }
        return OT_APPLICATION;
    }

    void setAppLoadState(const uint8_t loadState)
    {
        REQUIRE(static_cast<UserEepromBCU2*>(bcuUnderTest->userEeprom)->setLoadState(appObject(), loadState));
    }

    /** @return The value of a one octet property, read by A_PropertyValue_Read like the ETS does */
    uint8_t propertyByte(const int objectIdx, const PropertyID propertyId)
    {
        uint8_t sendBuffer[BufferSize] = {};
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        PropertiesBCU2* properties = static_cast<BCU2*>(bcuUnderTest)->properties;
        REQUIRE(properties->propertyValueReadTelegram(objectIdx, propertyId, 1, 1, sendBuffer));
        return sendBuffer[telegramTpciIndex(sendBuffer) + 6];
    }

    /**
     * @brief A_PropertyValue_Write of a one octet property over processApci() like a received standard frame.
     * @details The property takes the value out of the receive buffer of the bus, the telegram goes there as well.
     */
    void propertyWriteByte(const int objectIdx, const PropertyID propertyId, const uint8_t value)
    {
        uint8_t telegram[BufferSize] = {};
        uint8_t sendBuffer[BufferSize] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[PropertyObjectIndex] = static_cast<uint8_t>(objectIdx);
        telegram[PropertyIdIndex] = propertyId;
        telegram[PropertyCountIndex] = OneElement;
        telegram[PropertyStartIndex] = FirstElement;
        telegram[PropertyDataIndex] = value;
        // the telegram length includes the checksum, like the one of a received telegram
        constexpr auto length = static_cast<TelegramLength>(PropertyDataIndex + 2);
        std::copy(telegram, telegram + length, bcuUnderTest->bus->telegram);
        bcuUnderTest->bus->telegramLen = length;
        REQUIRE(bcuUnderTest->processApci(APCI_PROPERTY_VALUE_WRITE_PDU, telegram, length, sendBuffer));
        bcuUnderTest->bus->telegramLen = 0;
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
        telegram[ApduCountIndex] = count;
        telegram[ApduCountIndex + 1] = HIGH_BYTE(address);
        telegram[ApduCountIndex + 2] = lowByte(address);
        REQUIRE(bcuUnderTest->processApci(APCI_MEMORY_READ_PDU, telegram, ApduDataIndex + 1, sendBuffer));
        const uint8_t responseCount = sendBuffer[ApduCountIndex] & MemoryResponseCountMask;
        REQUIRE(makeWord(sendBuffer[ApduCountIndex + 1], sendBuffer[ApduCountIndex + 2]) == address);
        return Data(&sendBuffer[ApduDataIndex], &sendBuffer[ApduDataIndex + responseCount]);
    }

    /** @brief A_Memory_Write over processApci() like a received standard frame. */
    void memoryWrite(const uint32_t address, const Data& data)
    {
        uint8_t telegram[BufferSize] = {};
        uint8_t sendBuffer[BufferSize] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[ApduCountIndex] = static_cast<uint8_t>(MemoryWriteCountFlag | data.size());
        telegram[ApduCountIndex + 1] = HIGH_BYTE(address);
        telegram[ApduCountIndex + 2] = lowByte(address);
        std::copy(data.begin(), data.end(), &telegram[ApduDataIndex]);
        // the telegram length includes the checksum, like the one of a received telegram
        const auto length = static_cast<TelegramLength>(ApduDataIndex + data.size() + 1);
        static_cast<void>(bcuUnderTest->processApci(APCI_MEMORY_WRITE_PDU, telegram, length, sendBuffer));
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
        constexpr uint32_t BlockStart = StatusAddress - 2;
        const Data bytes = {0xA1, 0xA2, 0xA3, 0xA8, 0xB0};
        for (uint32_t i = 0; i < bytes.size(); i++)
        {
            ram()[BlockStart + i] = bytes[i];
        }
        ram().status() = 0x5A;
        CHECK(memoryRead(BlockStart, 5) == Data {0xA1, 0xA2, 0x5A, 0xA8, 0xB0});

        // only before and only behind the status
        CHECK(memoryRead(BlockStart - 2, 4) == Data {ram()[BlockStart - 2], ram()[BlockStart - 1], 0xA1, 0xA2});
        CHECK(memoryRead(StatusAddress + 1, 2) == Data {0xA8, 0xB0});

        memoryWrite(BlockStart, {0x21, 0x22, 0x23, 0x28, 0x30});
        CHECK(ram().status() == 0x23);
        CHECK(ram()[BlockStart] == 0x21);
        CHECK(ram()[BlockStart + 4] == 0x30);
    }

    // MASK07xx and System B: the status lies in front of the user RAM, only a single byte reaches it
    void statusOutsideOfRam()
    {
        ram().status() = 0x5A;
        CHECK(memoryRead(StatusAddress, 2).empty());
        memoryWrite(StatusAddress, {0x11, 0x22});
        CHECK(ram().status() == 0x5A);
    }

    // MASK07xx and System B: the RAM byte at offset 60h is a normal byte, not a second status address
    void ramByteAtStatusOffset()
    {
        const uint32_t hiddenAddress = ram().startAddr() + StatusAddress; // RAM byte at the offset of the status
        ram()[hiddenAddress] = 0x11;
        ram().status() = 0x5A;
        CHECK(memoryRead(hiddenAddress, 1) == Data {0x11});

        memoryWrite(hiddenAddress, {0x44});
        CHECK(ram()[hiddenAddress] == 0x44);
        memoryWrite(hiddenAddress - 1, {0x51, 0x52, 0x53});
        CHECK(ram()[hiddenAddress] == 0x52);
        CHECK(memoryRead(hiddenAddress - 1, 3) == Data {0x51, 0x52, 0x53});
        CHECK(ram().status() == 0x5A);

        // the status written over 0060h does not show up at offset 60h
        memoryWrite(StatusAddress, {0x77});
        CHECK(ram().status() == 0x77);
        CHECK(memoryRead(hiddenAddress, 1) == Data {0x52});
    }

    // With a loaded application PID_RUN_STATE_CONTROL reads the run state (KNX 3/5/1 4.2.6)
    void runStateProperty()
    {
        setAppLoadState(LS_LOADED);
        REQUIRE(ram().runState() == 1);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == ram().runState());
    }

    // The user RAM byte at offset 61h does not change the run state property
    void runStateNotInRam()
    {
        setAppLoadState(LS_LOADED);
        const uint8_t before = propertyByte(appObject(), PID_RUN_STATE_CONTROL);
        memoryWrite(ram().startAddr() + RunStateOffset, {0x55});
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == before);
        CHECK(ram().runState() == 1);
    }

    // The user RAM bytes at offset 62h/63h are no device control and no PEI type
    void deviceControlNotInRam()
    {
        const uint32_t address = ram().startAddr() + DeviceControlOffset;
        const uint8_t deviceControl = propertyByte(DeviceObject, PID_DEVICE_CONTROL);
        const uint8_t peiType = propertyByte(DeviceObject, PID_PEI_TYPE);
        REQUIRE(deviceControl != DEVCTRL_MEM_AUTO_RESPONSE);
        REQUIRE(peiType != PeiTypeInRam);

        memoryWrite(address, {DEVCTRL_MEM_AUTO_RESPONSE, PeiTypeInRam});
        CHECK(memoryRead(address, 2) == Data {DEVCTRL_MEM_AUTO_RESPONSE, PeiTypeInRam});
        CHECK(propertyByte(DeviceObject, PID_DEVICE_CONTROL) == deviceControl);
        CHECK(ram().deviceControl() == deviceControl);
        CHECK(propertyByte(DeviceObject, PID_PEI_TYPE) == peiType);
        CHECK(ram().peiType() == peiType);
    }

    // Without a loaded application PID_RUN_STATE_CONTROL reads Halted (KNX 3/5/1 4.24.2.3.3 f), loaded Running
    void runStatePropertyFollowsLoadState()
    {
        setAppLoadState(LS_UNLOADED);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 0);
        setAppLoadState(LS_LOADING);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 0);
        setAppLoadState(LS_LOADED);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 1);
        setAppLoadState(LS_ERROR);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 0);
    }

    // With a loaded application PID_RUN_STATE_CONTROL reads also the run states Ready and Terminated
    void runStatesReadyAndTerminated()
    {
        setAppLoadState(LS_LOADED);
        ram().runState() = RunStateReady;
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == RunStateReady);
        ram().runState() = RunStateTerminated;
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == RunStateTerminated);
    }

    // PID_DEVICE_CONTROL is writable and reaches the device control (KNX 3/5/1 4.2.14)
    void deviceControlWrite()
    {
        REQUIRE(propertyByte(DeviceObject, PID_DEVICE_CONTROL) != DEVCTRL_MEM_AUTO_RESPONSE);
        propertyWriteByte(DeviceObject, PID_DEVICE_CONTROL, DEVCTRL_MEM_AUTO_RESPONSE);
        CHECK(propertyByte(DeviceObject, PID_DEVICE_CONTROL) == DEVCTRL_MEM_AUTO_RESPONSE);
        CHECK(ram().deviceControl() == DEVCTRL_MEM_AUTO_RESPONSE);
    }

    // The cases above with the user RAM of an application at 03FCh (addresses 045Dh-045Fh)
    void movedUserRam()
    {
        ram().setUserRamStart(AppRamStart);
        REQUIRE(ram().startAddr() + RunStateOffset == 0x045D);
        runStateProperty();
        runStateNotInRam();
        deviceControlNotInRam();
    }
} // namespace

// KNX 3/5/1 4.26.3 places the status at 0060h for the realisation type 2 (masks 0012h, 0020h, 0021h, 0701h),
// 9/4/1 3.1.10.2.1.2 (BCU 1) and 5.1.2.12.3 (BCU 2) agree. The specification says nothing about mask 0705h and
// System B; that their status is at 0060h as well is our choice.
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

TEST_CASE("User RAM status inside of a block with A_Memory_Read/Write", "[protocol][APCI][user_ram]")
{
    // BCU 1 and BCU 2 (KNX 9/4/1 3.1.10.2.1.2, 5.1.2.12.3)
    run(GENERATE(BCU_1, BCU_2), statusInBlock);
}

TEST_CASE("User RAM status in front of the user RAM with A_Memory_Read/Write", "[protocol][APCI][user_ram]")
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

TEST_CASE("User RAM byte at offset 60h is not the status with A_Memory_Read/Write", "[protocol][APCI][user_ram]")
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

TEST_CASE("Run state property reads the run state", "[protocol][properties][user_ram]")
{
    run(GENERATE(BCU_2, BCU_0701, BCU_0705, BCU_07B0), runStateProperty);
}

TEST_CASE("Run state is not in the user RAM", "[protocol][properties][user_ram]")
{
    run(GENERATE(BCU_2, BCU_0701, BCU_0705, BCU_07B0), runStateNotInRam);
}

TEST_CASE("Device control and PEI type are not in the user RAM", "[protocol][properties][user_ram]")
{
    run(GENERATE(BCU_0701, BCU_0705, BCU_07B0), deviceControlNotInRam);
}

TEST_CASE("Run state property reads Halted without a loaded application", "[protocol][properties][user_ram]")
{
    run(GENERATE(BCU_2, BCU_0701, BCU_0705, BCU_07B0), runStatePropertyFollowsLoadState);
}

TEST_CASE("Run state, device control and PEI type with the user RAM at 03FCh", "[protocol][properties][user_ram]")
{
    run(GENERATE(BCU_0701, BCU_0705, BCU_07B0), movedUserRam);
}

TEST_CASE("Run state property reads Ready and Terminated", "[protocol][properties][user_ram]")
{
    run(GENERATE(BCU_2, BCU_0701, BCU_0705, BCU_07B0), runStatesReadyAndTerminated);
}

TEST_CASE("Device control property writes the device control", "[protocol][properties][user_ram]")
{
    // mask 0705h: test_mask0705_properties.cpp, "device control is writable by property and read back"
    run(GENERATE(BCU_0701, BCU_07B0), deviceControlWrite);
}
