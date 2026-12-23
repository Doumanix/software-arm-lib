/*
 * Tests of BCU2 and System B with the user EEPROM in RAM: the load states, a write of the user memory that fails while
 * loading, the load state Error and PID_ERROR_CODE of System B
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "load_state_helpers.h"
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


using namespace loadStateHelpers;

TEST_CASE("SYSTEM B reads the load states from the RAM mirror, also after a load event and a reset",
          "[userEeprom][loadStateCopy]")
{
    IAP_Init_Flash(0xff);
    checkLoadStateCopy<SYSTEMB>();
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
    template<class Bcu>
    uint8_t readErrorCode(Bcu& bcu, const uint8_t objectIdx)
    {
        const Mask0701Fixture::ReadResult response =
                propertyService(bcu, APCI_PROPERTY_VALUE_READ_PDU, objectIdx, PID_ERROR_CODE, {});
        REQUIRE(response.count == 1);
        REQUIRE(response.data.size() == 1);
        return response.data[0];
    }

    /** A System B with the user EEPROM in RAM and the flash (no backend, see the test case above) */
    std::unique_ptr<SYSTEMB> startSystemB()
    {
        auto bcu = std::make_unique<SYSTEMB>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        REQUIRE(bcu->userEeprom->backend() == nullptr);
        return bcu;
    }

    /**
     * What a scenario below checks: Spec the load states and the error codes the spec defines (KNX 03_05_01 4.23.2.3.2,
     * 4.2.28), Interpretation the error code 1 the library sets for a failed write (03_07_02 20.011, the spec assigns
     * no code to it).
     */
    enum class Expectation : uint8_t
    {
        Spec,
        Interpretation
    };

    /** Checks the load state @p state (Spec) or the error code @p code (Interpretation) of the object @p objectIdx */
    template<class Bcu>
    void checkObject(Bcu& bcu, const uint8_t objectIdx, const Expectation expectation, const uint8_t state,
                     const uint8_t code)
    {
        if (expectation == Expectation::Spec)
        {
            CHECK(bcu.userEeprom->loadState(objectIdx) == state);
            return;
        }
        CHECK(readErrorCode(bcu, objectIdx) == code);
    }

    /** Checks the error code @p code the spec defines for the object @p objectIdx, only for Expectation::Spec */
    template<class Bcu>
    void checkSpecErrorCode(Bcu& bcu, const uint8_t objectIdx, const Expectation expectation, const uint8_t code)
    {
        if (expectation == Expectation::Spec)
        {
            CHECK(readErrorCode(bcu, objectIdx) == code);
        }
    }

    /** Checks the load state @p actual in a response against @p expected, only for Expectation::Spec */
    void checkSpecState(const Expectation expectation, const int actual, const int expected)
    {
        if (expectation == Expectation::Spec)
        {
            CHECK(actual == expected);
        }
    }
} // namespace

namespace
{
    /**
     * KNX 03_05_01 4.23.2.3.2: a failed write during the load process is an error, the load state machines in Loading
     * go to Error (BCU2::userMemoryWriteFailed()), the others keep their state. 4.2.28: PID_ERROR_CODE tells the
     * reason, it is stored like the load state (4.23.1), the next flush writes it.
     */
    void failedFlushWhileLoading(const Expectation expectation)
    {
        const WriteFailureReset reset;
        IAP_Init_Flash(0xff);
        std::unique_ptr<SYSTEMB> bcu = startSystemB();
        download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
        REQUIRE(loadEvent(*bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);

        iap_fail_all = true;
        FAILS_HARD_IN_DEBUG(flushFromLoop(*bcu));
        iap_fail_all = false;
        checkObject(*bcu, OT_ASSOC_TABLE, expectation, LS_ERROR, ERROR_CODE_GENERAL_DEVICE_FAULT);
        checkObject(*bcu, OT_ADDR_TABLE, expectation, LS_LOADED, ERROR_CODE_NO_FAULT); // not loading: unchanged

        // the state and the code were kept in RAM, the next flush stores them: they are a change of the user EEPROM,
        // so loop() tries again (BcuDefault::flushUserMemoryFromLoop())
        flushFromLoop(*bcu);
        REQUIRE_FALSE(bcu->userEeprom->isModified()); // written to the flash
        bcu.reset();
        bcu = startSystemB();
        checkObject(*bcu, OT_ASSOC_TABLE, expectation, LS_ERROR, ERROR_CODE_GENERAL_DEVICE_FAULT);
        checkObject(*bcu, OT_ADDR_TABLE, expectation, LS_LOADED, ERROR_CODE_NO_FAULT);
    }
} // namespace

TEST_CASE("SYSTEM B: a failed flush while loading sets the load state Error", "[userEeprom][loadStateError][systemB]")
{
    failedFlushWhileLoading(Expectation::Spec);
}

// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011, propertiesSYSTEMB.cpp), and the case asserts it.
TEST_CASE("SYSTEM B current behaviour: a failed flush while loading sets PID_ERROR_CODE 1",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    failedFlushWhileLoading(Expectation::Interpretation);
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
        // the first octet holds the object in the upper and the load event in the lower nibble
        constexpr size_t LOAD_CONTROL_INDEX = 0;
        constexpr uint8_t LOAD_CONTROL_OBJECT_Pos = 4;
        uint8_t data[DMP_LOADSTATE_MACHINE_WRITE_RCO_MEM_LENGTH] = {};
        data[LOAD_CONTROL_INDEX] = static_cast<uint8_t>((objectIdx << LOAD_CONTROL_OBJECT_Pos) | loadControl);
        REQUIRE(bcu.processApciMemoryWritePDU(LOAD_CONTROL_ADDR, data, sizeof(data)));
        return bcu.userEeprom->loadState(objectIdx);
    }
}

