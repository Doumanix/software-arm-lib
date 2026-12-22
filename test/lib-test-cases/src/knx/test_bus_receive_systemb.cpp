/*
 * Group telegram reception in the bus interrupt of a SYSTEMB
 *
 * Bus::handleTelegram() accepts every group telegram if the address table has length 0 (KNX 03_05_01 4.16.8.2.4).
 * The SYSTEMB address table has a count of 2 octets without the individual address (addr_tablesSYSTEMB.h).
 * The interrupt mustn't read the MemMapper or an extension in the store, both read the flash: the reception runs in
 * a BusIrqScope, a BusIrqMapper and a BusIrqBackend count their calls there (bus_irq_probe.h).
 */

#include <bus_irq_probe.h>
#include <bus_line_model.h>
#include <iap_emu.h>

#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/userEepromStore.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/mem_mapper.h>

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int MANUFACTURER = 0x0004;
    constexpr int DEVICE_TYPE = 0x0001;
    constexpr int VERSION = 0x01;

    constexpr uint16_t SOURCE_ADDRESS = 0x1201;      // 1.2.1, the other device
    constexpr uint8_t GROUP_VALUE_APDU_LENGTH = 1;   // the octet with the APCI and the 1 bit value
    constexpr uint8_t GROUP_VALUE = 1;               // the value in the lower bits of the APCI octet
    constexpr unsigned int FRAME_LENGTH = 8;         // control, addresses, length, TPCI, APCI, without the checksum

    constexpr uint16_t OWN_ADDRESS = 0x1105;          // 1.1.5
    constexpr uint16_t GROUP_ADDRESS = 0x0801;        // 1/0/1
    constexpr uint16_t UNKNOWN_GROUP_ADDRESS = 0x0803; // 1/0/3

    constexpr uint64_t LINE_LIMIT = 2000000; // the longest time the line runs until it is quiet, in microseconds

    constexpr uint16_t TABLE_ADDRESS = 0x3400; // inside the user EEPROM 0x3300..0x3eff (userEepromSYSTEMB.h)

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
        bcu.begin(MANUFACTURER, DEVICE_TYPE, VERSION);
        bcu.setOwnAddress(OWN_ADDRESS);
        REQUIRE(bcu.userEeprom->setAddrTabAddr(TABLE_ADDRESS));
        REQUIRE(bcu.userEeprom->write(TABLE_ADDRESS, table.data(), table.size()));
        bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    }

    /**
     * @brief The other device on the line of the bus of a SYSTEMB: it sends group value writes, the bus interrupt
     * receives them. The BusLineModel runs the interrupts, each in a BusIrqScope (bus_irq_probe.h).
     */
    class Line
    {
    public:
        explicit Line(SYSTEMB& bcu) :
            bus(*bcu.bus),
            model(bus)
        {
            REQUIRE(model.runUntilQuiet(LINE_LIMIT)); // the bus waits for a quiet line after begin()
        }

        /**
         * @brief The other device sends a group value write to @p destination.
         * @return true if the bus takes the telegram for the upper layers.
         */
        bool receive(const uint16_t destination)
        {
            uint8_t frame[FRAME_LENGTH] = {};
            lpduInitStandardFrame(frame, PRIORITY_LOW, SOURCE_ADDRESS, destination, true, LPDU_HOP_COUNT_DEFAULT,
                                  GROUP_VALUE_APDU_LENGTH);
            setApciCommand(frame, APCI_GROUP_VALUE_WRITE_PDU, GROUP_VALUE);
            model.transmit(BusLineModel::withChecksum(BusLineModel::Bytes(frame, frame + FRAME_LENGTH)));
            REQUIRE(model.runUntilQuiet(LINE_LIMIT));
            const bool taken = bus.telegramReceived();
            bus.discardReceivedTelegram();
            return taken;
        }

    private:
        Bus& bus;
        BusLineModel model;
    };
} // namespace

TEST_CASE("SYSTEMB bus interrupt accepts all group addresses with an address table of length 0", "[bus][systemb]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;

    SECTION("length 0 accepts an unknown group address")
    {
        setup(bcu, addressTable(0, {}));
        Line line(bcu);
        CHECK(line.receive(UNKNOWN_GROUP_ADDRESS));
    }

    SECTION("length 1 accepts its group address and no unknown one")
    {
        // The first octet of the count is 0, the length is the count of both octets
        setup(bcu, addressTable(1, {GROUP_ADDRESS}));
        Line line(bcu);
        CHECK(line.receive(GROUP_ADDRESS));
        CHECK_FALSE(line.receive(UNKNOWN_GROUP_ADDRESS));
    }
}

