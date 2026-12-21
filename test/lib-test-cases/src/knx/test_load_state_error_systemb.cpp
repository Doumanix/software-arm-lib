/*
 * Tests of BCU2 and System B with the user EEPROM in RAM: the load states, a write of the user memory that fails while
 * loading, the load state Error and PID_ERROR_CODE of System B
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"
#include "mask07xx_memory_helpers.h"
#include "probe_backend.h"
#include "write_failure_reset.h"
#include "../fatal_error_throws.h"
#include <iap_emu.h>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

TEST_CASE("System B keeps the RAM mirror of the user EEPROM", "[userEeprom][backend]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    CHECK(eeprom.backend() == nullptr);
    REQUIRE(eeprom.mirror() != nullptr);
    REQUIRE(eeprom.setUInt8(eeprom.startAddr() + 0x10, 0x5a));
    CHECK(eeprom.mirror()[0x10] == 0x5a); // the pointer interface of System B works
}

namespace
{
    /** BCU2 with the protected processApci() made public, the tests call it like the transport layer does */
    class Bcu2Test : public BCU2
    {
    public:
        using BCU2::processApci;
    };

    /** System B with the protected members that the tests call made public */
    class SystemBTest : public SYSTEMB
    {
    public:
        using SYSTEMB::flushUserMemory;
        using SYSTEMB::flushUserMemoryFromLoop;
        using SYSTEMB::processApci;
    };

    /** Memory_Write of one byte to @p address, without the transport layer */
    bool memoryWrite(BcuDefault& bcu, const int address, uint8_t value)
    {
        return bcu.processApciMemoryWritePDU(address, &value, 1);
    }

    /** A_PropertyValue_Write like Mask0701Fixture::propertyWrite(), for any BCU2 (one element at start index 1) */
    template <class Bcu>
    Mask0701Fixture::ReadResult propertyWrite(Bcu& bcu, const uint8_t objectIdx, const uint8_t propertyId,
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
    template <class Bcu>
    int loadEvent(Bcu& bcu, const uint8_t objectIdx, const std::vector<uint8_t>& data)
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
    template <class Bcu>
    void download(Bcu& bcu, const uint8_t objectIdx, const uint16_t table)
    {
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        CHECK(loadEvent(bcu, objectIdx, taskSegmentIo(table)) == LS_LOADING);
        CHECK(memoryWrite(bcu, table, 0x01));
        CHECK(loadEvent(bcu, objectIdx, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    }
}

namespace
{
    /** Thrown by @ref ResetStop */
    struct ResetReached
    {
    };

    /**
     * Stops the device at the reset of the Master Reset: BcuDefault::flushUserMemory() calls the callback with
     * UsrCallbackType::reset directly before the reset, the host test can't run the reset itself
     */
    class ResetStop : public UsrCallback
    {
    public:
        void Notify(const UsrCallbackType type) override
        {
            if (type == UsrCallbackType::reset)
            {
                throw ResetReached();
            }
        }
    };

    /** The load states in the RAM mirror after a load event and, for System B, after the Master Reset */
    template <class Bcu>
    void checkLoadStateCopy()
    {
        Bcu bcu;
        bcu.begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu.userEeprom->backend() == nullptr);
        const auto table = static_cast<uint16_t>(bcu.userEeprom->startAddr() + 0x40);
        const uint32_t loadState = bcu.userEeprom->startAddr() + bcu.userEeprom->fieldOffset(0x370) + OT_ADDR_TABLE;

        download(bcu, OT_ADDR_TABLE, table);
        CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
        CHECK(loadEvent(bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)) == LS_UNLOADED);
        CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
        CHECK((*bcu.userEeprom)[loadState] == LS_UNLOADED);
        if constexpr (std::is_base_of_v<SYSTEMB, Bcu>)
        {
            download(bcu, OT_ADDR_TABLE, table);
            // the Master Reset resets the tables in softSystemReset(), the callback stops it before the reset itself
            ResetStop resetStop;
            bcu.setUsrCallback(&resetStop);
            REQUIRE(bcu.masterResetErase(T_MASTERRESET_FACTORY_WO_IA, 0) == T_RESTART_NO_ERROR);
            CHECK_THROWS_AS(bcu.softSystemReset(), ResetReached);
            bcu.setUsrCallback(nullptr);
            CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_UNLOADED);
            CHECK((*bcu.userEeprom)[loadState] == LS_UNLOADED);
        }
    }
}