namespace
{
    /**
     * BCU2::storeLoadState(): the user memory can't be written for a load event of DMP_LoadStateMachineWrite_RCo_Mem,
     * the object goes to Error; only Unload leaves Error and clears the code (03_05_01 4.2.28, 4.23.2.3.3 Table 94).
     * The extension of the user memory is the part that fails (bcu2.cpp, storeLoadState), System B keeps the user
     * EEPROM in RAM.
     */
    void loadEventMemNotStored(const Expectation expectation)
    {
        IAP_Init_Flash(0xff);
        ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
        UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
        std::unique_ptr<SYSTEMB> bcu = startSystemB();
        bcu->setUserMemoryExtension(&extension);
        constexpr uint8_t EXTENSION_VALUE = 0x5A;
        int state = LS_UNLOADED;

        SECTION("Load Completed of an object in Loading")
        {
            REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
            REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, systemBSegmentIo()) == LS_LOADING);
            REQUIRE(memoryWrite(*bcu, SYSTEMB_TABLE, 0x01));
            REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
            backend.failFlush = true;
            state = FAILS_HARD_IN_DEBUG(loadEventMem(*bcu, OT_ADDR_TABLE, LC_LOAD_COMPLETED));
        }

        SECTION("Start Loading of an object in Loaded")
        {
            // not in Loading: BCU2::userMemoryWriteFailed() doesn't touch it, SYSTEMB::loadStateWriteFailed() does
            download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
            REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
            backend.failFlush = true;
            state = FAILS_HARD_IN_DEBUG(loadEventMem(*bcu, OT_ADDR_TABLE, LC_START_LOADING));
        }

        checkSpecState(expectation, state, LS_ERROR);
        checkObject(*bcu, OT_ADDR_TABLE, expectation, LS_ERROR, ERROR_CODE_GENERAL_DEVICE_FAULT);
        checkObject(*bcu, OT_ASSOC_TABLE, expectation, LS_UNLOADED, ERROR_CODE_NO_FAULT);

        backend.failFlush = false;
        checkSpecState(expectation, loadEventMem(*bcu, OT_ADDR_TABLE, LC_UNLOAD), LS_UNLOADED);
        checkSpecErrorCode(*bcu, OT_ADDR_TABLE, expectation, ERROR_CODE_NO_FAULT);
    }
} // namespace

TEST_CASE("SYSTEM B: a load event that can't be stored sets the load state Error, Unload clears the code",
          "[userEeprom][loadStateError][systemB]")
{
    loadEventMemNotStored(Expectation::Spec);
}

// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B current behaviour: a load event that can't be stored sets PID_ERROR_CODE 1",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    loadEventMemNotStored(Expectation::Interpretation);
}

