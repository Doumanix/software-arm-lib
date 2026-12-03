/*
 * Tests for the flush errors of the user EEPROM and the interface of its backends (userEepromBackend.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <catch.hpp> // If possible, include catch.hpp as last header

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"
#include "test_user_eeprom.h"
#include <iap_emu.h>
#include <protocol.h> // grants access to private and protected members of the bcu classes
#include <sblib/eib/bcu1.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userEepromBackend.h>
#include <sblib/timer.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
    /** RAM only backend, its flush can fail, busy() and loop() are observable. */
    class ProbeBackend final : public UserEepromBackend
    {
    public:
        explicit ProbeBackend(const uint32_t size) : UserEepromBackend(size), bytes(new uint8_t[size]()) {}

        void read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const override
        {
            memcpy(buffer, bytes + offset, length);
        }

        bool write(const uint32_t offset, const uint8_t* buffer, const uint32_t length) override
        {
            if (memcmp(bytes + offset, buffer, length) == 0)
            {
                return false;
            }
            memcpy(bytes + offset, buffer, length);
            return true;
        }

        bool flush() override
        {
            flushes++;
            return !failFlush;
        }

        void reload() override {}

        [[nodiscard]] bool busy() const override { return isBusy; }

        void loop() override { loops++; }

        bool failFlush = false; //!< flush() fails
        bool isBusy = false;    //!< returned by busy()
        int flushes = 0;        //!< calls of flush()
        int loops = 0;          //!< calls of loop()

    private:
        uint8_t* const bytes;
    };
}

TEST_CASE("A failed flush of the backend keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(256);
    TestUserEeprom eeprom(0x100, 256, backend);
    CHECK(eeprom.userEepromData == nullptr);
    CHECK(eeprom.setUInt8(0x110, 0x5a));
    CHECK(eeprom.isModified());
    CHECK(eeprom.getUInt8(0x110) == 0x5a);

    backend->failFlush = true;
    CHECK_FALSE(eeprom.writeUserEeprom());
    CHECK(eeprom.isModified());

    backend->failFlush = false;
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    CHECK(backend->flushes == 2);

    CHECK(eeprom.writeUserEeprom()); // nothing to write
    CHECK(backend->flushes == 2);

    CHECK(eeprom.setUInt8(0x110, 0x5a)); // unchanged
    CHECK_FALSE(eeprom.isModified());
}

TEST_CASE("A busy backend delays the write of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(256);
    TestUserEeprom eeprom(0x100, 256, backend);
    setMillis(100);
    eeprom.modified(true);
    setMillis(151);

    backend->isBusy = true;
    CHECK_FALSE(eeprom.writeDelayElapsed());
    backend->isBusy = false;
    CHECK(eeprom.writeDelayElapsed());
}

TEST_CASE("A failed flash write of the RAM mirror keeps the user EEPROM modified", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    TestUserEeprom eeprom(0x100, 256, 256);
    CHECK(eeprom.backend() == nullptr);
    REQUIRE(eeprom.setUInt8(0x110, 0x5a));

    SECTION("erasing the sector fails")
    {
        iap_fail_countdown = 1; // the first write erases the sector
        CHECK_FALSE(eeprom.writeUserEeprom());
        CHECK(eeprom.findValidPage() == nullptr);
    }

    SECTION("programming fails")
    {
        iap_fail_countdown = 2; // erasing the sector works, programming the first chunk fails
        CHECK_FALSE(eeprom.writeUserEeprom());
    }

    REQUIRE(iap_fail_countdown == 0);
    CHECK(eeprom.isModified());
    CHECK(eeprom.writeUserEeprom());
    CHECK_FALSE(eeprom.isModified());
    uint8_t* page = eeprom.findValidPage();
    REQUIRE(page != nullptr);
    CHECK(page[0x10] == 0x5a);
}

TEST_CASE("BCU2::loop() gives the backend of the user EEPROM a step", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    auto* backend = new ProbeBackend(UserEepromMASK0701::SIZE);
    MASK0701 bcu(backend);
    REQUIRE(bcu.userEeprom->backend() == backend);
    bcu.begin(0x004c, 0x03f2, 0x10);

    const int loops = backend->loops;
    bcu.loop();
    bcu.loop();
    CHECK(backend->loops == loops + 2);
}

