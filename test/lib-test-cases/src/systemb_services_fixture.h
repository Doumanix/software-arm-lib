/*
 * Fixture of the tests of the System B core (SystemBProperties, SystemBServices): a store on a RAM mirror, the
 * interface objects 0 to 5 in a list and a fake host, with the services and a response buffer for the tests of the
 * services. The requests and responses of the services are APDUs from the TPCI octet on; the lengths count the octets
 * behind the TPCI octet.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_FIXTURE_H_
#define TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_FIXTURE_H_

#include "systemb_test_constants.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/layout.h>
#include <sblib/eib/systemb/persist.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>
#include <sblib/eib/systemb/store.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace systemBServicesFixture
{
    // A layout of the test, the store takes any layout (layout.h): 1 KiB from 1000h, the load states of the objects 0
    // to 5 from 00h, the head in front of the allocation range 1200h..12FFh. The MCB field holds 1, 1, 1, 3 and 1
    // elements of 8 octets (KNX 03_05_01 Table 12) from 20h to 58h, the 5 segment sizes of 4 octets end at 6Ch, the 5
    // error codes at 71h, the 3 keys of 4 octets (03_03_07 3.5.8) from 74h at 80h. The values of the device object and
    // of the application programs follow from 80h on, each with the size of its property type (03_07_03 4). The
    // allocation range ends below the end of the store, so a test sees its upper bound apart from the one of the
    // store; withAllocationEnd() gives a layout with another end.
    constexpr uint32_t START = 0x1000;
    constexpr uint32_t SIZE = 0x400;
    constexpr uint32_t ALLOCATION_START = 0x1200;
    constexpr uint32_t ALLOCATION_END = 0x1300;
    constexpr uint32_t LOAD_STATE_OFFSET = 0x00;
    constexpr uint32_t TABLE_ADDR_OFFSET_0 = 0x08;
    constexpr uint32_t MCB_FIELD_OFFSET = 0x20;
    constexpr uint32_t ERROR_CODE_OFFSET = 0x6C;
    constexpr uint8_t KEY_LEVELS = 3;
    constexpr uint32_t MANUFACTURER_ID_OFFSET = 0x80; //!< PID_MANUFACTURER_ID, 2 octets, the high one first
    constexpr uint32_t PORT_CONFIGURATION_OFFSET = 0x82;
    constexpr uint32_t SERIAL_NUMBER_OFFSET = 0x88;
    constexpr uint32_t HARDWARE_TYPE_OFFSET = 0x8E;
    constexpr uint32_t PROGRAM1_VERSION_OFFSET = 0xA0;

    constexpr SystemBLayout LAYOUT = {START,
                                      SIZE,
                                      ALLOCATION_START,
                                      ALLOCATION_END,
                                      LOAD_STATE_OFFSET,
                                      SystemBProperties::OBJECT_COUNT,
                                      {TABLE_ADDR_OFFSET_0, 0x0A, 0x0C, 0x0E, 0x10},
                                      MCB_FIELD_OFFSET,
                                      {1, 1, 1, 3, 1},
                                      0x58,
                                      ERROR_CODE_OFFSET,
                                      0x74,
                                      KEY_LEVELS};

    /// LAYOUT with the allocation range up to @p allocationEnd (behind the last octet)
    constexpr SystemBLayout withAllocationEnd(const uint32_t allocationEnd)
    {
        SystemBLayout layout = LAYOUT;
        layout.allocationEnd = allocationEnd;
        return layout;
    }

    // in the order of SystemBValue
    constexpr SystemBValueOffsets VALUE_OFFSETS = {{MANUFACTURER_ID_OFFSET, PORT_CONFIGURATION_OFFSET, 0x83, 0x84, 0x86,
                                                    SERIAL_NUMBER_OFFSET, HARDWARE_TYPE_OFFSET, 0x94,
                                                    PROGRAM1_VERSION_OFFSET, 0xA5, 0xA8, 0xAD}};

    // interface objects of System B (KNX 03_05_03 3.9.3.3)
    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t ADDRESS_TABLE = 1;
    constexpr uint8_t ASSOCIATION_TABLE = 2;
    constexpr uint8_t GROUP_OBJECT_TABLE = 3;
    constexpr uint8_t APPLICATION_PROGRAM_1 = 4;
    constexpr uint8_t APPLICATION_PROGRAM_2 = 5;

    constexpr uint32_t TABLE_LENGTH_SIZE = 2; //!< length field of the association table (03_05_01 4.17.5.2.5)
    constexpr uint32_t ASSOCIATION_SIZE = 4;  //!< an entry of the association table (03_05_01 4.17.5.2.5 Table 82)

    constexpr uint16_t MASK_VERSION = 0x07B0; //!< System B (KNX 03_05_01 4.1, 06 Profiles 4.2)
    constexpr uint8_t RAM_VALUE_COUNT = 3;    //!< values of SystemBRamValue

    // the memory of the fake host outside of the store, from 0100h
    constexpr uint16_t HOST_MEMORY_START = 0x0100;
    constexpr uint16_t HOST_MEMORY_SIZE = 0x20;

    // APDU buffer: the TPCI octet and SBLIB_MAX_APDU_LENGTH octets behind it
    constexpr uint8_t APDU_SIZE = 1 + SBLIB_MAX_APDU_LENGTH;

    constexpr uint8_t DEVICE_CONTROL_VERIFY = 0x04; //!< PID_DEVICE_CONTROL bit 2, verify mode (KNX 03_05_01 4.2.14)

    // the filter table of the fake host: the Filter Table Realisation Type 2 from 0200h to 21FFh (KNX 03_05_01 5.2.1.2)
    constexpr uint16_t FILTER_TABLE_START = 0x0200;
    constexpr uint16_t FILTER_TABLE_LAST = 0x21FF;
    constexpr uint16_t FILTER_TABLE_SIZE = FILTER_TABLE_LAST - FILTER_TABLE_START + 1;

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
     * HOST_MEMORY_START, the volatile values, the association table, the address and the manufacturer specific
     * information; counts the effects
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

        bool applicationLoaded() const override { return store.loadState(APPLICATION_PROGRAM_1) == LOAD_STATE_LOADED; }

        void userMemoryWriteFailed() const override { writeFailures++; }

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

        bool readTable(const uint8_t objectIdx, const uint32_t offset, uint8_t* buffer, const uint32_t length) override
        {
            if ((objectIdx != ASSOCIATION_TABLE) || (offset + length > sizeof(associationTable)))
            {
                return false;
            }
            memcpy(buffer, associationTable + offset, length);
            return true;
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

        void setMaxRetry(const uint8_t busy, const uint8_t nak) override
        {
            maxRetryUpdates++;
            maxRetryBusy = busy;
            maxRetryNak = nak;
        }

        uint16_t manufacturerSpecificInfo() const override { return specificInfo; }

        bool linkIdle() override { return idle; }

#ifdef SBLIB_SYSTEMB_WRITE_GUARD
        bool writeAllowed() override
        {
            writeQuestions++;
            return writesAllowed;
        }
#endif
#ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
        bool readFilterTable(const uint32_t offset, uint8_t* dst, const uint32_t count) override
        {
            if (offset + count > sizeof(filterTable))
            {
                return false;
            }
            memcpy(dst, filterTable + offset, count);
            return true;
        }

        bool writeFilterTable(const uint32_t offset, const uint8_t* src, const uint32_t count) override
        {
            filterTableWrites++;
            if (rejectWrites || (offset + count > sizeof(filterTable)))
            {
                return false;
            }
            memcpy(filterTable + offset, src, count);
            return true;
        }

        void resetToDefault(const uint8_t eraseCode) override
        {
            hostResets++;
            resetEraseCode = eraseCode;
            addressAtReset = ownAddress;
            applicationStateAtReset = store.loadState(APPLICATION_PROGRAM_1);
        }
#endif

        SystemBStore& store;
        uint8_t memory[HOST_MEMORY_SIZE] = {};
        uint16_t specificInfo = 0;
        uint8_t ram[RAM_VALUE_COUNT] = {};
        bool programming = false;
        bool rejectWrites = false;
        int storedLoadStates = 0;
        mutable int writeFailures = 0;
        int restarts = 0;
        RestartType restartType = RestartType::None;
        uint16_t ownAddress = 0;
        int maxRetryUpdates = 0;
        uint8_t maxRetryBusy = 0;
        uint8_t maxRetryNak = 0;
        int writeQuestions = 0;    //!< calls of writeAllowed()
        bool writesAllowed = true; //!< the answer of writeAllowed()
        bool idle = true;          //!< the answer of linkIdle()

        // the coupler services
        int filterTableWrites = 0;   //!< calls of writeFilterTable()
        int hostResets = 0;          //!< calls of resetToDefault()
        uint8_t resetEraseCode = 0;  //!< the Erase Code of the last call of resetToDefault()
        uint16_t addressAtReset = 0; //!< the individual address at that call
        /// the load state of the application program 1 at that call
        uint8_t applicationStateAtReset = LOAD_STATE_LOADED;
        /// the filter table, the octet 0 has the address 0200h
        uint8_t filterTable[FILTER_TABLE_SIZE] = {};
        /// the association table of the test: 2 entries (length big endian, then TSAP and ASAP, 03_05_01 Table 82)
        uint8_t associationTable[TABLE_LENGTH_SIZE + 2 * ASSOCIATION_SIZE] = {0x00, 0x02, 0x00, 0x01, 0x00, 0x00,
                                                                              0x00, 0x02, 0x00, 0x01};

    private:
        static bool inMemory(const uint32_t address, const uint32_t count)
        {
            return (address >= HOST_MEMORY_START) && (address + count <= HOST_MEMORY_START + HOST_MEMORY_SIZE);
        }
    };

    /** The objects 0 to 5 of the core in a list, on a store with @p layout (LAYOUT by default) */
    struct CoreFixture
    {
        explicit CoreFixture(const SystemBLayout& layout = LAYOUT) :
            store(layout, mirror, &persist)
        {}

        uint8_t mirror[SIZE] = {};
        MirrorPersist persist;
        SystemBStore store;
        FakeHost host{store};
        SystemBProperties properties{store, host, VALUE_OFFSETS};
        PropertyObjectList list{properties.objects(), SystemBProperties::OBJECT_COUNT};
    };

    /** The core with the objects 0 to 5, the services and a response buffer */
    struct ServicesFixture : CoreFixture
    {
        SystemBServices services{store, list, host, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// A request of @p apduLength octets behind the TPCI octet
        SystemBServiceResult request(const ApciCommand apciCmd, const uint8_t* apdu, const uint8_t apduLength)
        {
            return services.processApci(apciCmd, apdu, apduLength, response, responseLength);
        }

        /// Sets the verify mode (PID_DEVICE_CONTROL bit 2), a memory write is answered with the data read back
        void setVerifyMode() { host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = DEVICE_CONTROL_VERIFY; }
    };

    // a KNXnet/IP router: the mask 091Ah (KNX 03_05_01 4.1) with the router object (object type 6, 4.5) as the object
    // 8 behind two objects without a handler, as a user appends own objects to the objects of the core
    constexpr uint16_t ROUTER_MASK_VERSION = 0x091A;
    constexpr uint8_t ROUTER_OBJECT = 8;
    constexpr uint8_t ROUTER_OBJECT_COUNT = ROUTER_OBJECT + 1;

    /** Handler of the router object of the test: it has PID_OBJECT_TYPE only, which the list serves itself */
    class ObjectTypeOnly final : public PropertyHandler
    {
    public:
        bool read(uint8_t /* objectIdx */, const PropertyEntry& /* property */, uint8_t /* count */,
                  uint16_t /* start */, PropertyResponse& /* response */) override
        {
            return false;
        }

        bool write(uint8_t /* objectIdx */, const PropertyEntry& /* property */, uint8_t /* count */,
                   uint16_t /* start */, const uint8_t* /* data */, int /* dataLength */,
                   PropertyResponse& /* response */) override
        {
            return false;
        }
    };

    /// PID_OBJECT_TYPE of the router object, read only (KNX 03_05_01 4.5.2)
    constexpr PropertyEntry ROUTER_PROPERTIES[] = {{PID_OBJECT_TYPE, PDT_UNSIGNED_INT, ACCESS_RO, 0, 0}};

    /** The objects 0 to 5 of the core, two objects without a handler and the router object in a list */
    struct RouterObjects
    {
        explicit RouterObjects(const SystemBProperties& properties)
        {
            std::copy_n(properties.objects(), SystemBProperties::OBJECT_COUNT, objects);
            objects[ROUTER_OBJECT] = {InterfaceObjectType::Router, ROUTER_PROPERTIES, 1, &handler};
        }

        ObjectTypeOnly handler;
        PropertyObject objects[ROUTER_OBJECT_COUNT] = {};
        PropertyObjectList list{objects, ROUTER_OBJECT_COUNT};
    };

    /** The core with the router object in the list, the services and a response buffer */
    struct RouterServicesFixture : CoreFixture
    {
        RouterObjects router{properties};
        SystemBServices services{store, router.list, host, ROUTER_MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// A broadcast request of @p apduLength octets behind the TPCI octet
        SystemBServiceResult broadcast(const ApciCommand apciCmd, const uint8_t* apdu, const uint8_t apduLength)
        {
            return services.processBroadcast(apciCmd, apdu, apduLength, response, responseLength);
        }
    };

    /// @return the octets behind the TPCI octet of an APDU of @p size octets
    constexpr uint8_t lengthOf(const size_t size)
    {
        return static_cast<uint8_t>(size - 1);
    }
} // namespace systemBServicesFixture

#endif /* TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_FIXTURE_H_ */
