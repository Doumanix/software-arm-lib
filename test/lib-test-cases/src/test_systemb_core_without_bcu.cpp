/*
 * The System B core without the BCU: a host target of its own links only the sources of the core
 * (sblib/src/eib/systemb/systemb_*.cpp) and the lib basics they need, no bus, BCU, properties or user EEPROM classes
 * (see CMakeLists.txt, systemb-core-test_x64). One run through the public interface of the core with a host and a
 * persist of the test. The requests and responses are APDUs from the TPCI octet on (KNX 03_03_07 v02.01.01, the
 * figures are named at each step); the lengths count the octets behind the TPCI octet.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>
#include <sblib/eib/systemb/store.h>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    constexpr uint8_t RAM_VALUES = 3; //!< values of SystemBRamValue

    /// TPCI of T_Data_Connected with the sequence number 0 in bit 7..2 of the first octet (KNX 03_03_04 Table 1),
    /// A_UserMemory is a connection-oriented service (03_03_07 Table 1)
    constexpr uint8_t TPCI_DATA_CONNECTED = 0x40;

    /**
     * Host of the test like a device whose memory is the store: A_Memory_Read and A_Memory_Write reach the octets of
     * the store, the load states are kept in the store; counts the restarts
     */
    class StoreHost final : public SystemBHost
    {
    public:
        explicit StoreHost(SystemBStore& store) :
            store(store)
        {}

        uint8_t loadState(const uint8_t objectIdx) const override { return store.loadState(objectIdx); }

        uint8_t storeLoadState(const uint8_t objectIdx, const uint8_t state) override
        {
            REQUIRE(store.setLoadState(objectIdx, state));
            return state;
        }

        bool applicationLoaded() const override { return false; }

        void userMemoryWriteFailed() const override {}

        bool programmingMode() override { return false; }

        bool setProgrammingMode(const bool /* newMode */) override { return false; }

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
            return store.read(address, dst, count);
        }

        bool writeMemory(const uint32_t address, const uint8_t* src, const uint32_t count) override
        {
            return store.write(address, src, count);
        }

        SystemBStore& store;
        uint8_t ram[RAM_VALUES] = {};
        int restarts = 0;
        RestartType restartType = RestartType::None;
    };

    /** The core with the objects 0 to 5 and the services on a store with a persist of the test */
    struct Core
    {
        uint8_t mirror[SIZE] = {};
        MirrorPersist persist;
        SystemBStore store{LAYOUT, mirror, &persist};
        StoreHost host{store};
        SystemBProperties properties{store, host, VALUE_OFFSETS};
        PropertyObjectList list{properties.objects(), SystemBProperties::OBJECT_COUNT};
        SystemBServices services{store, properties, list, host, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /** Sends the request @p apdu of @p size octets and checks the response against @p expected */
        template<size_t SIZE_REQUEST, size_t SIZE_EXPECTED>
        void exchange(const ApciCommand apciCmd, const uint8_t (&apdu)[SIZE_REQUEST],
                      const uint8_t (&expected)[SIZE_EXPECTED])
        {
            REQUIRE(services.processApci(apciCmd, apdu, lengthOf(SIZE_REQUEST), response, responseLength) ==
                    SystemBServiceResult::Response);
            REQUIRE(responseLength == lengthOf(SIZE_EXPECTED));
            CHECK(memcmp(response, expected, SIZE_EXPECTED) == 0);
        }
    };
} // namespace