TEST_CASE("BCU2 and SYSTEM B read the load states from the RAM mirror, also after a load event and a reset",
          "[userEeprom][loadStateCopy]")
{
    IAP_Init_Flash(0xff);
    const bool systemB = GENERATE(false, true);
    if (systemB)
    {
        checkLoadStateCopy<SystemBTest>();
    }
    else
    {
        checkLoadStateCopy<Bcu2Test>();
    }
}

namespace
{
    /** DPT_ErrorClass_System (KNX 03_07_02 20.011): no fault and general device fault (propertiesSYSTEMB.cpp) */
    constexpr uint8_t ERROR_CODE_NO_FAULT = 0;
    constexpr uint8_t ERROR_CODE_GENERAL_DEVICE_FAULT = 1;
    constexpr uint16_t SYSTEMB_EXTENSION_START = 0x7000; //!< behind the user EEPROM of System B (0x3300-0x3EFF)
    constexpr uint16_t SYSTEMB_EXTENSION_SIZE = 0x100;
    /** A table in the allocation range of System B (UserEepromSYSTEMB::ALLOCATION_START, 0x3700) */
    constexpr uint16_t SYSTEMB_TABLE = 0x3700;

    /**
     * PID_ERROR_CODE (KNX 03_05_01 4.2.28) of an interface object with A_PropertyValue_Read, like a management client;
     * the telegram as in Mask0701Fixture::propertyRead()
     */
    template <class Bcu>
    uint8_t readErrorCode(Bcu& bcu, const uint8_t objectIdx)
    {
        uint8_t telegram[32] = {};
        uint8_t sendBuffer[32] = {};
        initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
        initLpdu(sendBuffer, PRIORITY_LOW, false, FRAME_STANDARD);
        telegram[8] = objectIdx;
        telegram[9] = PID_ERROR_CODE;
        telegram[10] = 1 << 4; // one element
        telegram[11] = 1;      // start index
        REQUIRE(bcu.processApci(APCI_PROPERTY_VALUE_READ_PDU, telegram, 12 + 1, sendBuffer));
        REQUIRE((sendBuffer[5] & 0x0f) == 6); // the property header and one octet
        return sendBuffer[12];
    }

    /** A System B with the user EEPROM in RAM and the flash (no backend, see the test case above) */
    std::unique_ptr<SystemBTest> startSystemB()
    {
        auto bcu = std::make_unique<SystemBTest>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu->userEeprom->backend() == nullptr);
        return bcu;
    }
}

// KNX 03_05_01 4.23.2.3.2: a failed write during the load process is an error, the load state machines in Loading go
// to Error (BCU2::userMemoryWriteFailed()). 4.2.28: PID_ERROR_CODE tells the reason; System B sets 1, general device
// fault (03_07_02 20.011, interpretation, propertiesSYSTEMB.cpp). It is stored like the load state (4.23.1).
// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B: a failed flush while loading sets PID_ERROR_CODE 1",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    const WriteFailureReset reset;
    IAP_Init_Flash(0xff);
    std::unique_ptr<SystemBTest> bcu = startSystemB();
    download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
    REQUIRE(loadEvent(*bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);

    iap_fail_all = true;
    FAILS_HARD_IN_DEBUG(bcu->flushUserMemoryFromLoop(false));
    iap_fail_all = false;
    CHECK(bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_ERROR);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED); // not loading: unchanged
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);

    // the code was kept in RAM, the next flush stores it with the load state
    REQUIRE(bcu->flushUserMemory(UsrCallbackType::flash));
    bcu.reset();
    bcu = startSystemB();
    CHECK(bcu->userEeprom->loadState(OT_ASSOC_TABLE) == LS_ERROR);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);
}

namespace
{
    /** Address of the management control of DMP_LoadStateMachineWrite_RCo_Mem (KNX 03_05_02 v02.01.02 3.31.2) */
    constexpr uint16_t LOAD_CONTROL_ADDR = 0x0104;

