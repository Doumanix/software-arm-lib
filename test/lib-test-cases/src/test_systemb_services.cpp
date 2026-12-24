/*
 * Tests for SystemBServices, the application layer services of the System B core, with a store on a RAM mirror, the
 * interface objects 0 to 5 and a fake host. The requests and responses are APDUs from the TPCI octet on (KNX 03_03_07
 * v02.01.01, the figures are named at each case); the lengths count the octets behind the TPCI octet.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/apci.h>
#include <sblib/eib/serial_number.h>
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/layout.h>
#include <sblib/eib/systemb/persist.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>
#include <sblib/eib/systemb/store.h>
#include <cstdint>
#include <cstring>
#include <catch.hpp>

namespace
{
    // A layout of the test as in test_systemb_properties.cpp: 1 KiB from 1000h, the allocation range 1200h..13FFh,
    // the load states of the objects 0 to 5 from 00h, 3 keys of 4 octets from 74h, the values from 80h on.
    constexpr uint32_t START = 0x1000;
    constexpr uint32_t SIZE = 0x400;
    constexpr uint32_t ALLOCATION_START = 0x1200;
    constexpr uint32_t ALLOCATION_END = 0x1400;
    constexpr uint32_t LOAD_STATE_OFFSET = 0x00;
    constexpr uint8_t KEY_LEVELS = 3;
    constexpr uint32_t SERIAL_NUMBER_OFFSET = 0x88;

    constexpr SystemBLayout LAYOUT = {START,
                                      SIZE,
                                      ALLOCATION_START,
                                      ALLOCATION_END,
                                      LOAD_STATE_OFFSET,
                                      SystemBProperties::OBJECT_COUNT,
                                      {0x08, 0x0A, 0x0C, 0x0E, 0x10},
                                      0x20,
                                      {1, 1, 1, 3, 1},
                                      0x58,
                                      0x6C,
                                      0x74,
                                      KEY_LEVELS};

    // in the order of SystemBValue
    constexpr SystemBValueOffsets VALUE_OFFSETS = {
            {0x80, 0x82, 0x83, 0x84, 0x86, SERIAL_NUMBER_OFFSET, 0x8E, 0x94, 0xA0, 0xA5, 0xA8, 0xAD}};

    constexpr uint16_t MASK_VERSION = 0x07B0; //!< System B (KNX 03_05_01 4.1, 06 Profiles 4.2)
    constexpr uint8_t RAM_VALUE_COUNT = 3;    //!< values of SystemBRamValue
    constexpr uint8_t ADDRESS_TABLE = 1;      //!< interface object of the address table (KNX 03_05_03 3.9.3.3)

    // the memory of the fake host outside of the store, from 0100h
    constexpr uint16_t HOST_MEMORY_START = 0x0100;
    constexpr uint16_t HOST_MEMORY_SIZE = 0x20;

    // APDU buffer: the TPCI octet and SBLIB_MAX_APDU_LENGTH octets behind it
    // TPCI octet with the APCI bits 9 and 8 set (03Dxh): T_Data_Individual, T_Data_Connected with the sequence number 0
    // (KNX 03_03_04 v01.02.03 Figure 3)
    constexpr uint8_t TPCI_INDIVIDUAL_APCI_3 = 0x03;
    constexpr uint8_t TPCI_CONNECTED_APCI_3 = 0x43;
    constexpr uint8_t APDU_SIZE = 1 + SBLIB_MAX_APDU_LENGTH;

    // load states (KNX 03_05_01 4.23.2.3.1 Table 92) and load events (Table 93)
    constexpr uint8_t UNLOADED = 0;
    constexpr uint8_t LOADED = 1;
    constexpr uint8_t LOADING = 2;
    constexpr uint8_t LOAD_EVENT_START = 1;

    constexpr uint8_t DEVICE_CONTROL_VERIFY = 0x04; //!< PID_DEVICE_CONTROL bit 2, verify mode (KNX 03_05_01 4.2.14)
    constexpr uint32_t KEY_NONE = 0xFFFFFFFF;       //!< no key, KNX 03_03_07 3.5.8

    /** Persist of the test: copies the writes into the mirror */
    class MirrorPersist final : public SystemBPersist
    {
    public:
        bool load(uint8_t* /* mirror */, const uint32_t /* size */) override { return true; }

        bool write(uint8_t* mirror, const uint32_t offset, const uint8_t* src, const uint32_t count) override
        {
            memcpy(mirror + offset, src, count);
            return true;
        }

        bool save(const uint8_t* /* mirror */, const uint32_t /* size */) override { return true; }
    };

    /**
     * Host of the test: keeps the load states in the store like a device, a memory of HOST_MEMORY_SIZE octets from
     * HOST_MEMORY_START, the volatile values and the address; counts the effects
     */
    class FakeHost final : public SystemBHost
    {
    public:
        explicit FakeHost(SystemBStore& store) :
            store(store)
        {}

        uint8_t loadState(const uint8_t objectIdx) const override { return store.loadState(objectIdx); }

        uint8_t storeLoadState(const uint8_t objectIdx, const uint8_t state) override
        {
            storedLoadStates++;
            REQUIRE(store.setLoadState(objectIdx, state));
            return state;
        }

        bool applicationLoaded() const override { return false; }

        void userMemoryWriteFailed() const override {}

        bool programmingMode() override { return programming; }

        bool setProgrammingMode(const bool newMode) override
        {
            programming = newMode;
            return true;
        }

        void requestRestart(const RestartType type) override
        {
            restarts++;
            restartType = type;
        }

        uint8_t ramValue(const SystemBRamValue value) const override { return ram[static_cast<uint8_t>(value)]; }

        void setRamValue(const SystemBRamValue value, const uint8_t octet) override
        {
            ram[static_cast<uint8_t>(value)] = octet;
        }

        bool readTable(uint8_t /* objectIdx */, uint32_t /* offset */, uint8_t* /* buffer */,
                       uint32_t /* length */) override
        {
            return false;
        }

        bool readMemory(const uint32_t address, uint8_t* dst, const uint32_t count) override
        {
            if (!inMemory(address, count))
            {
                return false;
            }
            memcpy(dst, memory + (address - HOST_MEMORY_START), count);
            return true;
        }

        bool writeMemory(const uint32_t address, const uint8_t* src, const uint32_t count) override
        {
            if (rejectWrites || !inMemory(address, count))
            {
                return false;
            }
            memcpy(memory + (address - HOST_MEMORY_START), src, count);
            return true;
        }

        void setOwnAddress(const uint16_t address) override { ownAddress = address; }

        SystemBStore& store;
        uint8_t memory[HOST_MEMORY_SIZE] = {};
        uint8_t ram[RAM_VALUE_COUNT] = {};
        bool programming = false;
        bool rejectWrites = false;
        int storedLoadStates = 0;
        int restarts = 0;
        RestartType restartType = RestartType::None;
        uint16_t ownAddress = 0;

    private:
        static bool inMemory(const uint32_t address, const uint32_t count)
        {
            return (address >= HOST_MEMORY_START) && (address + count <= HOST_MEMORY_START + HOST_MEMORY_SIZE);
        }
    };

    /** The core with the objects 0 to 5, the services and a response buffer */
    struct ServicesFixture
    {
        uint8_t mirror[SIZE] = {};
        MirrorPersist persist;
        SystemBStore store{LAYOUT, mirror, &persist};
        FakeHost host{store};
        SystemBProperties properties{store, host, VALUE_OFFSETS};
        PropertyObjectList list{properties.objects(), SystemBProperties::OBJECT_COUNT};
        SystemBServices services{store, list, host, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// A request of @p apduLength octets behind the TPCI octet
        SystemBServiceResult request(const ApciCommand apciCmd, const uint8_t* apdu, const uint8_t apduLength)
        {
            return services.processApci(apciCmd, apdu, apduLength, response, responseLength);
        }
    };

    /// @return the octets behind the TPCI octet of an APDU of @p size octets
    constexpr uint8_t lengthOf(const size_t size)
    {
        return static_cast<uint8_t>(size - 1);
    }
} // namespace