namespace
{
    constexpr uint32_t MAPPER_FLASH = 0xe000; // flash offset and size like in test_addr_tables_systemb.cpp
    constexpr uint32_t MAPPER_FLASH_SIZE = 0x1000;
    constexpr uint16_t MAPPER_TABLE_ADDRESS = 0x6000; // neither in the user EEPROM nor in the user RAM
    constexpr uint32_t EXTENSION_START = 0x3f00;     // right behind the user EEPROM
    constexpr uint32_t EXTENSION_SIZE = UserEepromStore::PageSize;
} // namespace

TEST_CASE("SYSTEMB bus interrupt finds a table in the MemMapper without reading it", "[bus][systemb]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    BusIrqMapper mapper(MAPPER_FLASH, MAPPER_FLASH_SIZE, false);
    REQUIRE(mapper.addRange(MAPPER_TABLE_ADDRESS, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    std::vector<uint8_t> table = addressTable(1, {GROUP_ADDRESS});
    REQUIRE(mapper.writeMemPtr(MAPPER_TABLE_ADDRESS, table.data(), table.size()) == MemMapper::Error::Success);
    if (beforeBegin)
    {
        bcu.setMemMapper(&mapper);
    }
    bcu.begin(MANUFACTURER, DEVICE_TYPE, VERSION);
    if (!beforeBegin)
    {
        bcu.setMemMapper(&mapper);
    }
    bcu.setOwnAddress(OWN_ADDRESS);
    bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;

    // The table address changes with the load state machine, then the load state of the table
    REQUIRE(bcu.userEeprom->setAddrTabAddr(MAPPER_TABLE_ADDRESS));
    REQUIRE(bcu.storeLoadState(OT_ADDR_TABLE, LS_LOADED) == LS_LOADED);
    Line line(bcu);
    CHECK(line.receive(GROUP_ADDRESS));
    CHECK_FALSE(line.receive(UNKNOWN_GROUP_ADDRESS));
    CHECK(mapper.irqCalls.total() == 0);
    bcu.setMemMapper(nullptr); // the MemMapper ends before the bcu
}

TEST_CASE("SYSTEMB bus interrupt with a MemMapper searches a table in the user EEPROM there", "[bus][systemb]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    BusIrqMapper mapper(MAPPER_FLASH, MAPPER_FLASH_SIZE, false);
    REQUIRE(mapper.addRange(MAPPER_TABLE_ADDRESS, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    setup(bcu, addressTable(1, {GROUP_ADDRESS}));
    bcu.setMemMapper(&mapper);
    Line line(bcu);
    CHECK(line.receive(GROUP_ADDRESS));
    CHECK_FALSE(line.receive(UNKNOWN_GROUP_ADDRESS));

    // A change without load control counts at once, like without a MemMapper
    REQUIRE(bcu.userEeprom->write(TABLE_ADDRESS, addressTable(0, {}).data(), 2));
    CHECK(line.receive(UNKNOWN_GROUP_ADDRESS));
    CHECK(mapper.irqCalls.total() == 0);
    bcu.setMemMapper(nullptr);
}

TEST_CASE("SYSTEMB bus interrupt doesn't read an extension in the store", "[bus][systemb]")
{
    IAP_Init_Flash(0xff);
    SYSTEMB bcu;
    auto* store = new BusIrqBackend<UserEepromStore>(EXTENSION_SIZE, 0); // lives as long as the test program
    UserMemoryExtension extension(EXTENSION_START, EXTENSION_SIZE, store);
    setup(bcu, addressTable(1, {GROUP_ADDRESS}));
    bcu.setUserMemoryExtension(&extension);
    Line line(bcu);
    CHECK(line.receive(GROUP_ADDRESS));
    CHECK_FALSE(line.receive(UNKNOWN_GROUP_ADDRESS));
    CHECK(store->irqCalls.total() == 0);
    bcu.setUserMemoryExtension(nullptr);
}
