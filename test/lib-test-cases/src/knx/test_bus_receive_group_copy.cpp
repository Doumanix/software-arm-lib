/*
 * Group telegram reception in the bus interrupt with the RAM copy of the group addresses (AddrTablesBCU2)
 *
 * With a user EEPROM backend that can't be read in an interrupt (SPI EEPROM, store) the bus interrupt looks up the
 * group addresses in a copy in RAM. Whether the table has length 0 and accepts all group addresses comes from the
 * copy too, so a group telegram makes no access to the backend.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <sblib/eib/addr_tablesBCU2.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

namespace
{
    constexpr uint16_t UNKNOWN_GROUP_ADDRESS = 0x0803;
    constexpr uint16_t BROADCAST = 0x0000;
    constexpr uint16_t OUTSIDE_USER_MEMORY = 0xF000; //!< neither in the user EEPROM nor in the user RAM

    /** Address table with the count @p count, the own address and the two group addresses of the fixture */
    Data addressTable(const uint8_t count)
    {
        Data table = F::addressTableBytes();
        table[0] = count;
        return table;
    }

    /** Loads the address table @p table at @p address over the load state machine, like F::downloadTables */
    void loadAddressTable(F& f, const Data& table, const uint16_t address = F::ADDR_TABLE)
    {
        f.loadControlMem(OT_ADDR_TABLE, LC_START_LOADING);
        f.allocTaskSegmentMem(OT_ADDR_TABLE, address);
        f.memoryWriteChunked(address, table);
        f.loadControlMem(OT_ADDR_TABLE, LC_LOAD_COMPLETED);
        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
        REQUIRE(f.bcu->userEeprom->addrTabAddr() == address);
    }

    /** Download of the three tables, written to the backend, ready to receive group telegrams */
    void downloadAndFlush(F& f)
    {
        f.downloadTables();
        flush(f);
        REQUIRE(f.bcu->applicationRunning());
        f.bcu->layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    }

    /** @return true if the backend of the boot has the RAM copy of the group addresses */
    bool copyExpected()
    {
        return F::spiBackend() || F::storeBackend();
    }

    /** @return true if the bcu uses the RAM copy of the group addresses */
    bool copyActive(const F& f)
    {
        return static_cast<AddrTablesBCU2*>(f.bcu->addrTables)->groupAddresses != nullptr;
    }

    /**
     * @brief Lets the bus interrupt receive a group value write to @p destination.
     * @return true if the bus takes the telegram for the upper layers.
     */
    bool receive(const F& f, const uint16_t destination)
    {
        uint8_t frame[] = {0xBC, 0x12, 0x01,
                           static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination & 255),
                           0xE1, 0x00, 0x81, 0x00};
        uint8_t checksum = 0xff;
        for (unsigned int i = 0; i < sizeof(frame) - 1; ++i)
        {
            checksum ^= frame[i];
        }
        frame[sizeof(frame) - 1] = checksum;

        Bus* bus = f.bcu->bus;
        bus->telegramLen = 0;
        memcpy(bus->rx_telegram, frame, sizeof(frame));
        bus->nextByteIndex = sizeof(frame);
        bus->handleTelegram(true);
        const bool taken = (bus->telegramLen != 0);
        bus->telegramLen = 0;
        return taken;
    }

    /** Checks which group addresses the bus interrupt accepts with the address table of length @p count. */
    void checkAccepted(const F& f, const uint8_t count)
    {
        CAPTURE(count);
        CHECK(receive(f, BROADCAST));
        if (count == 0)
        {
            CHECK(receive(f, F::GROUP_ADDRESS_1));
            CHECK(receive(f, UNKNOWN_GROUP_ADDRESS));
        }
        else if (count == 1)
        {
            CHECK_FALSE(receive(f, F::GROUP_ADDRESS_1));
            CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
        }
        else
        {
            CHECK(receive(f, F::GROUP_ADDRESS_1));
            CHECK(receive(f, F::GROUP_ADDRESS_2));
            CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
            CHECK_FALSE(receive(f, F::PHANTOM_GROUP_ADDRESS)); // behind the counted table
        }
    }
} // namespace