// KNX 03_03_07 3.5.3 Figures 74 and 75: A_Memory_Read (0200h | number, address) is answered by A_Memory_Response
// (0240h | number, address, data); an unreachable address with the number 0. A request shorter than 4 octets is
// ignored.
TEST_CASE("SystemBServices A_Memory_Read", "[systemb][services]")
{
    ServicesFixture f;
    f.host.memory[0] = 0x11;
    f.host.memory[1] = 0x22;
    const uint8_t read[] = {0x02, 0x02, 0x01, 0x00};

    REQUIRE(f.request(APCI_MEMORY_READ_PDU, read, lengthOf(sizeof(read))) == SystemBServiceResult::Response);
    const uint8_t expected[] = {0x02, 0x42, 0x01, 0x00, 0x11, 0x22};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    SECTION("an unreachable address is answered with the number 0")
    {
        const uint8_t unreachable[] = {0x02, 0x02, 0x20, 0x00};
        REQUIRE(f.request(APCI_MEMORY_READ_PDU, unreachable, lengthOf(sizeof(unreachable))) ==
                SystemBServiceResult::Response);
        const uint8_t empty[] = {0x02, 0x40, 0x20, 0x00};
        REQUIRE(f.responseLength == lengthOf(sizeof(empty)));
        CHECK(memcmp(f.response, empty, sizeof(empty)) == 0);
    }

    SECTION("a request without the address octets is ignored")
    {
        CHECK(f.request(APCI_MEMORY_READ_PDU, read, lengthOf(sizeof(read)) - 1) == SystemBServiceResult::NoResponse);
    }
}

