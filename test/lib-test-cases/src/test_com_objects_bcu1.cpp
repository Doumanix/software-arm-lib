/*
 * Tests of the reception of group telegrams by ComObjectsBCU1 (com_objectsBCU1.cpp), with the BCU1 and the BCU2,
 * which inherits processGroupTelegram()
 */

#include "com_objects_tables.h"

#include <protocol.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int Manufacturer = 0x0004;
    constexpr int DeviceType = 0x2060;
    constexpr int Version = 0x01;

    constexpr uint16_t OwnAddress = 0x1105; // 1.1.5
    constexpr uint16_t GroupAddress = 0x0801; // 1/0/1

    constexpr uint8_t ReceivingObject = 1;
    constexpr uint8_t StaleObject = 2;
    constexpr uint8_t WrittenValue = 0x5A;
    constexpr unsigned int InitialValue = 0;

    /// Config octet: bit 7 is 1 for BCU1 and Update Enable for BCU2, communication and write enabled, low priority
    /// (KNX 03_05_01 4.18.3.1.2.1 and 4.18.4.1)
    constexpr uint8_t WritableConfig = COMCONF_UPDATE | COMCONF_WRITE | COMCONF_COMM | COMCONF_PRIO_LOW;

    /// Config octet with Read Enable (KNX 03_05_01 4.18.3.1.2.1): the object answers an A_GroupValue_Read
    constexpr uint8_t ReadableConfig = COMCONF_UPDATE | COMCONF_READ | COMCONF_COMM | COMCONF_PRIO_LOW;

    /// Config octet without Read Enable: an A_GroupValue_Read is ignored, no response (KNX 03_05_01 4.18.3.1.2.1)
    constexpr uint8_t UnreadableConfig = COMCONF_UPDATE | COMCONF_COMM | COMCONF_PRIO_LOW;

    constexpr uint8_t ObjectValue = 0xA5;
    constexpr int OneAssociation = 1;

    /// The association is the first entry of the second and of the third chunk of the association table
    constexpr int AssociationCounts[] = {AddrTables::TableReadChunk + 1, 2 * AddrTables::TableReadChunk + 1};

    int associationCount = 0; //!< size of the association table of the next test run

    void tablesWithAssociations()
    {
        BcuDefault& bcu = *bcuUnderTest;
        comObjectsTables::locateTables(bcu);
        comObjectsTables::writeAddressTable(bcu, OwnAddress, {GroupAddress});
        comObjectsTables::writeAssociationTable(bcu, associationCount, ReceivingObject, StaleObject);
        comObjectsTables::writeObjectTable(bcu, {WritableConfig, WritableConfig, WritableConfig});
    }

    void tc_setup([[maybe_unused]] Telegram* tel, [[maybe_unused]] uint16_t telCount)
    {
        bcuUnderTest->setOwnAddress(OwnAddress);
    }

    void onlyReceivingObjectWritten([[maybe_unused]] void* state, [[maybe_unused]] unsigned int param)
    {
        CHECK(bcuUnderTest->comObjects->objectRead(ReceivingObject) == WrittenValue);
        CHECK(bcuUnderTest->comObjects->objectRead(StaleObject) == InitialValue);
    }

    Telegram groupValueWriteTelegrams[] =
    {
        // 1. A_GroupValue_Write (APCI 0080h, KNX 03_03_07 Table 1) of one octet from 1.1.1 to 1/0/1, low priority
        {TEL_RX, 9, 0, 0, onlyReceivingObjectWritten,
            {0xBC, 0x11, 0x01, HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE2, 0x00, 0x80, WrittenValue}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Test_Case groupValueWriteCase =
    {
        "A_GroupValue_Write behind the first chunk of the association table",
        Manufacturer, DeviceType, Version,
        0,
        tablesWithAssociations,
        tc_setup,
        nullptr,
        nullptr,
        nullptr,
        groupValueWriteTelegrams
    };

    /** One association of the group address with the receiving object, which has the value ObjectValue */
    void tablesWithObjectConfig(const uint8_t configOctet)
    {
        BcuDefault& bcu = *bcuUnderTest;
        comObjectsTables::locateTables(bcu);
        comObjectsTables::writeAddressTable(bcu, OwnAddress, {GroupAddress});
        comObjectsTables::writeAssociationTable(bcu, OneAssociation, ReceivingObject, StaleObject);
        comObjectsTables::writeObjectTable(bcu, {configOctet, configOctet, configOctet});
        comObjectsTables::writeTable(bcu, comObjectsTables::ValuesAddress + ReceivingObject, {ObjectValue});
    }

    void tablesWithReadableObject()
    {
        tablesWithObjectConfig(ReadableConfig);
    }

    void tablesWithUnreadableObject()
    {
        tablesWithObjectConfig(UnreadableConfig);
    }

    Telegram readWithResponseTelegrams[] =
    {
        // 1. A_GroupValue_Read (APCI 0000h, KNX 03_03_07 Table 1) from 1.1.1 to 1/0/1, low priority
        {TEL_RX, 8, 0, 0, nullptr,
            {0xBC, 0x11, 0x01, HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE1, 0x00, 0x00}},
        // 2. A_GroupValue_Response (APCI 0040h) with the value of the object, from 1.1.5 to 1/0/1, with the priority
        //    of the object (KNX 03_02_02 2.2.2) and the hop count 6
        {TEL_TX, 9, 0, 0, nullptr,
            {0xBC, HIGH_BYTE(OwnAddress), lowByte(OwnAddress), HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE2,
             0x00, 0x40, ObjectValue}},
        // 3. only one response (KNX 03_03_07 3.1.1)
        {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Telegram readWithoutResponseTelegrams[] =
    {
        // 1. A_GroupValue_Read from 1.1.1 to 1/0/1
        {TEL_RX, 8, 0, 0, nullptr,
            {0xBC, 0x11, 0x01, HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE1, 0x00, 0x00}},
        // 2. no response
        {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Test_Case readWithResponseCase =
    {
        "A_GroupValue_Read of an object with Read Enable",
        Manufacturer, DeviceType, Version,
        0,
        tablesWithReadableObject,
        tc_setup,
        nullptr,
        nullptr,
        nullptr,
        readWithResponseTelegrams
    };

    Test_Case readWithoutResponseCase =
    {
        "A_GroupValue_Read of an object without Read Enable",
        Manufacturer, DeviceType, Version,
        0,
        tablesWithUnreadableObject,
        tc_setup,
        nullptr,
        nullptr,
        nullptr,
        readWithoutResponseTelegrams
    };

    void receiveBehindFirstChunk(const BcuType bcuType)
    {
        for (const int associations : AssociationCounts)
        {
            INFO(associations << " associations");
            associationCount = associations;
            executeTest(bcuType, &groupValueWriteCase);
        }
    }
} // namespace

TEST_CASE("A group telegram reaches the object behind the first chunk of the association table", "[com_objects_bcu1]")
{
    SECTION("BCU 1") {
        receiveBehindFirstChunk(BCU_1);
    }

    SECTION("BCU 2") {
        receiveBehindFirstChunk(BCU_2);
    }
}

TEST_CASE("An object with Read Enable answers an A_GroupValue_Read with its value", "[com_objects_bcu1]")
{
    SECTION("BCU 1") {
        executeTest(BCU_1, &readWithResponseCase);
    }

    SECTION("BCU 2") {
        executeTest(BCU_2, &readWithResponseCase);
    }
}

TEST_CASE("An object without Read Enable does not answer an A_GroupValue_Read", "[com_objects_bcu1]")
{
    SECTION("BCU 1") {
        executeTest(BCU_1, &readWithoutResponseCase);
    }

    SECTION("BCU 2") {
        executeTest(BCU_2, &readWithoutResponseCase);
    }
}

namespace
{
    /// Last byte of the user EEPROM of the BCU1 (0x100-0x1ff, userEepromBCU1.h)
    constexpr uint16_t LastEepromByte = 0x1ff;

    /// The association table reaches into the third chunk: one octet size, two octets per association
    constexpr int AssociationsToTheEnd = 2 * AddrTables::TableReadChunk + 1;
    constexpr uint16_t AssociationTableToTheEnd = LastEepromByte + 1 - (1 + 2 * AssociationsToTheEnd);

    uint16_t associationTableAddress = 0; //!< address of the association table of the next test run

    /**
     * Association table at @ref associationTableAddress: the first association connects the group address with the
     * receiving object, the others are unused. Bytes behind the user EEPROM are not written.
     */
    void tablesWithAssociationTableAtTheEnd()
    {
        BcuDefault& bcu = *bcuUnderTest;
        comObjectsTables::locateTables(bcu);
        comObjectsTables::writeAddressTable(bcu, OwnAddress, {GroupAddress});
        comObjectsTables::writeObjectTable(bcu, {WritableConfig, WritableConfig, WritableConfig});

        auto* userEeprom = dynamic_cast<UserEepromBCU1*>(bcu.userEeprom);
        REQUIRE(userEeprom != nullptr);
        REQUIRE(userEeprom->setUInt8(userEeprom->startAddr() + UserEepromBCU1::assocTabPtrOffset,
                                     associationTableAddress - comObjectsTables::Bcu1PointerOffset));
        std::vector<uint8_t> table{AssociationsToTheEnd, comObjectsTables::FirstConnection, ReceivingObject};
        for (int association = 1; association < AssociationsToTheEnd; ++association)
        {
            table.push_back(comObjectsTables::UnusedTsap);
            table.push_back(static_cast<uint8_t>(association));
        }
        if (associationTableAddress + table.size() > LastEepromByte + 1u)
        {
            table.resize(LastEepromByte + 1 - associationTableAddress);
        }
        comObjectsTables::writeTable(bcu, associationTableAddress, table);
    }

    void receivingObjectWritten([[maybe_unused]] void* state, [[maybe_unused]] unsigned int param)
    {
        CHECK(bcuUnderTest->comObjects->objectRead(ReceivingObject) == WrittenValue);
    }

    void noObjectWritten([[maybe_unused]] void* state, [[maybe_unused]] unsigned int param)
    {
        CHECK(bcuUnderTest->comObjects->objectRead(ReceivingObject) == InitialValue);
    }

    Telegram writeToTheEndTelegrams[] =
    {
        // 1. A_GroupValue_Write of one octet from 1.1.1 to 1/0/1, low priority
        {TEL_RX, 9, 0, 0, receivingObjectWritten,
            {0xBC, 0x11, 0x01, HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE2, 0x00, 0x80, WrittenValue}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Telegram writeOverTheEndTelegrams[] =
    {
        // 1. the same A_GroupValue_Write
        {TEL_RX, 9, 0, 0, noObjectWritten,
            {0xBC, 0x11, 0x01, HIGH_BYTE(GroupAddress), lowByte(GroupAddress), 0xE2, 0x00, 0x80, WrittenValue}},
        {END, 0, 0, 0, nullptr, {0}}
    };

    Test_Case writeToTheEndCase =
    {
        "A_GroupValue_Write with an association table up to the end of the EEPROM",
        Manufacturer, DeviceType, Version,
        0,
        tablesWithAssociationTableAtTheEnd,
        tc_setup,
        nullptr,
        nullptr,
        nullptr,
        writeToTheEndTelegrams
    };

    Test_Case writeOverTheEndCase =
    {
        "A_GroupValue_Write with an association table over the end of the EEPROM",
        Manufacturer, DeviceType, Version,
        0,
        tablesWithAssociationTableAtTheEnd,
        tc_setup,
        nullptr,
        nullptr,
        nullptr,
        writeOverTheEndTelegrams
    };
} // namespace

TEST_CASE("BCU1 association table over the end of the EEPROM updates no object", "[com_objects_bcu1]")
{
    SECTION("the table ends at the last byte of the EEPROM")
    {
        associationTableAddress = AssociationTableToTheEnd;
        executeTest(BCU_1, &writeToTheEndCase);
    }

    SECTION("the table ends one byte behind the EEPROM, the first chunk is not processed either")
    {
        associationTableAddress = AssociationTableToTheEnd + 1;
        executeTest(BCU_1, &writeOverTheEndCase);
    }
}

namespace
{
    /// The object table of the fixture behind the address table, BCU1 adds 100h to the pointer (KNX 03_05_01 4.18.3.2)
    constexpr uint8_t ObjectTablePointer = 0x20;

    /// Group object table: number of objects, pointer to the RAM flags table, then per object the pointer to its
    /// value, the config octet and the type octet (KNX 03_05_01 4.18.3.1, see comObjectsTables::writeObjectTable)
    constexpr uint32_t ObjectCountOffset = ObjectTablePointer;
    constexpr uint32_t FlagsTablePointerOffset = ObjectTablePointer + 1;
    constexpr uint32_t ValuePointerOffset = ObjectTablePointer + 2;
    constexpr uint32_t ConfigOctetOffset = ObjectTablePointer + 3;
    constexpr uint32_t TypeOctetOffset = ObjectTablePointer + 4;

    constexpr uint8_t FlagsTableAddress = 0xc0; //!< in the user RAM
    constexpr uint8_t ValueAddress = 0xd0;      //!< in the user RAM

    /// The address table of the fixture: the individual address and one group address (KNX 03_05_01 4.16.3.1)
    constexpr uint8_t AddressTableSize = 2;
    constexpr uint32_t GroupAddressOffset = UserEepromBCU1::addrTableOffset() + 3; //!< behind the size and entry 0
    constexpr uint16_t TableGroupAddress = 100;

    /// The byte in front of the checksum of the BCU1 EEPROM at 0x1ff (userEepromBCU1.h, checksumOffset)
    constexpr uint8_t LastByteInFrontOfChecksum = 0xfe;

    struct TableFixture
    {
        BCU1 bcu;
        UserEepromBCU1* userEeprom = static_cast<UserEepromBCU1*>(bcu.userEeprom);

        TableFixture()
        {
            // Padding exposes logical EEPROM overreads without crossing the host allocation.
            delete[] userEeprom->userEepromData;
            userEeprom->userEepromData = new uint8_t[1024]();
            uint8_t* userEepromData = userEeprom->userEepromData;
            REQUIRE(userEeprom->setUInt8(userEeprom->startAddr() + UserEepromBCU1::addrTabSizeOffset,
                                         AddressTableSize));
            userEepromData[GroupAddressOffset] = HIGH_BYTE(TableGroupAddress);
            userEepromData[GroupAddressOffset + 1] = lowByte(TableGroupAddress);
            REQUIRE(userEeprom->setUInt8(userEeprom->startAddr() + UserEepromBCU1::commsTabPtrOffset,
                                         ObjectTablePointer));
            userEepromData[ObjectCountOffset] = 1;
            userEepromData[FlagsTablePointerOffset] = FlagsTableAddress;
            userEepromData[ValuePointerOffset] = ValueAddress;
            userEepromData[ConfigOctetOffset] = COMCONF_COMM | COMCONF_WRITE;
            userEepromData[TypeOctetOffset] = BIT_1;
        }
    };
} // namespace

TEST_CASE("BCU1 valid object table entries remain accessible", "[com_objects_bcu1]")
{
    IAP_Init_Flash(0xff);
    TableFixture fixture;
    auto* objects = static_cast<ComObjectsBCU1*>(fixture.bcu.comObjects);
    REQUIRE(objects->objectConfigBCU1(0) != nullptr);
    CHECK(objects->objectConfig(0).config == (COMCONF_COMM | COMCONF_WRITE));
    CHECK(objects->objectValuePtr(0) != nullptr);
}

TEST_CASE("BCU1 object indices stay within count and EEPROM", "[com_objects_bcu1]")
{
    IAP_Init_Flash(0xff);
    TableFixture fixture;
    auto* objects = static_cast<ComObjectsBCU1*>(fixture.bcu.comObjects);
    CHECK(objects->objectConfigBCU1(-1) == nullptr);
    CHECK(objects->objectConfigBCU1(1) == nullptr);
    CHECK(objects->objectConfigBCU1(255) == nullptr);
    REQUIRE(fixture.userEeprom->setUInt8(fixture.userEeprom->startAddr() + UserEepromBCU1::commsTabPtrOffset,
                                         LastByteInFrontOfChecksum));
    fixture.userEeprom->userEepromData[LastByteInFrontOfChecksum] = 1;
    CHECK(objects->objectConfigBCU1(0) == nullptr);
}

TEST_CASE("BCU1 absent object table returns disabled configuration", "[com_objects_bcu1]")
{
    IAP_Init_Flash(0xff);
    TableFixture fixture;
    REQUIRE(fixture.userEeprom->setUInt8(fixture.userEeprom->startAddr() + UserEepromBCU1::commsTabPtrOffset, 0));
    auto* objects = static_cast<ComObjectsBCU1*>(fixture.bcu.comObjects);
    CHECK(objects->objectConfigBCU1(0) == nullptr);
    CHECK(objects->objectValuePtr(0) == nullptr);
    CHECK(objects->objectConfig(0).config == 0);
}