TEST_CASE("Group address copy: the bus interrupt accepts the group addresses of a table of length 0, 1 and n",
          "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);
    CHECK(copyActive(f) == copyExpected());

    const uint8_t count = GENERATE(as<uint8_t>(), 0, 1, 3);
    loadAddressTable(f, addressTable(count));
    checkAccepted(f, count);
}

TEST_CASE("Group address copy: a table outside of the user memory accepts only the known group addresses",
          "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    // Without a readable length the table is no table of length 0
    loadAddressTable(f, addressTable(0));
    loadAddressTable(f, {}, OUTSIDE_USER_MEMORY);
    CHECK_FALSE(receive(f, F::GROUP_ADDRESS_1));
    CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
    CHECK(receive(f, BROADCAST));
}

TEST_CASE("Group address copy: a table over the end of the user memory accepts no group address",
          "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    // The length 255 reaches behind the user EEPROM, the copy drops the addresses but keeps the length
    constexpr uint16_t nearEnd = F::USER_EEPROM_LAST + 1 - 40;
    loadAddressTable(f, addressTable(0));
    loadAddressTable(f, addressTable(255), nearEnd);
    CHECK_FALSE(receive(f, F::GROUP_ADDRESS_1));
    CHECK_FALSE(receive(f, UNKNOWN_GROUP_ADDRESS));
    CHECK(receive(f, BROADCAST));
}

TEST_CASE("Group address copy: length 0 -> n -> 0 over BCU2::storeLoadState", "[groupAddressCopy]")
{
    const char* const name = GENERATE("mirror", "flash", "spi", "store");
    BackendChoice backend(name);
    CAPTURE(name);
    F f;
    downloadAndFlush(f);

    loadAddressTable(f, addressTable(0));
    checkAccepted(f, 0);
    loadAddressTable(f, addressTable(3));
    checkAccepted(f, 3);
    loadAddressTable(f, addressTable(0));
    checkAccepted(f, 0);

    // A change without load control: the copy follows only at the next storeLoadState of the address table
    f.memoryWrite(F::ADDR_TABLE, {3});
    REQUIRE(f.mirrorByte(F::ADDR_TABLE) == 3);
    if (copyExpected())
    {
        checkAccepted(f, 0);
    }
    else
    {
        checkAccepted(f, 3);
    }
    CHECK(f.bcu->storeLoadState(OT_ADDR_TABLE, LS_LOADED));
    checkAccepted(f, 3);
    f.memoryWrite(F::ADDR_TABLE, {0});
    CHECK(f.bcu->storeLoadState(OT_ADDR_TABLE, LS_LOADED));
    checkAccepted(f, 0);
}

TEST_CASE("Group address copy: 1000 group telegrams make no access to the SPI chip", "[groupAddressCopy]")
{
    BackendChoice backend("spi");
    F f;
    downloadAndFlush(f);
    REQUIRE(copyActive(f));

    const struct
    {
        uint8_t count;
        uint16_t destination;
        const char* kind;
    } cases[] = {
        {0, F::GROUP_ADDRESS_1, "length 0, address in the table"},
        {0, UNKNOWN_GROUP_ADDRESS, "length 0, unknown address"},
        {1, F::GROUP_ADDRESS_1, "length 1, address behind the table"},
        {1, UNKNOWN_GROUP_ADDRESS, "length 1, unknown address"},
        {3, F::GROUP_ADDRESS_1, "length 3, known address"},
        {3, UNKNOWN_GROUP_ADDRESS, "length 3, unknown address"},
    };
    for (const auto& [count, destination, kind] : cases)
    {
        CAPTURE(kind);
        loadAddressTable(f, addressTable(count));
        const uint64_t transactions = F::spiChip().transactions;
        const uint64_t busBytes = F::spiChip().busBytes;
        int taken = 0;
        for (int i = 0; i < 1000; i++)
        {
            if (receive(f, destination))
            {
                taken++;
            }
        }
        const uint64_t telegramTransactions = F::spiChip().transactions - transactions;
        const uint64_t telegramBusBytes = F::spiChip().busBytes - busBytes;
        printf("1000 group telegrams, %-36s taken %4d, SPI transactions %6llu, bus bytes %6llu\n", kind, taken,
               static_cast<unsigned long long>(telegramTransactions),
               static_cast<unsigned long long>(telegramBusBytes));
        CHECK(telegramTransactions == 0);
        CHECK(telegramBusBytes == 0);
    }
}