    /**
     * Load event of DMP_LoadStateMachineWrite_RCo_Mem (KNX 03_05_02 3.31.2): Memory_Write to
     * LOAD_CONTROL_ADDR, the way to BCU2::storeLoadState() for System B (mask0701.cpp,
     * processApciMemoryWritePDU)
     *
     * @return the load state afterwards
     */
    uint8_t loadEventMem(SYSTEMB& bcu, const uint8_t objectIdx, const uint8_t loadControl)
    {
        uint8_t data[DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_LENGTH] = {};
        data[0] = static_cast<uint8_t>((objectIdx << 4) | loadControl);
        REQUIRE(bcu.processApciMemoryWritePDU(LOAD_CONTROL_ADDR, data, sizeof(data)));
        return bcu.userEeprom->loadState(objectIdx);
    }
}

// BCU2::storeLoadState(): the user memory can't be written for a load event, the object goes to Error with the code 1;
// only Unload leaves Error and clears the code (03_05_01 4.2.28, 4.23.2.3.3 Table 94). The extension of the user
// memory is the part that fails (bcu2.cpp, storeLoadState), System B keeps the user EEPROM in RAM.
// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B: a load event that can't be stored sets PID_ERROR_CODE 1, Unload clears it",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SystemBTest> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;

    SECTION("Load Completed of an object in Loading")
    {
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, taskSegmentIo(SYSTEMB_TABLE)) == LS_LOADING);
        REQUIRE(memoryWrite(*bcu, SYSTEMB_TABLE, 0x01));
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEventMem(*bcu, OT_ADDR_TABLE, LC_LOAD_COMPLETED)) == LS_ERROR);
    }

    SECTION("Start Loading of an object in Loaded")
    {
        // not in Loading: BCU2::userMemoryWriteFailed() doesn't touch it, SYSTEMB::loadStateWriteFailed() sets the code
        download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEventMem(*bcu, OT_ADDR_TABLE, LC_START_LOADING)) == LS_ERROR);
    }

    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_NO_FAULT);

    backend.failFlush = false;
    CHECK(loadEventMem(*bcu, OT_ADDR_TABLE, LC_UNLOAD) == LS_UNLOADED);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);
}

// DMP_LoadStateMachineWrite_RCo_IO (KNX 03_05_02 3.31.3) is stored by BCU2::storeLoadState() like RCo_Mem above
// (propertiesSYSTEMB.cpp, propertyValueWriteTelegram); the response holds the stored state (03_03_07 3.4.4.2).
// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B: a load event over PID_LOAD_STATE_CONTROL that can't be stored is answered with Error",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SystemBTest> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;
    const uint8_t assocTableState = bcu->userEeprom->loadState(OT_ASSOC_TABLE);

    SECTION("Load Completed of an object in Loading")
    {
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
        REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, taskSegmentIo(SYSTEMB_TABLE)) == LS_LOADING);
        REQUIRE(memoryWrite(*bcu, SYSTEMB_TABLE, 0x01));
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)))
              == LS_ERROR);
    }

    SECTION("Start Loading of an object in Loaded")
    {
        download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
        REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
        backend.failFlush = true;
        CHECK(FAILS_HARD_IN_DEBUG(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)))
              == LS_ERROR);
    }

    CHECK(bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_ERROR);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
    CHECK(bcu->userEeprom->loadState(OT_ASSOC_TABLE) == assocTableState);
    CHECK(readErrorCode(*bcu, OT_ASSOC_TABLE) == ERROR_CODE_NO_FAULT);

    backend.failFlush = false;
    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)) == LS_UNLOADED);
    CHECK(readErrorCode(*bcu, OT_ADDR_TABLE) == ERROR_CODE_NO_FAULT);
}

// BCU2::storeLoadState() makes the extension of the user memory persistent before the load state (bcu2.cpp), also for
// DMP_LoadStateMachineWrite_RCo_IO.
TEST_CASE("SYSTEM B: Load Completed over PID_LOAD_STATE_CONTROL stores the extension before the load state",
          "[userEeprom][systemB]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SystemBTest> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;
    constexpr uint16_t GROUP_ADDRESS = 0x0901;
    // address table of System B: 2 octets count, then the group addresses, no individual address
    // (addr_tablesSYSTEMB.h, KNX 03_05_01 4.16.8.2.4)
    const std::vector<uint8_t> addressTable = {0x00, 0x01, HIGH_BYTE(GROUP_ADDRESS), lowByte(GROUP_ADDRESS)};

    REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, taskSegmentIo(SYSTEMB_TABLE)) == LS_LOADING);
    for (size_t i = 0; i < addressTable.size(); i++)
    {
        REQUIRE(memoryWrite(*bcu, static_cast<int>(SYSTEMB_TABLE + i), addressTable[i]));
    }
    REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
    REQUIRE(extension.isModified());

    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    CHECK_FALSE(extension.isModified());
    CHECK(backend.flushes == 1);
    // secures the behaviour, not the fix: AddrTablesSYSTEMB::indexOfAddr() reads the user memory, there is no RAM copy
    CHECK(bcu->addrTables->indexOfAddr(GROUP_ADDRESS) == 1);
}

