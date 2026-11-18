/*
 *  test_user_ram_run_state.cpp - Run state, device control and PEI type are properties without a user RAM address
 *                                (KNX 3/5/1 4.2.6, 4.2.14, 4.2.16 and 4.24.2/4.24.3).
 *
 *  @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/bits.h>
#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/knx_npdu.h>
#include <sblib/eib/userRam.h>
#include <algorithm>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{

    using Data = std::vector<uint8_t>;

    constexpr uint32_t RunStateOffset = 0x61;      //!< RAM offset of the run state in the BCU layout
    constexpr uint32_t DeviceControlOffset = 0x62; //!< RAM offset of the device control in the BCU layout
    constexpr uint32_t AppRamStart = 0x3FC;        //!< user RAM start of an application like out-cs-bim112
    constexpr int DeviceObject = 0;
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
        "user RAM run state",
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

    /** @return The index of the application (program 1) object, 4 for System B, 3 for the other masks */
    int appObject()
    {
        if (bcuUnderTest->getMaskVersion() == 0x07B0)
        {
            return 4;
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

    // T1: with a loaded application PID_RUN_STATE_CONTROL reads the run state (KNX 3/5/1 4.2.6)
    void runStateProperty()
    {
        setAppLoadState(LS_LOADED);
        REQUIRE(ram().runState() == 1);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == ram().runState());
    }

    // T2: the user RAM byte at offset 61h does not change the run state property
    void runStateNotInRam()
    {
        setAppLoadState(LS_LOADED);
        const uint8_t before = propertyByte(appObject(), PID_RUN_STATE_CONTROL);
        memoryWrite(ram().startAddr() + RunStateOffset, {0x55});
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == before);
        CHECK(ram().runState() == 1);
    }

    // T3: the user RAM bytes at offset 62h/63h are no device control and no PEI type
    void deviceControlNotInRam()
    {
        memoryWrite(ram().startAddr() + DeviceControlOffset, {DEVCTRL_MEM_AUTO_RESPONSE, 0x14});
        CHECK(ram().deviceControl() == 0);
        CHECK(propertyByte(DeviceObject, PID_DEVICE_CONTROL) == 0);
        CHECK(ram().peiType() == 0);
        CHECK(propertyByte(DeviceObject, PID_PEI_TYPE) == 0);
    }

    // T4: without a loaded application the run state reads Halted (KNX 3/5/1 4.24.2.3.3 f), loaded it reads Running
    void runStateFollowsLoadState()
    {
        setAppLoadState(LS_UNLOADED);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 0);
        setAppLoadState(LS_LOADING);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 0);
        setAppLoadState(LS_LOADED);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 1);
        setAppLoadState(LS_ERROR);
        CHECK(propertyByte(appObject(), PID_RUN_STATE_CONTROL) == 0);
        CHECK(ram().runState() == 1);
    }

    // T5: T1 to T3 with the user RAM of an application at 03FCh (addresses 045Dh-045Fh)
    void movedUserRam()
    {
        ram().setUserRamStart(AppRamStart);
        REQUIRE(ram().startAddr() + RunStateOffset == 0x045D);
        runStateProperty();
        runStateNotInRam();
        deviceControlNotInRam();
    }

} // namespace

TEST_CASE("Run state property reads the run state", "[protocol][properties][user_ram][!shouldfail]")
{
    SECTION("BCU 2")
    {
        run(BCU_2, runStateProperty);
    }
    SECTION("BCU 0x0701")
    {
        run(BCU_0701, runStateProperty);
    }
    SECTION("BCU 0x0705")
    {
        run(BCU_0705, runStateProperty);
    }
    SECTION("SYSTEM B")
    {
        run(BCU_07B0, runStateProperty);
    }
}

TEST_CASE("Run state is not in the user RAM", "[protocol][properties][user_ram][!shouldfail]")
{
    SECTION("BCU 2")
    {
        run(BCU_2, runStateNotInRam);
    }
    SECTION("BCU 0x0701")
    {
        run(BCU_0701, runStateNotInRam);
    }
    SECTION("BCU 0x0705")
    {
        run(BCU_0705, runStateNotInRam);
    }
    SECTION("SYSTEM B")
    {
        run(BCU_07B0, runStateNotInRam);
    }
}

TEST_CASE("Device control and PEI type are not in the user RAM", "[protocol][properties][user_ram][!shouldfail]")
{
    SECTION("BCU 0x0701")
    {
        run(BCU_0701, deviceControlNotInRam);
    }
    SECTION("BCU 0x0705")
    {
        run(BCU_0705, deviceControlNotInRam);
    }
    SECTION("SYSTEM B")
    {
        run(BCU_07B0, deviceControlNotInRam);
    }
}

TEST_CASE("Run state reads Halted without a loaded application", "[protocol][properties][user_ram][!shouldfail]")
{
    SECTION("BCU 2")
    {
        run(BCU_2, runStateFollowsLoadState);
    }
    SECTION("BCU 0x0701")
    {
        run(BCU_0701, runStateFollowsLoadState);
    }
    SECTION("BCU 0x0705")
    {
        run(BCU_0705, runStateFollowsLoadState);
    }
    SECTION("SYSTEM B")
    {
        run(BCU_07B0, runStateFollowsLoadState);
    }
}

TEST_CASE("Run state, device control and PEI type with the user RAM at 03FCh",
          "[protocol][properties][user_ram][!shouldfail]")
{
    SECTION("BCU 0x0701")
    {
        run(BCU_0701, movedUserRam);
    }
    SECTION("BCU 0x0705")
    {
        run(BCU_0705, movedUserRam);
    }
    SECTION("SYSTEM B")
    {
        run(BCU_07B0, movedUserRam);
    }
}