// KNX 03_03_07 3.5.4 Figure 76: A_Memory_Write (0280h | number, address, data); PID_DEVICE_CONTROL bit 2 (verify mode,
// KNX 03_05_01 4.2.14) answers the write with an A_Memory_Response of the data read back, a failed write with the
// number 0. A number that doesn't match the data is ignored.
TEST_CASE("SystemBServices A_Memory_Write with and without verify", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t write[] = {0x02, 0x82, 0x01, 0x10, 0xA5, 0x5A};

    SECTION("without verify there is no response")
    {
        CHECK(f.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::NoResponse);
        CHECK(f.host.memory[0x10] == 0xA5);
        CHECK(f.host.memory[0x11] == 0x5A);
    }

    SECTION("with verify the data are read back")
    {
        f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL_VERIFY;
        REQUIRE(f.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x02, 0x42, 0x01, 0x10, 0xA5, 0x5A};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
    }

    SECTION("with verify a failed write is answered with the number 0")
    {
        f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL_VERIFY;
        f.host.rejectWrites = true;
        REQUIRE(f.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x02, 0x40, 0x01, 0x10};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
    }

    SECTION("a number that doesn't match the data is ignored")
    {
        f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL_VERIFY;
        const uint8_t mismatch[] = {0x02, 0x83, 0x01, 0x10, 0xA5, 0x5A};
        CHECK(f.request(APCI_MEMORY_WRITE_PDU, mismatch, lengthOf(sizeof(mismatch))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.memory[0x10] == 0);
    }
}

// KNX 03_05_02 v02.01.02 3.31.2 p. 134 and 3.33.2: DMP_LoadStateMachineWrite_RCo_Mem (0104h) and
// DMP_LoadStateMachineRead_RCo_Mem (from B6E9h on) are for the mask 070nh only and not for further developments, the
// core has no load state machine in the memory. A write of a load event at 0104h is an ordinary memory write to the
// host and changes no load state; a read from B6E9h, where the host has no memory, is answered with the number 0
// (03_03_07 v02.01.01 3.5.3 p. 109).
TEST_CASE("SystemBServices A_Memory_Write and A_Memory_Read at the load state machine of the mask 070nh",
          "[systemb][services]")
{
    ServicesFixture f;
    f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL_VERIFY;
    constexpr uint16_t LOAD_CONTROL_ADDRESS = 0x0104;
    constexpr uint8_t OBJECT_EVENT = (ADDRESS_TABLE << 4) | LOAD_EVENT_START;
    const uint8_t startLoading[] = {0x02, 0x8A, 0x01, 0x04, OBJECT_EVENT, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const int storedBefore = f.host.storedLoadStates;

    REQUIRE(f.request(APCI_MEMORY_WRITE_PDU, startLoading, lengthOf(sizeof(startLoading))) ==
            SystemBServiceResult::Response);
    CHECK(f.store.loadState(ADDRESS_TABLE) == UNLOADED);
    CHECK(f.host.storedLoadStates == storedBefore);
    CHECK(f.host.memory[LOAD_CONTROL_ADDRESS - HOST_MEMORY_START] == OBJECT_EVENT);

    const uint8_t readLoadState[] = {0x02, 0x01, 0xB6, 0xE9 + ADDRESS_TABLE};
    REQUIRE(f.request(APCI_MEMORY_READ_PDU, readLoadState, lengthOf(sizeof(readLoadState))) ==
            SystemBServiceResult::Response);
    const uint8_t expected[] = {0x02, 0x40, 0xB6, 0xE9 + ADDRESS_TABLE};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
}

// KNX 03_03_07 3.4.2.1 Figures 36 and 38: A_DeviceDescriptor_Read (0300h | type) of the type 0 is answered with the
// mask version (KNX 03_05_01 4.1, 07B0h for System B); the device has no other type.
TEST_CASE("SystemBServices A_DeviceDescriptor_Read", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t type0[] = {0x03, 0x00};
    REQUIRE(f.request(APCI_DEVICEDESCRIPTOR_READ_PDU, type0, lengthOf(sizeof(type0))) ==
            SystemBServiceResult::Response);
    const uint8_t expected[] = {0x03, 0x40, 0x07, 0xB0};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    const uint8_t type2[] = {0x03, 0x02};
    CHECK(f.request(APCI_DEVICEDESCRIPTOR_READ_PDU, type2, lengthOf(sizeof(type2))) ==
          SystemBServiceResult::NoResponse);
}

// KNX 03_03_07 3.4.2.2 Figure 39: the basic restart (0380h) has no response, the device restarts.
TEST_CASE("SystemBServices A_Restart basic restart", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t restart[] = {0x03, 0x80};
    CHECK(f.request(APCI_BASIC_RESTART_PDU, restart, lengthOf(sizeof(restart))) == SystemBServiceResult::NoResponse);
    CHECK(f.host.restarts == 1);
    CHECK(f.host.restartType == RestartType::Basic);
}

// KNX 03_03_07 3.4.2.2 Figures 40 and 41, 03_05_02 3.7.1.2: the Master Reset (0381h, Erase Code, Channel Number) is
// confirmed with the Error Code and the process time; the Resources are reset only after the response is sent
// (3.7.1.2.2). 02h resets to the ex-factory state with the default IA FFFFh (Table 6), the keys get FFFFFFFFh
// (3.7.1.2.3.2.3). A negative confirmation has the process time 0 and does not restart.
TEST_CASE("SystemBServices A_Restart Master Reset after the response", "[systemb][services]")
{
    ServicesFixture f;
    constexpr uint32_t KEY = 0x12345678;
    REQUIRE(f.store.setAccessKey(1, KEY));
    REQUIRE(f.store.setLoadState(ADDRESS_TABLE, LOADED));
    f.host.ownAddress = 0x1101;

    SECTION("02h Factory Reset")
    {
        const uint8_t reset[] = {0x03, 0x81, 0x02, 0x00};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xA1, 0x00, 0x00, 0x01};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.restartType == RestartType::Master);

        // nothing is reset before the response is sent
        CHECK(f.store.accessKey(1) == KEY);
        CHECK(f.store.loadState(ADDRESS_TABLE) == LOADED);
        CHECK(f.host.ownAddress == 0x1101);

        f.services.afterResponseSent();
        CHECK(f.store.accessKey(1) == KEY_NONE);
        CHECK(f.store.loadState(ADDRESS_TABLE) == UNLOADED);
        CHECK(f.host.ownAddress == 0xFFFF);
    }

    SECTION("03h Reset IA is not supported")
    {
        const uint8_t reset[] = {0x03, 0x81, 0x03, 0x00};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xA1, 0x02, 0x00, 0x00};
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.restarts == 0);
        f.services.afterResponseSent();
        CHECK(f.store.accessKey(1) == KEY);
    }

    SECTION("07h with a Channel Number other than 00h")
    {
        const uint8_t reset[] = {0x03, 0x81, 0x07, 0x01};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset))) == SystemBServiceResult::Response);
        CHECK(f.response[2] == 0x03); // Error Code 03h, Table 5
        f.services.afterResponseSent();
        CHECK(f.store.loadState(ADDRESS_TABLE) == LOADED);
    }

    SECTION("a request without the Channel Number is ignored")
    {
        const uint8_t shortReset[] = {0x03, 0x81, 0x02};
        CHECK(f.request(APCI_MASTER_RESET_PDU, shortReset, lengthOf(sizeof(shortReset))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.restarts == 0);
    }
}

