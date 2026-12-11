/*
 * Group telegram reception in the bus interrupt of a SYSTEMB
 *
 * Bus::handleTelegram() accepts every group telegram if the address table has length 0 (KNX 03_05_01 4.16.8.2.4).
 * The SYSTEMB address table has a count of 2 octets without the individual address (addr_tablesSYSTEMB.h).
 * The interrupt mustn't read the MemMapper or an extension in the store, both read the flash: the reception runs in
 * a BusIrqScope, a BusIrqMapper and a BusIrqBackend count their calls there (bus_irq_probe.h).
 */

#include <protocol.h>
#include <bus_irq_probe.h>

#include <sblib/eib/userEepromStore.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/mem_mapper.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int Manufacturer = 0x0004;
    constexpr int DeviceType = 0x0001;
    constexpr int Version = 0x01;

    constexpr uint16_t OwnAddress = 0x1105;          // 1.1.5
    constexpr uint16_t GroupAddress = 0x0801;        // 1/0/1
    constexpr uint16_t UnknownGroupAddress = 0x0803; // 1/0/3

    constexpr uint16_t TableAddress = 0x3400; // inside the user EEPROM 0x3300..0x3eff (userEepromSYSTEMB.h)

    /** @brief Address table with a count of 2 octets, high octet first, and the group addresses @p groupAddresses. */
    std::vector<uint8_t> addressTable(const uint16_t count, const std::vector<uint16_t>& groupAddresses)
    {
        std::vector<uint8_t> table = {static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count & 255)};
        for (const uint16_t address : groupAddresses)
        {
            table.push_back(static_cast<uint8_t>(address >> 8));
            table.push_back(static_cast<uint8_t>(address & 255));
        }
        return table;
    }

    /** @brief Boots @p bcu with the address table @p table. */
    void setup(SYSTEMB& bcu, const std::vector<uint8_t>& table)
    {
        bcu.begin(Manufacturer, DeviceType, Version);
        bcu.setOwnAddress(OwnAddress);
        REQUIRE(bcu.userEeprom->setAddrTabAddr(TableAddress));
        REQUIRE(bcu.userEeprom->write(TableAddress, table.data(), table.size()));
        bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    }

    /**
     * @brief Lets the bus interrupt receive a group value write to @p destination.
     * @return true if the bus takes the telegram for the upper layers.
     */
    bool receive(SYSTEMB& bcu, const uint16_t destination)
    {
        uint8_t frame[] = {0xBC, 0x12, 0x01, static_cast<uint8_t>(destination >> 8),
                           static_cast<uint8_t>(destination & 255), 0xE1, 0x00, 0x81, 0x00};
        uint8_t checksum = 0xff;
        for (unsigned int i = 0; i < sizeof(frame) - 1; ++i)
        {
            checksum ^= frame[i];
        }
        frame[sizeof(frame) - 1] = checksum;

        Bus* bus = bcu.bus;
        bus->telegramLen = 0;
        memcpy(bus->rx_telegram, frame, sizeof(frame));
        bus->nextByteIndex = sizeof(frame);
        const BusIrqScope interrupt; // the calls of a BusIrqMapper or a BusIrqBackend count
        bus->handleTelegram(true);
        const bool taken = (bus->telegramLen != 0);
        bus->telegramLen = 0;
        return taken;
    }
} // namespace

TEST_CASE("SYSTEMB bus interrupt accepts all group addresses with an address table of length 0", "[bus][systemb]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;

    SECTION("length 0 accepts an unknown group address")
    {
        setup(bcu, addressTable(0, {}));
        CHECK(receive(bcu, UnknownGroupAddress));
    }

    SECTION("length 1 accepts its group address and no unknown one")
    {
        // The first octet of the count is 0, the length is the count of both octets
        setup(bcu, addressTable(1, {GroupAddress}));
        CHECK(receive(bcu, GroupAddress));
        CHECK_FALSE(receive(bcu, UnknownGroupAddress));
    }
}

namespace
{
    constexpr uint32_t MapperFlash = 0xe000; // flash offset and size like in test_addr_tables_systemb.cpp
    constexpr uint32_t MapperFlashSize = 0x1000;
    constexpr uint16_t MapperTableAddress = 0x6000; // neither in the user EEPROM nor in the user RAM
    constexpr uint32_t ExtensionStart = 0x3f00;     // right behind the user EEPROM
    constexpr uint32_t ExtensionSize = UserEepromStore::PageSize;
} // namespace

/*
 * Known gap: the bus interrupt of a SYSTEMB reads a table in the range of the MemMapper through
 * BCU2::readUserMemory() (bcu2.cpp), AddrTablesSYSTEMB doesn't search a RAM copy. Expected to fail ([!shouldfail])
 * until it does.
 */
TEST_CASE("SYSTEMB bus interrupt finds a table in the MemMapper without reading it", "[bus][systemb][!shouldfail]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    BusIrqMapper mapper(MapperFlash, MapperFlashSize, false);
    REQUIRE(mapper.addRange(MapperTableAddress, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    std::vector<uint8_t> table = addressTable(1, {GroupAddress});
    REQUIRE(mapper.writeMemPtr(MapperTableAddress, table.data(), table.size()) == MemMapper::Error::Success);
    if (beforeBegin)
    {
        bcu.setMemMapper(&mapper);
    }
    bcu.begin(Manufacturer, DeviceType, Version);
    if (!beforeBegin)
    {
        bcu.setMemMapper(&mapper);
    }
    bcu.setOwnAddress(OwnAddress);
    bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;

    // The table address changes with the load state machine, then the load state of the table
    REQUIRE(bcu.userEeprom->setAddrTabAddr(MapperTableAddress));
    REQUIRE(bcu.storeLoadState(OT_ADDR_TABLE, LS_LOADED) == LS_LOADED);
    CHECK(receive(bcu, GroupAddress));
    CHECK_FALSE(receive(bcu, UnknownGroupAddress));
    CHECK(mapper.irqCalls.total() == 0);
    bcu.setMemMapper(nullptr); // the MemMapper ends before the bcu
}

TEST_CASE("SYSTEMB bus interrupt with a MemMapper searches a table in the user EEPROM there", "[bus][systemb]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    BusIrqMapper mapper(MapperFlash, MapperFlashSize, false);
    REQUIRE(mapper.addRange(MapperTableAddress, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    setup(bcu, addressTable(1, {GroupAddress}));
    bcu.setMemMapper(&mapper);
    CHECK(receive(bcu, GroupAddress));
    CHECK_FALSE(receive(bcu, UnknownGroupAddress));

    // A change without load control counts at once, like without a MemMapper
    REQUIRE(bcu.userEeprom->write(TableAddress, addressTable(0, {}).data(), 2));
    CHECK(receive(bcu, UnknownGroupAddress));
    CHECK(mapper.irqCalls.total() == 0);
    bcu.setMemMapper(nullptr);
}

TEST_CASE("SYSTEMB bus interrupt doesn't read an extension in the store", "[bus][systemb]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    auto* store = new BusIrqBackend<UserEepromStore>(ExtensionSize, 0); // lives as long as the test program
    UserMemoryExtension extension(ExtensionStart, ExtensionSize, store);
    setup(bcu, addressTable(1, {GroupAddress}));
    bcu.setUserMemoryExtension(&extension);
    CHECK(receive(bcu, GroupAddress));
    CHECK_FALSE(receive(bcu, UnknownGroupAddress));
    CHECK(store->irqCalls.total() == 0);
    bcu.setUserMemoryExtension(nullptr);
}