namespace
{
    /**
     * User EEPROM of System B that rejects the writes to [rejectStart, rejectEnd), like a backend that can't write
     * (UserEeprom::writeBlock() returns false). System B takes no UserEepromBackend (see the test case "System B keeps
     * the RAM mirror of the user EEPROM"), so the rejection sits below the Memory API.
     */
    class RejectingUserEeprom final : public UserEepromSYSTEMB
    {
    public:
        /** Rejects every write that touches one of the @p length octets from @p start */
        void rejectWrites(const uint32_t start, const uint32_t length)
        {
            rejectStart = start;
            rejectEnd = start + length;
        }

        int rejectedWrites = 0; //!< writes rejected so far

    protected:
        [[nodiscard]] bool writeBlock(const uint32_t address, const uint8_t* src, const uint32_t count) override
        {
            if ((address < rejectEnd) && (address + count > rejectStart))
            {
                rejectedWrites++;
                return false;
            }
            return UserEepromSYSTEMB::writeBlock(address, src, count);
        }

    private:
        uint32_t rejectStart = 0;
        uint32_t rejectEnd = 0;
    };

    class RejectingSystemB final : public SYSTEMB
    {
    public:
        using SYSTEMB::processApci;

        explicit RejectingSystemB(RejectingUserEeprom* eeprom) :
            SYSTEMB(new UserRamSYSTEMB(), eeprom, new ComObjectsSYSTEMB(this), new AddrTablesSYSTEMB(this),
                    new PropertiesSYSTEMB(this))
        {}
    };

    /** Erases the flash before the members of a derived fixture: the user EEPROM reads its RAM mirror from it */
    struct ErasedFlash
    {
        ErasedFlash() { IAP_Init_Flash(0xff); }
    };

    /** System B with a @ref RejectingUserEeprom; the address table is in Loading, the group object table Unloaded */
    struct RejectingFixture : ErasedFlash
    {
        RejectingUserEeprom* const eeprom = new RejectingUserEeprom(); // the bcu deletes it
        RejectingSystemB bcu{eeprom};

        RejectingFixture()
        {
            bcu.begin(0x004c, 0x03f2, 0x10);
            REQUIRE(bcu.userEeprom->backend() == nullptr);
            REQUIRE(loadEvent(bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
            REQUIRE(bcu.userEeprom->loadState(OBJECT_IDX_GROUP_OBJECT_TABLE) == LS_UNLOADED);
        }

        /** Address of the value of a property in the user EEPROM */
        uint32_t propertyAddress(const uint8_t objectIdx, const PropertyID propertyId)
        {
            const PropertyDef* def = bcu.properties->propertyDef(objectIdx, propertyId);
            REQUIRE(def != nullptr);
            REQUIRE(def->valueMemory(&bcu) == bcu.userEeprom);
            return def->valueAddress(&bcu);
        }

        /**
         * KNX 03_05_01 4.23.2.3.2: the failed write is an error during the load process, the load state machines in
         * Loading go to Error; 4.2.28 and 03_07_02 20.011: their PID_ERROR_CODE is 1 (an interpretation, general device
         * fault, see propertiesSYSTEMB.cpp). An object that is not in Loading keeps its state and code.
         *
         * @param code PID_ERROR_CODE of @p objectIdx: 1, or the cause its load event set before the write failed
         */
        void checkLoadingObjectsInError(const uint8_t objectIdx, const uint8_t code = ERROR_CODE_GENERAL_DEVICE_FAULT)
        {
            CHECK(eeprom->rejectedWrites > 0);
            CHECK(bcu.userEeprom->loadState(objectIdx) == LS_ERROR);
            CHECK(readErrorCode(bcu, objectIdx) == code);
            CHECK(bcu.userEeprom->loadState(OT_ADDR_TABLE) == LS_ERROR);
            CHECK(readErrorCode(bcu, OT_ADDR_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
            CHECK(bcu.userEeprom->loadState(OBJECT_IDX_GROUP_OBJECT_TABLE) == LS_UNLOADED);
            CHECK(readErrorCode(bcu, OBJECT_IDX_GROUP_OBJECT_TABLE) == ERROR_CODE_NO_FAULT);
        }
    };

    /** Additional Load Control with the data relative allocation (KNX 03_05_03 3.5.1.2) of @p size octets */
    std::vector<uint8_t> dataRelativeAllocationIo(const uint32_t size, const uint8_t mode, const uint8_t fill)
    {
        std::vector<uint8_t> data = mask07xx::loadControlIo(LC_ADDITIONAL_LOAD_CONTROLS);
        data[1] = ST_DATA_RELATIVE_ALLOCATION;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 0] = static_cast<uint8_t>(size >> 24);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 1] = static_cast<uint8_t>(size >> 16);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 2] = static_cast<uint8_t>(size >> 8);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 3] = static_cast<uint8_t>(size);
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 4] = mode;
        data[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 5] = fill;
        return data;
    }
}

