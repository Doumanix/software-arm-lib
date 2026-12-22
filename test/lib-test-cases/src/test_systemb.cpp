/*
 * Tests for the individual address while the address table of a SYSTEMB is loading (SYSTEMB uses
 * BCU2::setOwnAddress() and BCU2::begin())
 *
 * SYSTEMB has a 2 octet count and group addresses only, so its address table must stay untouched.
 */
#include <iap_emu.h>
#include <sblib/eib/systemb.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int MANUFACTURER = 0x0004;
    constexpr int DEVICE_TYPE = 0x0001;
    constexpr int VERSION = 0x01;

    constexpr uint16_t ADDR_TABLE_ADDRESS_SYSTEMB = 0x3400; // inside the SYSTEMB UserEeprom

    template<class Bcu, uint16_t AddrTableAddress>
    struct Fixture
    {
        Bcu bcu;

        Fixture()
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(AddrTableAddress));
            REQUIRE(bcu.userEeprom->setLoadState(OT_ADDR_TABLE, LS_LOADING));
        }

        uint8_t* table() { return &bcu.userEeprom->mirror()[AddrTableAddress - bcu.userEeprom->startAddr()]; }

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

TEST_CASE("SYSTEMB keeps the loading address table when the individual address is set", "[systemb]")
{
    IAP_Init_Flash(0xff);
    Fixture<SYSTEMB, ADDR_TABLE_ADDRESS_SYSTEMB> fixture;
    fixture.fillTable();

    SECTION("setOwnAddress leaves the table unchanged")
    {
        fixture.bcu.setOwnAddress(0x1101);

        const uint8_t expected[] = {0x00, 0x02, 0x08, 0x01, 0x08, 0x02};
        for (unsigned int i = 0; i < sizeof(expected); ++i)
        {
            CHECK(fixture.table()[i] == expected[i]);
        }
        uint16_t length = 0;
        REQUIRE(fixture.bcu.addrTables->tableLength(length));
        CHECK(length == 2);
        CHECK(fixture.bcu.ownAddress() == 0x1101);
    }

    SECTION("begin does not take a group address as individual address")
    {
        fixture.bcu.setOwnAddress(0x1101);
        fixture.bcu.begin(MANUFACTURER, DEVICE_TYPE, VERSION);

        CHECK(fixture.bcu.ownAddress() == 0x1101);
        uint16_t length = 0;
        REQUIRE(fixture.bcu.addrTables->tableLength(length));
        CHECK(length == 2);
        CHECK(fixture.table()[3] == 0x01);
    }
}