// KNX 03_03_07 3.5.7 Figures 86 and 87: A_Authorize_Request (03D1h, reserved octet, key) is answered with the level;
// System B has no access protected areas and grants the level 0 for every key (06 Profiles 4.2 note 10). The service
// is connection oriented only (03_03_07 v02.01.01 Table 1 p. 10): a T_Data_Individual is ignored, like a request
// without the whole key.
TEST_CASE("SystemBServices A_Authorize_Request", "[systemb][services]")
{
    ServicesFixture f;
    REQUIRE(f.store.setAccessKey(0, 0x11111111));
    const uint8_t authorize[] = {TPCI_CONNECTED_APCI_3, 0xD1, 0x00, 0x22, 0x22, 0x22, 0x22};
    REQUIRE(f.request(APCI_AUTHORIZE_REQUEST_PDU, authorize, lengthOf(sizeof(authorize))) ==
            SystemBServiceResult::Response);
    const uint8_t expected[] = {0x03, 0xD2, 0x00};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    SECTION("a connectionless request is ignored")
    {
        const uint8_t individual[] = {TPCI_INDIVIDUAL_APCI_3, 0xD1, 0x00, 0x22, 0x22, 0x22, 0x22};
        CHECK(f.request(APCI_AUTHORIZE_REQUEST_PDU, individual, lengthOf(sizeof(individual))) ==
              SystemBServiceResult::NoResponse);
    }

    SECTION("a request without the whole key is ignored")
    {
        CHECK(f.request(APCI_AUTHORIZE_REQUEST_PDU, authorize, lengthOf(sizeof(authorize)) - 1) ==
              SystemBServiceResult::NoResponse);
    }
}

