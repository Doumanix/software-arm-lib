/*
 * Group telegram reception in the bus interrupt with a user EEPROM which hands out no pointers
 *
 * Bus::handleTelegram() decides in the bus interrupt whether a group telegram is for us. With a user EEPROM
 * backend without a mirror in RAM, operator[] and BcuDefault::userMemoryPtr() are not available, the decision
 * must use the pointer free read functions only.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h>
#include <bus_irq_probe.h>

#include <sblib/eib/knx_lpdu.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace
{
constexpr uint16_t OWN_ADDRESS = 0x1105;
constexpr uint16_t GROUP_ADDRESS_1 = 0x0801;
constexpr uint16_t GROUP_ADDRESS_2 = 0x0802;
constexpr uint16_t UNKNOWN_GROUP_ADDRESS = 0x0803;
constexpr uint16_t BROADCAST = 0x0000;
constexpr uint16_t OUTSIDE_USER_MEMORY = 0xF000; //!< neither in the user EEPROM nor in the user RAM of both masks

/**
 * @brief A user EEPROM whose operator[] fails the test case while armed.
 * @details BcuDefault::userMemoryPtr() uses operator[] for the user EEPROM, so it fails too.
 */
template <class Eeprom>
class NoPointerEeprom final : public Eeprom
{
public:
    uint8_t& operator[](const uint32_t address) const override
    {
        if (armed)
        {
            char message[48];
            snprintf(message, sizeof(message), "pointer into the user EEPROM at 0x%04x",
                     static_cast<unsigned>(address));
            throw std::logic_error(message);
        }
        return Eeprom::operator[](address);
    }

    uint8_t& operator[](const uint32_t address) override
    {
        return static_cast<const NoPointerEeprom&>(*this)[address];
    }

    bool armed = false; //!< true: operator[] throws
};

class NoPointerMask0701 final : public MASK0701
{
public:
    NoPointerMask0701() :
        NoPointerMask0701(new NoPointerEeprom<UserEepromMASK0701>())
    {}

    static constexpr uint16_t TableAddress = 0x4000;

    NoPointerEeprom<UserEepromMASK0701>* eeprom;

private:
    explicit NoPointerMask0701(NoPointerEeprom<UserEepromMASK0701>* aEeprom) :
        MASK0701(new UserRamMASK0701(), aEeprom, new ComObjectsBCU2(this), new AddrTablesMASK0701(this),
                 new PropertiesMASK0701(this)),
        eeprom(aEeprom)
    {}
};

class NoPointerBcu2 final : public BCU2
{
public:
    NoPointerBcu2() :
        NoPointerBcu2(new NoPointerEeprom<UserEepromBCU2>())
    {}

    static constexpr uint16_t TableAddress = 0x0116;

    NoPointerEeprom<UserEepromBCU2>* eeprom;

private:
    explicit NoPointerBcu2(NoPointerEeprom<UserEepromBCU2>* aEeprom) :
        BCU2(new UserRamBCU2(), aEeprom, new ComObjectsBCU2(this), new AddrTablesBCU2(this),
             new PropertiesBCU2(this)),
        eeprom(aEeprom)
    {}
};

/** @brief Address table with the count @p count, the own address and the group addresses @p groupAddresses. */
std::vector<uint8_t> addressTable(const uint8_t count, const std::vector<uint16_t>& groupAddresses)
{
    std::vector<uint8_t> table = {count, HIGH_BYTE(OWN_ADDRESS), lowByte(OWN_ADDRESS)};
    for (const uint16_t address : groupAddresses)
    {
        table.push_back(static_cast<uint8_t>(address >> 8));
        table.push_back(static_cast<uint8_t>(address & 255));
    }
    return table;
}

/** @brief Boots @p bcu with the address table @p table and arms its user EEPROM. */
template <class Bcu>
void setup(Bcu& bcu, const std::vector<uint8_t>& table)
{
    bcu.begin(0x13A, 0x01, 0x0B);
    bcu.setOwnAddress(OWN_ADDRESS);
    REQUIRE(bcu.userEeprom->setAddrTabAddr(Bcu::TableAddress));
    REQUIRE(bcu.userEeprom->write(Bcu::TableAddress, table.data(), table.size()));
    bcu.layerStatus() |= BCU_STATUS_LINK_LAYER | BCU_STATUS_TRANSPORT_LAYER;
    bcu.eeprom->armed = true;
}

/**
 * @brief Lets the bus interrupt receive a group value write to @p destination.
 * @return true if the bus takes the telegram for the upper layers.
 */
bool receive(BcuDefault& bcu, const uint16_t destination)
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

    Bus* bus = bcu.bus;
    bus->telegramLen = 0;
    memcpy(bus->rx_telegram, frame, sizeof(frame));
    bus->nextByteIndex = sizeof(frame);
    const BusIrqScope interrupt; // the bus interrupt: the calls of a BusIrqBackend count
    bus->handleTelegram(true);
    return bus->telegramLen != 0;
}

template <class Bcu>
void checkReception()
{
    IAP_Init_Flash(0xff);
    Bcu bcu;

    SECTION("length 0 accepts all group addresses")
    {
        setup(bcu, addressTable(0, {}));
        CHECK(receive(bcu, GROUP_ADDRESS_1));
        CHECK(receive(bcu, BROADCAST));
    }

    SECTION("length 1 holds only the own address and accepts no group address")
    {
        setup(bcu, addressTable(1, {GROUP_ADDRESS_1}));
        CHECK_FALSE(receive(bcu, GROUP_ADDRESS_1));
        CHECK(receive(bcu, BROADCAST));
    }

    SECTION("length n accepts the known group addresses")
    {
        setup(bcu, addressTable(3, {GROUP_ADDRESS_1, GROUP_ADDRESS_2}));
        CHECK(receive(bcu, GROUP_ADDRESS_1));
        CHECK(receive(bcu, GROUP_ADDRESS_2));
        CHECK_FALSE(receive(bcu, UNKNOWN_GROUP_ADDRESS));
        CHECK(receive(bcu, BROADCAST));
    }

    SECTION("table outside the user memory accepts no unknown group address")
    {
        // Without a readable length the table is no table of length 0, see bus.cpp
        setup(bcu, addressTable(0, {}));
        REQUIRE(bcu.userEeprom->setAddrTabAddr(OUTSIDE_USER_MEMORY));
        CHECK_FALSE(receive(bcu, UNKNOWN_GROUP_ADDRESS));
        CHECK(receive(bcu, BROADCAST));
    }
}
} // namespace

TEST_CASE("MASK0701 bus interrupt receives group telegrams without a user EEPROM pointer",
          "[bus][no_eeprom_pointer]")
{
    checkReception<NoPointerMask0701>();
}

TEST_CASE("BCU2 bus interrupt receives group telegrams without a user EEPROM pointer",
          "[bus][no_eeprom_pointer]")
{
    checkReception<NoPointerBcu2>();
}
