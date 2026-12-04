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
