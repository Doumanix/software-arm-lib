/*
 * Tests of ComObjects (com_objects.cpp) with the BCU1 and the BCU2, which inherit firstObjectAddr()
 */

#include "com_objects_tables.h"

#include <protocol.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint16_t IndividualAddress = 0x1105; // 1.1.5
    constexpr uint16_t GroupAddress = 0x0801;      // 1/0/1

    /// Return value of firstObjectAddr() for an object without group address (com_objects.h)
    constexpr int NoGroupAddress = 0;

    /// The association is the first entry of the second and of the third chunk of the association table
    constexpr int AssociationCounts[] = {AddrTables::TableReadChunk + 1, 2 * AddrTables::TableReadChunk + 1};

    template<class BcuType>
    void checkFirstObjectAddr()
    {
        for (const int associationCount : AssociationCounts)
        {
            INFO(associationCount << " associations");
            IAP_Init_Flash(0xff);
            BcuType bcu;
            comObjectsTables::locateTables(bcu);
            comObjectsTables::writeAddressTable(bcu, IndividualAddress, {GroupAddress});
            // The sending association of a group object is the association with its number (KNX 03_05_01 4.17.3.3.1)
            const auto groupObject = static_cast<uint8_t>(associationCount - 1);
            const auto staleObject = static_cast<uint8_t>(associationCount);
            comObjectsTables::writeAssociationTable(bcu, associationCount, groupObject, staleObject);

            CHECK(bcu.comObjects->firstObjectAddr(groupObject) == GroupAddress);
            CHECK(bcu.comObjects->firstObjectAddr(staleObject) == NoGroupAddress);
        }
    }
} // namespace

TEST_CASE("BCU1 finds the group address of an object behind the first chunk of the association table", "[com_objects]")
{
    checkFirstObjectAddr<BCU1>();
}

TEST_CASE("BCU2 finds the group address of an object behind the first chunk of the association table", "[com_objects]")
{
    checkFirstObjectAddr<BCU2>();
}

namespace
{
    /// BCU1 with an address table of two entries, the group address 100 is entry 1
    struct Bcu1TableFixture
    {
        BCU1 bcu;

        Bcu1TableFixture()
        {
            // Padding exposes logical EEPROM overreads without crossing the host allocation.
            delete[] bcu.userEeprom->userEepromData;
            bcu.userEeprom->userEepromData = new uint8_t[1024]();
            uint8_t* eeprom = bcu.userEeprom->userEepromData;
            eeprom[0x16] = 2;
            eeprom[0x19] = 0;
            eeprom[0x1a] = 100;
        }
    };

    constexpr uint32_t AddrTableOffset = 0x16;      // the BCU1 address table starts with its size at 0x0116
    constexpr uint32_t BeyondIndex = 200;            // entry 200 ends behind the 256 bytes of the BCU1 EEPROM
    constexpr uint32_t BeyondOffset = 1 + 2 * BeyondIndex;

    /// Plants an address behind the end of the EEPROM, inside the padding of the fixture
    void plantBeyond(uint8_t* eeprom)
    {
        eeprom[AddrTableOffset + BeyondOffset] = 0x55;
        eeprom[AddrTableOffset + BeyondOffset + 1] = 0xaa;
    }
} // namespace

TEST_CASE("BCU1 group address of an object is not taken from behind the EEPROM", "[com_objects]")
{
    IAP_Init_Flash(0xff);
    Bcu1TableFixture f;
    uint8_t* eeprom = f.bcu.userEeprom->userEepromData;
    REQUIRE(static_cast<UserEepromBCU1*>(f.bcu.userEeprom)->setAssocTabPtr(0x30));
    eeprom[0x30] = 1; // one association: address table index, object number
    eeprom[0x32] = 0;
    ComObjects* objects = f.bcu.comObjects;

    SECTION("an entry inside the EEPROM is found")
    {
        eeprom[0x31] = 1;
        CHECK(objects->firstObjectAddr(0) == 100);
    }

    SECTION("an entry behind the EEPROM gives no address")
    {
        eeprom[AddrTableOffset] = 0xff;
        plantBeyond(eeprom);
        eeprom[0x31] = BeyondIndex;
        CHECK(objects->firstObjectAddr(0) == 0);
    }
}