namespace
{
    /**
     * DMP_LoadStateMachineWrite_RCo_IO (KNX 03_05_02 3.31.3) is stored by BCU2::storeLoadState() like RCo_Mem above
     * (propertiesSYSTEMB.cpp, propertyValueWriteTelegram); the response holds the stored state (03_03_07 3.4.4.2).
     */
    void loadEventIoNotStored(const Expectation expectation)
    {
        IAP_Init_Flash(0xff);
        ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
        UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
        std::unique_ptr<SYSTEMB> bcu = startSystemB();
        bcu->setUserMemoryExtension(&extension);
        constexpr uint8_t EXTENSION_VALUE = 0x5A;
        const uint8_t assocTableState = bcu->userEeprom->loadState(OT_ASSOC_TABLE);
        int state = LS_UNLOADED;

        SECTION("Load Completed of an object in Loading")
        {
            REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
            REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, systemBSegmentIo()) == LS_LOADING);
            REQUIRE(memoryWrite(*bcu, SYSTEMB_TABLE, 0x01));
            REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
            backend.failFlush = true;
            state = FAILS_HARD_IN_DEBUG(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)));
        }

        SECTION("Start Loading of an object in Loaded")
        {
            download(*bcu, OT_ADDR_TABLE, SYSTEMB_TABLE);
            REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
            backend.failFlush = true;
            state = FAILS_HARD_IN_DEBUG(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)));
        }

        checkSpecState(expectation, state, LS_ERROR);
        checkObject(*bcu, OT_ADDR_TABLE, expectation, LS_ERROR, ERROR_CODE_GENERAL_DEVICE_FAULT);
        checkObject(*bcu, OT_ASSOC_TABLE, expectation, assocTableState, ERROR_CODE_NO_FAULT);

        backend.failFlush = false;
        checkSpecState(expectation, loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_UNLOAD)), LS_UNLOADED);
        checkSpecErrorCode(*bcu, OT_ADDR_TABLE, expectation, ERROR_CODE_NO_FAULT);
    }
} // namespace

TEST_CASE("SYSTEM B: a load event over PID_LOAD_STATE_CONTROL that can't be stored is answered with Error",
          "[userEeprom][loadStateError][systemB]")
{
    loadEventIoNotStored(Expectation::Spec);
}

// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B current behaviour: a load event over PID_LOAD_STATE_CONTROL that can't be stored sets code 1",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    loadEventIoNotStored(Expectation::Interpretation);
}

