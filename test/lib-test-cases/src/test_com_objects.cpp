/*
 * Tests of ComObjects (com_objects.cpp) with the BCU1 and the BCU2, which inherit firstObjectAddr() and
 * readAssocCount()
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
    /// The address table of the fixture: the individual address and one group address (KNX 03_05_01 4.16.3.1)
    constexpr uint8_t AddressTableSize = 2;
    constexpr uint32_t GroupAddressOffset = UserEepromBCU1::addrTableOffset() + 3; //!< behind the size and entry 0
    constexpr uint8_t TableGroupAddressIndex = 1;
    constexpr uint16_t TableGroupAddress = 100;

    /// BCU1 with the address table of two entries
    struct Bcu1TableFixture
    {
        BCU1 bcu;
        UserEepromBCU1* userEeprom = static_cast<UserEepromBCU1*>(bcu.userEeprom);

        Bcu1TableFixture()
        {
            // Padding exposes logical EEPROM overreads without crossing the host allocation.
            delete[] userEeprom->userEepromData;
            userEeprom->userEepromData = new uint8_t[1024]();
            REQUIRE(userEeprom->setUInt8(userEeprom->startAddr() + UserEepromBCU1::addrTabSizeOffset,
                                         AddressTableSize));
            userEeprom->userEepromData[GroupAddressOffset] = HIGH_BYTE(TableGroupAddress);
            userEeprom->userEepromData[GroupAddressOffset + 1] = lowByte(TableGroupAddress);
        }
    };

    /// Largest value of the 1 octet size of the address table
    constexpr uint8_t LargestAddressTableSize = 0xff;

    constexpr uint32_t BeyondIndex = 200;            // entry 200 ends behind the 256 bytes of the BCU1 EEPROM
    constexpr uint32_t BeyondOffset = 1 + 2 * BeyondIndex;

    /// Plants an address behind the end of the EEPROM, inside the padding of the fixture
    void plantBeyond(uint8_t* userEepromData)
    {
        userEepromData[UserEepromBCU1::addrTableOffset() + BeyondOffset] = 0x55;
        userEepromData[UserEepromBCU1::addrTableOffset() + BeyondOffset + 1] = 0xaa;
    }

    /// The association table of the case, BCU1 adds 100h to the pointer (KNX 03_05_01 4.17.3.2): number of
    /// associations, then per association TSAP (index in the address table) and ASAP (object number, KNX 03_05_01
    /// 4.17.3.1)
    constexpr uint8_t AssociationTablePointer = 0x30;
    constexpr uint32_t AssociationCountOffset = AssociationTablePointer;
    constexpr uint32_t TsapOffset = AssociationTablePointer + 1;
    constexpr uint32_t AsapOffset = AssociationTablePointer + 2;
} // namespace

TEST_CASE("BCU1 group address of an object is not taken from behind the EEPROM", "[com_objects]")
{
    IAP_Init_Flash(0xff);
    Bcu1TableFixture fixture;
    uint8_t* userEepromData = fixture.userEeprom->userEepromData;
    REQUIRE(fixture.userEeprom->setUInt8(fixture.userEeprom->startAddr() + UserEepromBCU1::assocTabPtrOffset,
                                         AssociationTablePointer));
    userEepromData[AssociationCountOffset] = 1;
    userEepromData[AsapOffset] = 0;
    ComObjects* objects = fixture.bcu.comObjects;

    SECTION("an entry inside the EEPROM is found")
    {
        userEepromData[TsapOffset] = TableGroupAddressIndex;
        CHECK(objects->firstObjectAddr(0) == TableGroupAddress);
    }

    SECTION("an entry behind the EEPROM gives no address")
    {
        REQUIRE(fixture.userEeprom->setUInt8(fixture.userEeprom->startAddr() + UserEepromBCU1::addrTabSizeOffset,
                                             LargestAddressTableSize));
        plantBeyond(userEepromData);
        userEepromData[TsapOffset] = BeyondIndex;
        CHECK(objects->firstObjectAddr(0) == NoGroupAddress);
    }
}

namespace
{
    /// Last byte of the user EEPROM of the BCU2 (0x100-0x4ff, userEepromBCU2.h)
    constexpr uint16_t LastBcu2EepromByte = 0x4ff;

    /// The association table reaches into the third chunk: one octet size, two octets per association
    constexpr int AssociationsToTheEnd = 2 * AddrTables::TableReadChunk + 1;
    constexpr uint16_t AssociationTableToTheEnd = LastBcu2EepromByte + 1 - (1 + 2 * AssociationsToTheEnd);

    constexpr uint8_t ReceivingObject = 0;
    constexpr uint8_t WrittenValue = 0x5a;

    /// Config octet: update, communication and write enabled, low priority (KNX 03_05_01 4.18.4.1)
    constexpr uint8_t WritableConfig = COMCONF_UPDATE | COMCONF_WRITE | COMCONF_COMM | COMCONF_PRIO_LOW;

    /**
     * Receives an A_GroupValue_Write with the association table at @p tableAddress: the first association connects
     * the group address with the receiving object, the others are unused. Bytes behind the user EEPROM are not
     * written.
     * @return The value of the receiving object afterwards.
     */
    unsigned int receiveWithAssociationTableAt(const uint16_t tableAddress)
    {
        IAP_Init_Flash(0xff);
        BCU2 bcu;
        comObjectsTables::locateTables(bcu);
        comObjectsTables::writeAddressTable(bcu, IndividualAddress, {GroupAddress});
        comObjectsTables::writeObjectTable(bcu, {WritableConfig});

        auto* userEeprom = dynamic_cast<UserEepromBCU2*>(bcu.userEeprom);
        REQUIRE(userEeprom != nullptr);
        REQUIRE(userEeprom->setAssocTabAddr(tableAddress));
        std::vector<uint8_t> table{AssociationsToTheEnd, comObjectsTables::FirstConnection, ReceivingObject};
        for (int association = 1; association < AssociationsToTheEnd; ++association)
        {
            table.push_back(comObjectsTables::UnusedTsap);
            table.push_back(static_cast<uint8_t>(association));
        }
        if (tableAddress + table.size() > LastBcu2EepromByte + 1u)
        {
            table.resize(LastBcu2EepromByte + 1 - tableAddress);
        }
        comObjectsTables::writeTable(bcu, tableAddress, table);

        // A_GroupValue_Write of one octet from 1.1.1 to 1/0/1, low priority
        uint8_t telegram[] = {0xBC, 0x11, 0x01, HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE2, 0x00, 0x80,
                              WrittenValue};
        bcu.comObjects->processGroupTelegram(GroupAddress, APCI_GROUP_VALUE_WRITE_PDU, telegram);
        return bcu.comObjects->objectRead(ReceivingObject);
    }
} // namespace

TEST_CASE("BCU2 association table over the end of the EEPROM updates no object", "[com_objects]")
{
    SECTION("the table ends at the last byte of the EEPROM")
    {
        CHECK(receiveWithAssociationTableAt(AssociationTableToTheEnd) == WrittenValue);
    }

    SECTION("the table ends one byte behind the EEPROM, the first chunk is not processed either")
    {
        CHECK(receiveWithAssociationTableAt(AssociationTableToTheEnd + 1) == 0);
    }
}
