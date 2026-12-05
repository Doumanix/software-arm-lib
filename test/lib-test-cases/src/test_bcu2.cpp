/*
 * Tests for the individual address while the address table is loading (BCU2::setOwnAddress(), BCU2::begin())
 *
 * BCU2 and MASK07xx keep the individual address behind the 1 octet count of the address table.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int Manufacturer = 0x0004;
    constexpr int DeviceType = 0x0001;
    constexpr int Version = 0x01;

    constexpr uint16_t AddrTableAddressBCU2 = 0x0300;    // inside the BCU2 UserEeprom 0x0100..0x04ff

    template<class Bcu, uint16_t AddrTableAddress>
    struct Fixture
    {
        Bcu bcu;

        Fixture()
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(AddrTableAddress));
            REQUIRE(bcu.userEeprom->setLoadState(OT_ADDR_TABLE, LS_LOADING));
        }

        uint8_t* table() { return &bcu.userEeprom->userEepromData[AddrTableAddress - bcu.userEeprom->startAddr()]; }

        void fillTable()
        {
            const uint8_t content[] = {0x00, 0x02, 0x08, 0x01, 0x08, 0x02};
            for (unsigned int i = 0; i < sizeof(content); ++i)
            {
                table()[i] = content[i];
            }
        }
    };
} // namespace

TEST_CASE("BCU2 stores the individual address in the loading address table", "[bcu2]")
{
    IAP_Init_Flash(0xff);
    Fixture<BCU2, AddrTableAddressBCU2> fixture;
    fixture.fillTable();

    SECTION("setOwnAddress writes behind the count")
    {
        fixture.bcu.setOwnAddress(0x1101);

        CHECK(fixture.table()[0] == 0x00);
        CHECK(fixture.table()[1] == 0x11);
        CHECK(fixture.table()[2] == 0x01);
        CHECK(fixture.table()[3] == 0x01);
        CHECK(fixture.bcu.ownAddress() == 0x1101);
    }

    SECTION("begin keeps the individual address in the table")
    {
        fixture.bcu.setOwnAddress(0x1101);
        fixture.bcu.begin(Manufacturer, DeviceType, Version);

        CHECK(fixture.bcu.ownAddress() == 0x1101);
        CHECK(fixture.table()[1] == 0x11);
        CHECK(fixture.table()[2] == 0x01);
    }
}