// BCU2::storeLoadState() makes the extension of the user memory persistent before the load state (bcu2.cpp), also for
// DMP_LoadStateMachineWrite_RCo_IO.
TEST_CASE("SYSTEM B: Load Completed over PID_LOAD_STATE_CONTROL stores the extension before the load state",
          "[userEeprom][systemB]")
{
    IAP_Init_Flash(0xff);
    ProbeBackend backend(SYSTEMB_EXTENSION_SIZE);
    UserMemoryExtension extension(SYSTEMB_EXTENSION_START, SYSTEMB_EXTENSION_SIZE, &backend); // outlives the bcu
    std::unique_ptr<SYSTEMB> bcu = startSystemB();
    bcu->setUserMemoryExtension(&extension);
    constexpr uint8_t EXTENSION_VALUE = 0x5A;
    constexpr uint16_t GROUP_ADDRESS = 0x0901;
    // address table of System B: 2 octets count, then the group addresses, no individual address
    // (addr_tablesSYSTEMB.h, KNX 03_05_01 4.16.8.2.4)
    const std::vector<uint8_t> addressTable = {0x00, 0x01, HIGH_BYTE(GROUP_ADDRESS), lowByte(GROUP_ADDRESS)};

    REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    REQUIRE(loadEvent(*bcu, OT_ADDR_TABLE, systemBSegmentIo()) == LS_LOADING);
    for (size_t i = 0; i < addressTable.size(); i++)
    {
        REQUIRE(memoryWrite(*bcu, static_cast<int>(SYSTEMB_TABLE + i), addressTable[i]));
    }
    REQUIRE(extension.write(SYSTEMB_EXTENSION_START, &EXTENSION_VALUE, 1));
    REQUIRE(extension.isModified());

    CHECK(loadEvent(*bcu, OT_ADDR_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) == LS_LOADED);
    CHECK_FALSE(extension.isModified());
    CHECK(backend.flushes == 1);
    // AddrTablesSYSTEMB::indexOfAddr() reads the user memory of the loaded table, there is no RAM copy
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

    /** System B with a @ref RejectingUserEeprom and the other parts of SYSTEMB::SYSTEMB() */
    class RejectingSystemB final : public SYSTEMB
    {
    public:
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

        /**
         * Address of the value of a property in the user EEPROM, from the layout of the store of the core and the
         * places of its values (PropertiesSYSTEMB::VALUE_OFFSETS); the properties of the cases below
         */
        uint32_t propertyAddress(const uint8_t objectIdx, const PropertyID propertyId)
        {
            const SystemBLayout& layout = static_cast<UserEepromSYSTEMB*>(bcu.userEeprom)->store().memoryLayout();
            const uint32_t tableIdx = objectIdx - OBJECT_IDX_ADDRESS_TABLE; // the objects 1 to 5 have the tables 0 to 4
            switch (propertyId)
            {
                case PID_TABLE_REFERENCE:
                    return layout.start + layout.tableAddrOffsets[tableIdx];
                case PID_MCB_TABLE:
                    return UserEepromSYSTEMB::mcbElementAddress(tableIdx, 1);
                case PID_PROGRAM_VERSION:
                    REQUIRE(objectIdx == OBJECT_IDX_APPLICATION_PROGRAM1);
                    return layout.start + PropertiesSYSTEMB::VALUE_OFFSETS.offset(SystemBValue::Program1Version);
                case PID_PEI_TYPE:
                    REQUIRE(objectIdx == OBJECT_IDX_APPLICATION_PROGRAM1);
                    return layout.start + PropertiesSYSTEMB::VALUE_OFFSETS.offset(SystemBValue::Program1PeiType);
                case PID_ROUTING_COUNT:
                    return layout.start + PropertiesSYSTEMB::VALUE_OFFSETS.offset(SystemBValue::RoutingCount);
                default:
                    FAIL("no address of the property in this test");
                    return 0;
            }
        }

        /**
         * KNX 03_05_01 4.23.2.3.2: the failed write is an error during the load process, the load state machines in
         * Loading go to Error (Expectation::Spec); 4.2.28 and 03_07_02 20.011: their PID_ERROR_CODE is 1 (an
         * interpretation, general device fault, see propertiesSYSTEMB.cpp, Expectation::Interpretation). An object
         * that is not in Loading keeps its state and code.
         */
        void checkLoadingObjectsInError(const uint8_t objectIdx, const Expectation expectation)
        {
            CHECK(eeprom->rejectedWrites > 0);
            checkObject(bcu, objectIdx, expectation, LS_ERROR, ERROR_CODE_GENERAL_DEVICE_FAULT);
            checkObject(bcu, OT_ADDR_TABLE, expectation, LS_ERROR, ERROR_CODE_GENERAL_DEVICE_FAULT);
            checkObject(bcu, OBJECT_IDX_GROUP_OBJECT_TABLE, expectation, LS_UNLOADED, ERROR_CODE_NO_FAULT);
        }
    };
}

namespace
{
    /**
     * KNX 03_05_03 3.5.1.2: the data relative allocation sets the table reference and the size of the segment, the
     * mode 01h fills it. A write of it that fails is an error during the load process (03_05_01 4.23.2.3.2): the
     * response holds Error.
     */
    void failedAllocationWrite(const Expectation expectation)
    {
        RejectingFixture f;
        constexpr uint8_t FILL_MODE = 0x01;
        constexpr uint8_t FILL_BYTE = 0xA5;
        const uint32_t size = 0x10;
        REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);

        SECTION("table reference")
        {
            f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);
        }

        SECTION("MCB")
        {
            f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_MCB_TABLE),
                                   UserEepromSYSTEMB::MCB_ELEMENT_SIZE);
        }

        SECTION("fill byte")
        {
            // the first segment starts at the begin of the allocation range
            f.eeprom->rejectWrites(UserEepromSYSTEMB::ALLOCATION_START, 1);
        }

        const std::vector<uint8_t> allocation = dataRelativeAllocationIo(size, FILL_MODE, FILL_BYTE);
        const int state = FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OT_ASSOC_TABLE, allocation));
        checkSpecState(expectation, state, LS_ERROR);
        f.checkLoadingObjectsInError(OT_ASSOC_TABLE, expectation);
    }
} // namespace

TEST_CASE("SYSTEM B: a failed write of the data relative allocation sets the load state Error",
          "[userEeprom][loadStateError][systemB]")
{
    failedAllocationWrite(Expectation::Spec);
}

// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B current behaviour: a failed write of the data relative allocation sets PID_ERROR_CODE 1",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    failedAllocationWrite(Expectation::Interpretation);
}