// KNX 03_05_03 3.5.1.2: the data relative allocation sets the table reference and the size of the segment, the mode 01h
// fills it. A write of it that fails is an error during the load process (03_05_01 4.23.2.3.2): the response holds
// Error.
// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B: a failed write of the data relative allocation sets the load state Error",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    RejectingFixture f;
    constexpr uint8_t FILL_MODE = 0x01;
    constexpr uint8_t FILL_BYTE = 0xA5;
    const uint32_t size = 0x10;
    const uint8_t code = ERROR_CODE_GENERAL_DEVICE_FAULT;
    REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);

    SECTION("table reference")
    {
        f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);
    }

    SECTION("MCB")
    {
        f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_MCB_TABLE), UserEepromSYSTEMB::MCB_ELEMENT_SIZE);
    }

    SECTION("fill byte")
    {
        // the first segment starts at the begin of the allocation range
        f.eeprom->rejectWrites(UserEepromSYSTEMB::ALLOCATION_START, 1);
    }

    CHECK(FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OT_ASSOC_TABLE, dataRelativeAllocationIo(size, FILL_MODE, FILL_BYTE)))
          == LS_ERROR);
    f.checkLoadingObjectsInError(OT_ASSOC_TABLE, code);
}

// Interpretation, the spec is read two ways: KNX 03_05_01 4.2.28 speaks of the last error before the transition to
// Error. If the load event cleans up after the size 0 or a segment that doesn't fit (the table reference is set to 0,
// 03_05_03 3.5.1.2) and that write fails too, the library keeps the code of the first error, the cause of the load
// event, because a write error while cleaning up would hide it.
TEST_CASE("SYSTEM B: a failed write while the load event cleans up keeps the first error code",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    RejectingFixture f;
    constexpr uint8_t FILL_MODE = 0x01;
    constexpr uint8_t FILL_BYTE = 0xA5;
    // DPT_ErrorClass_System (KNX 03_07_02 20.011)
    constexpr uint8_t ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY = 6;
    constexpr uint8_t ERROR_CODE_MEMORY_ALLOCATION_SIZE_ZERO = 8;
    uint32_t size = 0;
    uint8_t code = ERROR_CODE_MEMORY_ALLOCATION_SIZE_ZERO;
    REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);

    SECTION("table reference set to 0 after the size 0")
    {
        size = 0;
        code = ERROR_CODE_MEMORY_ALLOCATION_SIZE_ZERO;
    }

    SECTION("table reference set to 0 after a segment that doesn't fit")
    {
        size = UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START + 1;
        code = ERROR_CODE_INSUFFICIENT_NON_VOLATILE_MEMORY;
    }

    CHECK(FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OT_ASSOC_TABLE, dataRelativeAllocationIo(size, FILL_MODE, FILL_BYTE)))
          == LS_ERROR);
    f.checkLoadingObjectsInError(OT_ASSOC_TABLE, code);
}

