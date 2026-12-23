/*
 * Fixture of the tests of SystemBServices, the application layer services of the System B core: a store on a RAM
 * mirror, the interface objects 0 to 5 and a fake host, as in test_systemb_services.cpp. The requests and responses
 * are APDUs from the TPCI octet on; the lengths count the octets behind the TPCI octet.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_FIXTURE_H_
#define TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_FIXTURE_H_

#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/host.h>
#include <sblib/eib/systemb/layout.h>
#include <sblib/eib/systemb/persist.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>
#include <sblib/eib/systemb/store.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace systemBServicesFixture
{
    // A layout of the test like in test_systemb_properties.cpp: 1 KiB from 1000h, the load states of the objects 0 to 5
    // from 00h, 3 keys of 4 octets from 74h, the values from 80h on. The allocation range 1200h..12FFh ends below the
    // end of the store, so a test sees its upper bound apart from the one of the store.
    constexpr uint32_t START = 0x1000;
    constexpr uint32_t SIZE = 0x400;
    constexpr uint32_t ALLOCATION_START = 0x1200;
    constexpr uint32_t ALLOCATION_END = 0x1300;
    constexpr uint32_t LOAD_STATE_OFFSET = 0x00;
    constexpr uint8_t KEY_LEVELS = 3;
    constexpr uint32_t SERIAL_NUMBER_OFFSET = 0x88;
    constexpr uint32_t MANUFACTURER_ID_OFFSET = 0x80; //!< PID_MANUFACTURER_ID, 2 octets, the high one first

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
            {MANUFACTURER_ID_OFFSET, 0x82, 0x83, 0x84, 0x86, SERIAL_NUMBER_OFFSET, 0x8E, 0x94, 0xA0, 0xA5, 0xA8, 0xAD}};

    constexpr uint16_t MASK_VERSION = 0x07B0; //!< System B (KNX 03_05_01 4.1, 06 Profiles 4.2)
    constexpr uint8_t RAM_VALUE_COUNT = 3;    //!< values of SystemBRamValue

    // the memory of the fake host outside of the store, from 0100h
    constexpr uint16_t HOST_MEMORY_START = 0x0100;
    constexpr uint16_t HOST_MEMORY_SIZE = 0x20;

    // APDU buffer: the TPCI octet and SBLIB_MAX_APDU_LENGTH octets behind it
    constexpr uint8_t APDU_SIZE = 1 + SBLIB_MAX_APDU_LENGTH;

    constexpr uint8_t DEVICE_CONTROL_VERIFY = 0x04; //!< PID_DEVICE_CONTROL bit 2, verify mode (KNX 03_05_01 4.2.14)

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
     * HOST_MEMORY_START, the volatile values and the manufacturer specific information; counts the restarts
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
            REQUIRE(store.setLoadState(objectIdx, state));
            return state;
        }

        bool applicationLoaded() const override { return false; }

        void userMemoryWriteFailed() const override {}

        bool programmingMode() override { return false; }

        bool setProgrammingMode(const bool /* newMode */) override { return false; }

        void requestRestart(const RestartType /* type */) override { restarts++; }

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
            if (!inMemory(address, count))
            {
                return false;
            }
            memcpy(memory + (address - HOST_MEMORY_START), src, count);
            return true;
        }

        uint16_t manufacturerSpecificInfo() const override { return specificInfo; }

        SystemBStore& store;
        uint8_t memory[HOST_MEMORY_SIZE] = {};
        uint16_t specificInfo = 0;
        uint8_t ram[RAM_VALUE_COUNT] = {};
        int restarts = 0;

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
        SystemBServices services{store, properties, list, host, MASK_VERSION};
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

    /// @return the octets behind the TPCI octet of an APDU of @p size octets
    constexpr uint8_t lengthOf(const size_t size)
    {
        return static_cast<uint8_t>(size - 1);
    }
} // namespace systemBServicesFixture

#endif /* TEST_LIB_TEST_CASES_SYSTEMB_SERVICES_FIXTURE_H_ */