// KNX 03_03_07 3.5.8 Figures 89 and 90: A_Key_Write (03D3h, level, key) stores the key and is answered with the level,
// FFh if the key is not written; System B has the levels 0 to 2 with a key (06 Profiles 4.2 row 12). A request of
// another length or a connectionless one is ignored (03_03_07 v02.01.01 Table 1 p. 10).
TEST_CASE("SystemBServices A_Key_Write", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t keyWrite[] = {TPCI_CONNECTED_APCI_3, 0xD3, 0x02, 0xA1, 0xB2, 0xC3, 0xD4};
    REQUIRE(f.request(APCI_KEY_WRITE_PDU, keyWrite, lengthOf(sizeof(keyWrite))) == SystemBServiceResult::Response);
    const uint8_t expected[] = {0x03, 0xD4, 0x02};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
    CHECK(f.store.accessKey(2) == 0xA1B2C3D4);

    SECTION("the level 3 has no key")
    {
        const uint8_t level3[] = {TPCI_CONNECTED_APCI_3, 0xD3, 0x03, 0xA1, 0xB2, 0xC3, 0xD4};
        REQUIRE(f.request(APCI_KEY_WRITE_PDU, level3, lengthOf(sizeof(level3))) == SystemBServiceResult::Response);
        CHECK(f.response[2] == 0xFF);
    }

    SECTION("a request without the whole key is ignored")
    {
        CHECK(f.request(APCI_KEY_WRITE_PDU, keyWrite, lengthOf(sizeof(keyWrite)) - 1) ==
              SystemBServiceResult::NoResponse);
    }

    SECTION("a connectionless request is ignored and stores nothing")
    {
        const uint8_t individual[] = {TPCI_INDIVIDUAL_APCI_3, 0xD3, 0x01, 0xA1, 0xB2, 0xC3, 0xD4};
        CHECK(f.request(APCI_KEY_WRITE_PDU, individual, lengthOf(sizeof(individual))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.store.accessKey(1) == SystemBStore::KEY_INVALID);
    }
}

// KNX 03_03_07 3.4.4.1 Figures 46 and 47: A_PropertyValue_Read (03D5h, object index, property id, nr_of_elem and
// start index) is answered with the value; a property that is not there with nr_of_elem 0 and the start index
// unchanged. PID_SERIAL_NUMBER (0Bh) of the device object is a PDT_GENERIC_06 (03_05_01 4.3, 06 Profiles A.2.3).
TEST_CASE("SystemBServices A_PropertyValue_Read", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t serial[KNX_SERIAL_NUMBER_LENGTH] = {0x00, 0x4C, 0x11, 0x22, 0x33, 0x44};
    REQUIRE(f.store.write(START + SERIAL_NUMBER_OFFSET, serial, sizeof(serial)));

    const uint8_t read[] = {0x03, 0xD5, 0x00, 0x0B, 0x10, 0x01};
    REQUIRE(f.request(APCI_PROPERTY_VALUE_READ_PDU, read, lengthOf(sizeof(read))) == SystemBServiceResult::Response);
    const uint8_t expected[] = {0x03, 0xD6, 0x00, 0x0B, 0x10, 0x01, 0x00, 0x4C, 0x11, 0x22, 0x33, 0x44};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    // KNX 03_03_07 v02.01.01 3.4.4.1 (p. 63, 64): nr_of_elem 0 in the response means a problem and has no data; the
    // start index 0 with nr_of_elem 0 asks for no element, so the response carries none
    SECTION("the start index 0 with nr_of_elem 0 is answered without data")
    {
        const uint8_t noElement[] = {0x03, 0xD5, 0x00, 0x0B, 0x00, 0x00};
        REQUIRE(f.request(APCI_PROPERTY_VALUE_READ_PDU, noElement, lengthOf(sizeof(noElement))) ==
                SystemBServiceResult::Response);
        const uint8_t noData[] = {0x03, 0xD6, 0x00, 0x0B, 0x00, 0x00};
        REQUIRE(f.responseLength == lengthOf(sizeof(noData)));
        CHECK(memcmp(f.response, noData, sizeof(noData)) == 0);
    }

    SECTION("a property that is not there")
    {
        const uint8_t missing[] = {0x03, 0xD5, 0x00, 0xF0, 0x10, 0x01};
        REQUIRE(f.request(APCI_PROPERTY_VALUE_READ_PDU, missing, lengthOf(sizeof(missing))) ==
                SystemBServiceResult::Response);
        const uint8_t negative[] = {0x03, 0xD6, 0x00, 0xF0, 0x00, 0x01};
        REQUIRE(f.responseLength == lengthOf(sizeof(negative)));
        CHECK(memcmp(f.response, negative, sizeof(negative)) == 0);
    }

    SECTION("a request without the start index is ignored")
    {
        CHECK(f.request(APCI_PROPERTY_VALUE_READ_PDU, read, lengthOf(sizeof(read)) - 1) ==
              SystemBServiceResult::NoResponse);
    }
}

// KNX 03_03_07 3.4.4.2 Figure 48: A_PropertyValue_Write (03D7h, as the read, then the value) is answered with the value
// read back. PID_PROGMODE (36h, 03_05_01 4.3.5) is the programming mode in bit 0; PID_SERIAL_NUMBER is read only
// (06 Profiles A.2.3, 3/x), the write is answered with nr_of_elem 0.
TEST_CASE("SystemBServices A_PropertyValue_Write", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t write[] = {0x03, 0xD7, 0x00, 0x36, 0x10, 0x01, 0x01};
    REQUIRE(f.request(APCI_PROPERTY_VALUE_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::Response);
    const uint8_t expected[] = {0x03, 0xD6, 0x00, 0x36, 0x10, 0x01, 0x01};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
    CHECK(f.host.programming);

    const uint8_t readOnly[] = {0x03, 0xD7, 0x00, 0x0B, 0x10, 0x01, 0, 0, 0, 0, 0, 0};
    REQUIRE(f.request(APCI_PROPERTY_VALUE_WRITE_PDU, readOnly, lengthOf(sizeof(readOnly))) ==
            SystemBServiceResult::Response);
    const uint8_t negative[] = {0x03, 0xD6, 0x00, 0x0B, 0x00, 0x01};
    REQUIRE(f.responseLength == lengthOf(sizeof(negative)));
    CHECK(memcmp(f.response, negative, sizeof(negative)) == 0);
}

// KNX 03_03_07 3.4.3.1 Figures 29 and 43: A_PropertyDescription_Read (03D8h, object index, property id, property
// index) is answered with the type (write enable in bit 7), max_nr_of_elem and the access levels (3.4.3.1); a
// property that is not there with the type 0 and max_nr_of_elem 0. PID_PROGMODE is a writable PDT_BITSET8 (33h) with
// one element, access 3/3 (06 Profiles A.2.3). A request by the property id is answered with the correct
// property_index (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56): PID_PROGMODE is the property 15 of the device object
// (DEVICE_OBJECT_PROPS in sblib/eib/systemb/properties.h), a request by this index finds the same property.
TEST_CASE("SystemBServices A_PropertyDescription_Read", "[systemb][services]")
{
    ServicesFixture f;
    constexpr uint8_t PROGMODE_INDEX = 15;
    const uint8_t read[] = {0x03, 0xD8, 0x00, 0x36, 0x00};
    REQUIRE(f.request(APCI_PROPERTY_DESCRIPTION_READ_PDU, read, lengthOf(sizeof(read))) ==
            SystemBServiceResult::Response);
    const uint8_t expected[] = {0x03, 0xD9, 0x00, 0x36, PROGMODE_INDEX, 0xB3, 0x00, 0x01, 0x33};
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    const uint8_t readByIndex[] = {0x03, 0xD8, 0x00, 0x00, PROGMODE_INDEX};
    REQUIRE(f.request(APCI_PROPERTY_DESCRIPTION_READ_PDU, readByIndex, lengthOf(sizeof(readByIndex))) ==
            SystemBServiceResult::Response);
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);

    SECTION("a property that is not there")
    {
        const uint8_t missing[] = {0x03, 0xD8, 0x00, 0xF0, 0x00};
        REQUIRE(f.request(APCI_PROPERTY_DESCRIPTION_READ_PDU, missing, lengthOf(sizeof(missing))) ==
                SystemBServiceResult::Response);
        const uint8_t negative[] = {0x03, 0xD9, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00};
        CHECK(memcmp(f.response, negative, sizeof(negative)) == 0);
    }

    SECTION("a request without the property index is ignored")
    {
        CHECK(f.request(APCI_PROPERTY_DESCRIPTION_READ_PDU, read, lengthOf(sizeof(read)) - 1) ==
              SystemBServiceResult::NoResponse);
    }
}

// Services that are not in the core go back to the caller, e.g. A_ADC_Read (0180h, KNX 03_03_07 3.5.2)
TEST_CASE("SystemBServices leaves other services to the caller", "[systemb][services]")
{
    ServicesFixture f;
    const uint8_t adcRead[] = {0x01, 0x81, 0x08};
    CHECK(f.request(APCI_ADC_READ_PDU, adcRead, lengthOf(sizeof(adcRead))) == SystemBServiceResult::NotHandled);
}