TEST_CASE("System B core without the BCU: properties, load procedure, memory and restart", "[systemb][core]")
{
    Core core;

    // A_PropertyValue_Write and _Read (3.4.4.2 Figure 48, 3.4.4.1 Figures 46 and 47) at the device object 0:
    // PID_SERVICE_CONTROL (08h, PDT_UNSIGNED_INT, KNX 03_07_03), writable 3/3 (06 Profiles A.2.3); the write is
    // answered with the value read back
    const uint8_t writeServiceControl[] = {0x03, 0xD7, 0x00, 0x08, 0x10, 0x01, 0x12, 0x34};
    const uint8_t serviceControl[] = {0x03, 0xD6, 0x00, 0x08, 0x10, 0x01, 0x12, 0x34};
    core.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, writeServiceControl, serviceControl);
    const uint8_t readServiceControl[] = {0x03, 0xD5, 0x00, 0x08, 0x10, 0x01};
    core.exchange(APCI_PROPERTY_VALUE_READ_PDU, readServiceControl, serviceControl);

    // Load procedure of the address table (object 1) with PID_LOAD_STATE_CONTROL (05h,
    // DMP_LoadStateMachineWrite_RCo_IO, KNX 03_05_02 3.28.3): Start Loading takes Unloaded to Loading, the Additional
    // Load Control of the segment type 0Bh (data relative allocation of 0010h octets, 03_05_03 3.5.1.2) stays in
    // Loading, Load Completed takes it to Loaded (03_05_01 4.23.2.3 Tables 92 to 94); each write is answered with the
    // load state
    const uint8_t startLoading[] = {0x03, 0xD7, 0x01, 0x05, 0x10, 0x01, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t loading[] = {0x03, 0xD6, 0x01, 0x05, 0x10, 0x01, 0x02};
    core.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, startLoading, loading);
    const uint8_t allocate[] = {0x03, 0xD7, 0x01, 0x05, 0x10, 0x01, 0x03, 0x0B, 0x00, 0x00, 0x00, 0x10, 0, 0, 0, 0};
    core.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, allocate, loading);
    const uint8_t loadCompleted[] = {0x03, 0xD7, 0x01, 0x05, 0x10, 0x01, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t loaded[] = {0x03, 0xD6, 0x01, 0x05, 0x10, 0x01, 0x01};
    core.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, loadCompleted, loaded);
    const uint8_t readLoadState[] = {0x03, 0xD5, 0x01, 0x05, 0x10, 0x01};
    core.exchange(APCI_PROPERTY_VALUE_READ_PDU, readLoadState, loaded);

    // the segment starts at the first address of the allocation range, 1200h: PID_TABLE_REFERENCE (07h,
    // PDT_UNSIGNED_LONG, 03_05_01 4.16.8.2.2)
    const uint8_t readTableReference[] = {0x03, 0xD5, 0x01, 0x07, 0x10, 0x01};
    const uint8_t tableReference[] = {0x03, 0xD6, 0x01, 0x07, 0x10, 0x01, 0x00, 0x00, 0x12, 0x00};
    core.exchange(APCI_PROPERTY_VALUE_READ_PDU, readTableReference, tableReference);

    // A_Memory_Write (3.5.4 Figure 76) of 2 octets into the segment, with the verify mode of PID_DEVICE_CONTROL
    // (03_05_01 4.2.14) answered by an A_Memory_Response with the octets read back (3.5.3 Figure 75); A_Memory_Read
    // (3.5.3 Figure 74) reads them again
    core.host.setRamValue(SystemBRamValue::DeviceControl, DEVICE_CONTROL_VERIFY);
    const uint8_t memoryWrite[] = {0x02, 0x82, 0x12, 0x00, 0xA5, 0x5A};
    const uint8_t memoryResponse[] = {0x02, 0x42, 0x12, 0x00, 0xA5, 0x5A};
    core.exchange(APCI_MEMORY_WRITE_PDU, memoryWrite, memoryResponse);
    const uint8_t memoryRead[] = {0x02, 0x02, 0x12, 0x00};
    core.exchange(APCI_MEMORY_READ_PDU, memoryRead, memoryResponse);

    // A_UserMemory_Read (3.5.6.2 Figures 79 and 80) on T_Data_Connected: the allocation range is the user memory, the
    // response holds the address extension 0 and the number 2, the address and the octets; the transport layer sets
    // its TPCI
    const uint8_t userMemoryRead[] = {TPCI_DATA_CONNECTED | 0x02, 0xC0, 0x02, 0x12, 0x00};
    const uint8_t userMemoryResponse[] = {0x02, 0xC1, 0x02, 0x12, 0x00, 0xA5, 0x5A};
    core.exchange(APCI_USER_MEMORY_READ_PDU, userMemoryRead, userMemoryResponse);

    // A_Restart basic restart (3.4.2.2 Figure 39) has no response, the host restarts the device
    const uint8_t restart[] = {0x03, 0x80};
    CHECK(core.services.processApci(APCI_BASIC_RESTART_PDU, restart, lengthOf(sizeof(restart)), core.response,
                                    core.responseLength) == SystemBServiceResult::NoResponse);
    CHECK(core.host.restarts == 1);
    CHECK(core.host.restartType == RestartType::Basic);
}
