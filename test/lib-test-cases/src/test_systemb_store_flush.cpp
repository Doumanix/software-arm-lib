/*
 * Tests for the flush of SystemBStore with a persist that also sees the writes outside of the store: a change is
 * saved once, whether the store or the memory itself wrote it.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/systemb/layout.h>
#include <sblib/eib/systemb/persist.h>
#include <sblib/eib/systemb/store.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <iap_emu.h>
#include <cstdint>
#include <cstring>
#include <catch.hpp>

namespace
{
    // A layout of the test, the store takes any layout (layout.h): 256 octets from 1000h, the head in front of the
    // allocation range 1080h..10FFh, the fields as in test_systemb_store.cpp.
    constexpr uint32_t START = 0x1000;
    constexpr uint32_t SIZE = 0x100;
    constexpr uint32_t ALLOCATION_START = 0x1080;
    constexpr uint32_t ALLOCATION_END = 0x1100;
    constexpr uint32_t DIRECT_OFFSET = ALLOCATION_START - START + 1; //!< an octet the memory writes without the store

    constexpr SystemBLayout LAYOUT = {START,
                                      SIZE,
                                      ALLOCATION_START,
                                      ALLOCATION_END,
                                      0x00,
                                      6,
                                      {0x08, 0x0A, 0x0C, 0x0E, 0x10},
                                      0x20,
                                      {1, 1, 1, 3, 1},
                                      0x58,
                                      0x6C,
                                      0x74,
                                      3};

    /**
     * Persist of the test over a memory with its own modified flag, like a user EEPROM: the writes of the store and
     * the direct writes (writeDirect()) mark it, save() unmarks it. Counts the saves.
     */
    class MemoryPersist final : public SystemBPersist
    {
    public:
        bool load(uint8_t* /* mirror */, const uint32_t /* size */) override { return true; }

        bool write(uint8_t* mirror, const uint32_t offset, const uint8_t* src, const uint32_t count) override
        {
            memcpy(mirror + offset, src, count);
            memoryModified = true;
            return true;
        }

        bool save(const uint8_t* /* mirror */, const uint32_t /* size */) override
        {
            saves++;
            memoryModified = false;
            return true;
        }

        [[nodiscard]] bool modified(const bool /* storeChanged */) const override { return memoryModified; }

        /// A write of the memory without the store
        void writeDirect(uint8_t* mirror, const uint32_t offset, const uint8_t value)
        {
            mirror[offset] = value;
            memoryModified = true;
        }

        bool memoryModified = false;
        int saves = 0;
    };
} // namespace

TEST_CASE("SystemBStore saves a write of the store and a direct write of the memory once", "[systemb][store]")
{
    constexpr uint8_t VALUE = 0x42;
    uint8_t mirror[SIZE] = {};
    MemoryPersist persist;
    SystemBStore store{LAYOUT, mirror, &persist};

    SECTION("a write of the store, then a direct one")
    {
        REQUIRE(store.write(ALLOCATION_START, &VALUE, 1));
        persist.writeDirect(mirror, DIRECT_OFFSET, VALUE);
    }

    SECTION("a direct write alone")
    {
        persist.writeDirect(mirror, DIRECT_OFFSET, VALUE);
    }

    CHECK(store.modified());
    CHECK(store.flush());
    CHECK_FALSE(store.modified());
    CHECK(store.flush());
    CHECK(persist.saves == 1);
}

// The user EEPROM of SYSTEM B is the memory of its store: a write of the store and a write of the Memory API of the
// user EEPROM are saved by one flush, through the store or through the user EEPROM.
TEST_CASE("The store of SYSTEM B and the user EEPROM share one modified flag", "[eeprom-store][systemb]")
{
    constexpr uint8_t VALUE = 0x5A;
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    SystemBStore& store = eeprom.store();
    REQUIRE_FALSE(store.modified());

    SECTION("a direct write is seen by the store")
    {
        eeprom.setUInt8(UserEepromSYSTEMB::ALLOCATION_START, VALUE);
        CHECK(store.modified());
        REQUIRE(store.flush());
        CHECK_FALSE(eeprom.isModified());
    }

    SECTION("a write of the store and a direct write are flushed once by the user EEPROM")
    {
        REQUIRE(store.write(UserEepromSYSTEMB::ALLOCATION_START, &VALUE, 1));
        eeprom.setUInt8(UserEepromSYSTEMB::ALLOCATION_START + 1, VALUE);
        REQUIRE(eeprom.writeUserEeprom());
        CHECK_FALSE(store.modified());
    }

    CHECK(store.flush()); // nothing left to save
    CHECK_FALSE(eeprom.isModified());
    delete[] eeprom.mirror();

    UserEepromSYSTEMB restarted; // reads the flash copy
    CHECK(restarted.getUInt8(UserEepromSYSTEMB::ALLOCATION_START) == VALUE);
    delete[] restarted.mirror();
}