TEST_CASE("System B keeps the RAM mirror of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    CHECK(eeprom.backend() == nullptr);
    REQUIRE(eeprom.userEepromData != nullptr);
    REQUIRE(eeprom.setUInt8(eeprom.startAddr() + 0x10, 0x5a));
    CHECK(eeprom.userEepromData[0x10] == 0x5a); // the pointer interface of System B works
}

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
TEST_CASE("Property values have no pointer into a user EEPROM without the RAM mirror", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    MASK0701 bcu(new ProbeBackend(UserEepromMASK0701::SIZE));
    constexpr auto TEST_PROPERTY = static_cast<PropertyID>(0xF0); // not in the property tables
    const PropertyDef eepromValue = {TEST_PROPERTY, PDT_GENERIC_02 | PC_POINTER, PPT_USER_EEPROM + 0x10};
    const PropertyDef eepromField = {TEST_PROPERTY, PDT_GENERIC_02 | PC_POINTER, PPT_USER_EEPROM_FIELD + 0x370};
    const PropertyDef constantValue = {TEST_PROPERTY, PDT_GENERIC_02, 0x1234};

    CHECK_THROWS(eepromValue.valuePointer(&bcu));
    CHECK_THROWS(eepromField.valuePointer(&bcu));
    CHECK_NOTHROW(constantValue.valuePointer(&bcu));

    MASK0701 mirrorBcu;
    CHECK(eepromValue.valuePointer(&mirrorBcu) == mirrorBcu.userEeprom->userEepromData + 0x10);
}
#endif

namespace
{
    /** BCU1 that calls the flush of end() and softSystemReset() alone, Bus::end() waits for the bus on the host. */
    class StopBcu1 final : public BCU1
    {
    public:
        using BcuDefault::flushUserMemoryBeforeStop;
    };

    /** BCU1 after begin() with a changed byte in the user EEPROM; the flash is erased before the BCU1 is made. */
    void prepareStop(BCU1& bcu)
    {
        bcu.begin(0x004c, 0x03f2, 0x10);
        bcu.userEeprom->writeUserEeprom();
        REQUIRE(bcu.userEeprom->setUInt8(0x1f0, 0x5a));
        REQUIRE(bcu.userEeprom->isModified());
    }

    /** The changed byte is in the flash. */
    void checkWritten(BCU1& bcu)
    {
        CHECK(iap_fail_countdown == 0);
        CHECK_FALSE(bcu.userEeprom->isModified());
        REQUIRE(bcu.userEeprom->setUInt8(0x1f0, 0x00));
        bcu.userEeprom->readUserEeprom();
        CHECK(bcu.userEeprom->getUInt8(0x1f0) == 0x5a);
    }
}

TEST_CASE("Before a stop the user EEPROM is written a second time if it fails", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    StopBcu1 bcu;
    prepareStop(bcu);
    iap_fail_countdown = 1; // programming the next page fails once

    SECTION("end()")
    {
        bcu.flushUserMemoryBeforeStop(UsrCallbackType::bcu_end);
        checkWritten(bcu);
    }

    SECTION("softSystemReset()")
    {
        bcu.flushUserMemoryBeforeStop(UsrCallbackType::reset);
        checkWritten(bcu);
    }
}

#ifdef SBLIB_TEST_FATAL_ERROR_THROWS
TEST_CASE("Before a stop fatalError() follows if writing the user EEPROM fails twice", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    StopBcu1 bcu;
    prepareStop(bcu);
    const int programs = iap_calls[I_RAM2FLASH];
    iap_fail_all = true;

    CHECK_THROWS(bcu.flushUserMemoryBeforeStop(UsrCallbackType::reset));
    CHECK(iap_calls[I_RAM2FLASH] == programs + 2); // tried twice

    iap_fail_all = false;
    CHECK(bcu.userEeprom->isModified());
}
#endif

namespace
{
    /** Memory_Write of one byte to @p address, without the transport layer */
    bool memoryWrite(BcuDefault& bcu, const int address, uint8_t value)
    {
        return bcu.processApciMemoryWritePDU(address, &value, 1);
    }

