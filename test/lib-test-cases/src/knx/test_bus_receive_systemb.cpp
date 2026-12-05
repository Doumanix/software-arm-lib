/*
 * Group telegram reception in the bus interrupt of a SYSTEMB
 *
 * Bus::handleTelegram() accepts every group telegram if the address table has length 0 (KNX 03_05_01 4.16.3.3.1).
 * The SYSTEMB address table has a count of 2 octets without the individual address (addr_tablesSYSTEMB.h).
 */

#include <protocol.h>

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