// KNX 03_05_01 4.2.28: PID_ERROR_CODE holds "the last error that occurred before the load state 'Error' is set". The
// load event cleans up after the size 0 (code 8) or a segment that doesn't fit (code 6) and sets the table reference
// to 0 (03_05_03 3.5.1.2); that write fails, too. The failed write is the last error before Error, its code 1 (an
// interpretation, see the cases above) replaces the code of the allocation.
TEST_CASE("SYSTEM B: a failed write while the load event cleans up sets the last error code",
          "[userEeprom][loadStateError][systemB]")
{
    // the size 0 and a segment that doesn't fit, both set the table reference to 0
    static constexpr uint32_t SIZE_ZERO = 0;
    static constexpr uint32_t SIZE_TOO_LARGE =
            UserEepromSYSTEMB::ALLOCATION_END - UserEepromSYSTEMB::ALLOCATION_START + 1;
    const uint32_t size = GENERATE(SIZE_ZERO, SIZE_TOO_LARGE);
    CAPTURE(size);
    RejectingFixture f;
    constexpr uint8_t FILL_MODE = 0x01;
    constexpr uint8_t FILL_BYTE = 0xA5;
    REQUIRE(loadEvent(f.bcu, OT_ASSOC_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) == LS_LOADING);
    f.eeprom->rejectWrites(f.propertyAddress(OT_ASSOC_TABLE, PID_TABLE_REFERENCE), 2);

    CHECK(FAILS_HARD_IN_DEBUG(loadEvent(f.bcu, OT_ASSOC_TABLE, dataRelativeAllocationIo(size, FILL_MODE, FILL_BYTE)))
          == LS_ERROR);
    f.checkLoadingObjectsInError(OT_ASSOC_TABLE, Expectation::Spec);
    // the last error before Error: the code of the failed write, not the 8 or 6 of the allocation
    CHECK(readErrorCode(f.bcu, OT_ASSOC_TABLE) == ERROR_CODE_GENERAL_DEVICE_FAULT);
}

namespace
{
    /**
     * KNX 03_03_07 3.4.4.2: A_PropertyValue_Write answers a write that fails with no elements (nr_of_elem 0). In the
     * user EEPROM a failed write during the load process is an error (03_05_01 4.23.2.3.2), like for the load events
     * above.
     */
    void failedPropertyWrite(const Expectation expectation)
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
        checkSpecState(expectation, response.count, 0);
        checkSpecState(expectation, static_cast<int>(response.data.size()), 0);
        f.checkLoadingObjectsInError(OT_ASSOC_TABLE, expectation);
    }
} // namespace

TEST_CASE("SYSTEM B: a failed write of a property while loading sets the load state Error",
          "[userEeprom][loadStateError][systemB]")
{
    failedPropertyWrite(Expectation::Spec);
}

// Interpretation, the spec assigns no error code to a failed write: the library sets the code 1, general device
// fault (KNX 03_05_01 4.2.28, 03_07_02 20.011), and the case asserts it.
TEST_CASE("SYSTEM B current behaviour: a failed write of a property while loading sets PID_ERROR_CODE 1",
          "[userEeprom][loadStateError][systemB][interpretation]")
{
    failedPropertyWrite(Expectation::Interpretation);
}

// KNX 03_03_07 3.5.8: the key is stored in the key table. If that write fails, nothing is stored. Interpretation, the
// spec names FFh only for a current level above the requested one: the response is FFh like for a level without a
// key, and a debug build stops (failHardInDebug()).
TEST_CASE("SYSTEM B current behaviour: a failed write of a key is answered with FFh",
          "[userEeprom][key-write][systemB][interpretation]")
{
    // the key of the level 1 at 33E0h in the key table (userEepromSYSTEMB.h)
    constexpr uint32_t KEY_LEVEL_1_ADDRESS = 0x33E0;
    constexpr uint32_t KEY_SIZE = 4;
    constexpr uint8_t LEVEL_1 = 1;
    constexpr uint32_t KEY = 0x9ABCDEF0;
    constexpr uint8_t KEY_RESPONSE_FAILED = 0xFF;
    RejectingFixture f;
    const auto* const keys = static_cast<const UserEepromSYSTEMB*>(f.bcu.userEeprom);
    const uint32_t keyBefore = keys->accessKey(LEVEL_1);
    f.eeprom->rejectWrites(KEY_LEVEL_1_ADDRESS, KEY_SIZE);

    CHECK(FAILS_HARD_IN_DEBUG(keyWrite(f.bcu, LEVEL_1, KEY)) == KEY_RESPONSE_FAILED);
    CHECK(f.eeprom->rejectedWrites > 0);
    CHECK(keys->accessKey(LEVEL_1) == keyBefore);
}