    /** A_PropertyValue_Write like Mask0701Fixture::propertyWrite(), for any BCU2 (one element at start index 1) */
    Mask0701Fixture::ReadResult propertyWrite(BCU2& bcu, const uint8_t objectIdx, const uint8_t propertyId,
                                              const std::vector<uint8_t>& data)
    {
        uint8_t telegram[32] = {};
        uint8_t sendBuffer[32] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[8] = objectIdx;
        telegram[9] = propertyId;
        telegram[10] = 1 << 4;
        telegram[11] = 1;
        REQUIRE(13 + data.size() <= std::min<size_t>(sizeof(telegram), TelegramBufferSize));
        std::copy(data.begin(), data.end(), &telegram[12]);
        std::memcpy(const_cast<uint8_t*>(bcu.bus->telegram), telegram,
                    std::min<size_t>(sizeof(telegram), TelegramBufferSize));
        bcu.bus->telegramLen = static_cast<uint8_t>(13 + data.size());
        REQUIRE(bcu.processApci(APCI_PROPERTY_VALUE_WRITE_PDU, telegram, bcu.bus->telegramLen, sendBuffer));
        bcu.bus->telegramLen = 0;
        const uint8_t dataLength = (sendBuffer[5] & 0x0f) - 5;
        return {static_cast<uint8_t>(sendBuffer[10] >> 4),
                std::vector<uint8_t>(&sendBuffer[12], &sendBuffer[12 + dataLength])};
    }

    /** Load state in the response to a load event (DMP_LoadStateMachineWrite_RCo_IO) */
    int loadEvent(BCU2& bcu, const uint8_t objectIdx, const std::vector<uint8_t>& data)
    {
        const Mask0701Fixture::ReadResult response = propertyWrite(bcu, objectIdx, PID_LOAD_STATE_CONTROL, data);
        REQUIRE(response.count == 1);
        REQUIRE(response.data.size() == 1);
        return response.data[0];
    }

    /** Additional Load Control with the segment control record (AllocAbsTaskSeg) of a table at @p address */
    std::vector<uint8_t> taskSegmentIo(const uint16_t address)
    {
        std::vector<uint8_t> data = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
        data[1] = ST_ALLOC_ABS_TASK_SEG;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 0] = HIGH_BYTE(address);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = lowByte(address);
        return data;
    }

    /** Download of the table @p objectIdx at @p table like ETS, every step succeeds */
    void download(BCU2& bcu, const uint8_t objectIdx, const uint16_t table)
    {
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        CHECK(loadEvent(bcu, objectIdx, taskSegmentIo(table)) == LS_LOADING);
        CHECK(memoryWrite(bcu, table, 0x01));
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    }
}

TEST_CASE("BCU2 and SYSTEM B read the load states from the RAM mirror, also after a load event and a reset",
          "[userEeprom][loadStateCopy]")
{
    IAP_Init_Flash(0xff);
    const bool systemB = GENERATE(false, true);
    std::unique_ptr<BCU2> bcu;
    if (systemB)
    {
        bcu = std::make_unique<SYSTEMB>();
    }
    else
    {
        bcu = std::make_unique<BCU2>();
    }
    bcu->begin(0x004c, 0x03f2, 0x10);
    REQUIRE(bcu->userEeprom->backend() == nullptr);
    const auto table = static_cast<uint16_t>(bcu->userEeprom->startAddr() + 0x40);
    const uint32_t loadState = bcu->userEeprom->startAddr() + bcu->userEeprom->fieldOffset(0x370) + OT_ADDR_TABLE;

    download(*bcu, OT_ADDR_TABLE, table);
    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)) == LS_UNLOADED);
    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
    CHECK((*bcu->userEeprom)[loadState] == LS_UNLOADED);
    if (systemB)
    {
        download(*bcu, OT_ADDR_TABLE, table);
        static_cast<SYSTEMB*>(bcu.get())->resetToDefaultState(); // the master reset
        CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
        CHECK((*bcu->userEeprom)[loadState] == LS_UNLOADED);
    }
}