// KNX 03_03_07 3.4.4.2: A_PropertyValue_Write answers a write that fails with no elements (nr_of_elem 0). In the user
// EEPROM a failed write during the load process is an error (03_05_01 4.23.2.3.2), like for MASK0701 above.
// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B: a failed write of a property while loading sets the load state Error",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    RejectingFixture f;
    REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    uint8_t objectIdx = OT_DEVICE;
    PropertyID propertyId = PID_ROUTING_COUNT;
    std::vector<uint8_t> value;

    SECTION("PID_MCB_TABLE, writable in Loading (4.2.27)")
    {
        objectIdx = OT_ASSOC_TABLE;
        propertyId = PID_MCB_TABLE;
        value = {0x00, 0x00, 0x00, 0x10, 0x00, 0x30, 0x00, 0x00}; // size 16, CRC control 0, access 30h, CRC 0
    }

    SECTION("PID_PROGRAM_VERSION, an array")
    {
        objectIdx = OBJECT_IDX_APPLICATION_PROGRAM1;
        propertyId = PID_PROGRAM_VERSION;
        value = {0x00, 0x4C, 0x12, 0x34, 0x56};
    }

    SECTION("PID_PEI_TYPE, a number")
    {
        objectIdx = OBJECT_IDX_APPLICATION_PROGRAM1;
        propertyId = PID_PEI_TYPE;
        value = {0x02};
    }

    SECTION("PID_ROUTING_COUNT of the device object, stored converted (4.3.2)")
    {
        value = {0x50};
    }

    f.eeprom->rejectWrites(f.propertyAddress(objectIdx, propertyId), static_cast<uint32_t>(value.size()));
    const Mask0701Fixture::ReadResult response =
            FAILS_HARD_IN_DEBUG(propertyWrite(f.bcu, objectIdx, propertyId, value));
    CHECK(response.count == 0);
    CHECK(response.data.empty());
    f.checkLoadingObjectsInError(OT_ASSOC_TABLE);
}

// KNX 03_05_02 3.31.2: the segment control record sets start address, PEI type and application ID of the application
// program. A write of it that fails is an error during the load process (03_05_01 4.23.2.3.2): the response holds
// Error. The other fields are written all the same, no part of the record is skipped.
// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B: a failed write of the segment control record sets the load state Error",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    RejectingFixture f;
    constexpr uint8_t OBJECT = OBJECT_IDX_APPLICATION_PROGRAM1;
    constexpr uint8_t PEI_TYPE = 0x02;
    const std::vector<uint8_t> applicationId = {0x00, 0x4C, 0x12, 0x34, 0x56}; // MM MM TT TT VV
    std::vector<uint8_t> record = taskSegmentIo(SYSTEMB_TABLE);
    record[DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 2] = PEI_TYPE;
    std::copy(applicationId.begin(), applicationId.end(),
              record.begin() + DMP_LOADSTATE_MACHINE_WRITE_RCO_IO_PAYLOAD_OFFSET + 3);
    REQUIRE(loadEvent(f.bcu, OBJECT, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    const uint32_t versionAddress = f.propertyAddress(OBJECT, PID_PROGRAM_VERSION);
    const uint32_t peiTypeAddress = f.propertyAddress(OBJECT, PID_PEI_TYPE);
    auto* const eeprom = static_cast<UserEepromSYSTEMB*>(f.bcu.userEeprom);
    bool versionRejected = false;

    SECTION("table reference")
    {
        f.eeprom->rejectWrites(f.propertyAddress(OBJECT, PID_TABLE_REFERENCE), 2);
    }

    SECTION("PEI type")
    {
        f.eeprom->rejectWrites(peiTypeAddress, 1);
    }

    SECTION("application ID")
    {
        f.eeprom->rejectWrites(versionAddress, static_cast<uint32_t>(applicationId.size()));
        versionRejected = true;
    }

    SECTION("allocation size")
    {
        f.eeprom->rejectWrites(UserEepromSYSTEMB::ALLOCATION_SIZE_FIELD_START +
                               (OBJECT - 1) * UserEepromSYSTEMB::ALLOCATION_SIZE_LENGTH,
                               UserEepromSYSTEMB::ALLOCATION_SIZE_LENGTH);
    }

    CHECK(FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OBJECT, record)) == LS_ERROR);
    f.checkLoadingObjectsInError(OBJECT);
    if (!versionRejected)
    {
        std::vector<uint8_t> version(applicationId.size());
        REQUIRE(eeprom->read(versionAddress, version.data(), static_cast<uint32_t>(version.size())));
        CHECK(version == applicationId);
    }
}
