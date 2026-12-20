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

namespace
{
    constexpr uint16_t FIRST_GROUP_ADDRESS = 0x0801;  // 1/0/1, group object 0 without value
    constexpr uint16_t SECOND_GROUP_ADDRESS = 0x0802; // 1/0/2, group object 1 with value

    constexpr uint8_t ERASED_FLASH = 0xff;

    constexpr uint8_t OBJECT_COUNT = 3;
    constexpr uint8_t ASSOCIATION_COUNT = OBJECT_COUNT; // one association per object
    constexpr uint8_t OBJECT_WITHOUT_VALUE = 0;
    constexpr uint8_t OBJECT_WITH_VALUE = 1;
    constexpr uint8_t OBJECT_RECEIVING = 2; // same group address as the object with value, receives its value

    /// Value pointer of the object without value: behind the user EEPROM and the user RAM of the BCU2, so
    /// BcuDefault::userMemoryPtr() returns nullptr for it
    constexpr uint16_t VALUE_ADDRESS_OUTSIDE_OF_MEMORY = 0xF000;

    constexpr uint8_t SENT_VALUE = 0x42;

    /// Config octet: transmit, read, write and communication enabled, low priority (KNX 03_05_01 4.18.4.1)
    constexpr uint8_t SENDING_CONFIG = COMCONF_TRANS | COMCONF_READ_COMM | COMCONF_WRITE_COMM | COMCONF_PRIO_LOW;

    /// Config octet of the receiving object: write and communication enabled, nothing to send, no answer to a read
    constexpr uint8_t RECEIVING_CONFIG = COMCONF_WRITE_COMM | COMCONF_PRIO_LOW;

    /// BCU2 with three group objects of one octet: object 0 has a value pointer outside of the memory, the pointer of
    /// object 1 is valid. Object 2 receives the group address of object 1 and shows, what object 1 has sent.
    struct ObjectWithoutValueFixture
    {
        BCU2 bcu;

        ObjectWithoutValueFixture()
        {
            IAP_Init_Flash(ERASED_FLASH);
            comObjectsTables::locateTables(bcu);
            comObjectsTables::writeAddressTable(bcu, IndividualAddress, {FIRST_GROUP_ADDRESS, SECOND_GROUP_ADDRESS});
            comObjectsTables::writeTable(bcu, comObjectsTables::AssociationTableAddress,
                                         {ASSOCIATION_COUNT, comObjectsTables::FirstConnection, OBJECT_WITHOUT_VALUE,
                                          comObjectsTables::FirstConnection + 1, OBJECT_WITH_VALUE,
                                          comObjectsTables::FirstConnection + 1, OBJECT_RECEIVING});

            std::vector<uint8_t> table{OBJECT_COUNT};
            comObjectsTables::appendPointer<ComConfigBCU2>(table, comObjectsTables::FlagsTableAddress);
            const uint16_t valueAddresses[] = {VALUE_ADDRESS_OUTSIDE_OF_MEMORY, comObjectsTables::ValuesAddress,
                                               comObjectsTables::ValuesAddress + 1};
            const uint8_t configs[] = {SENDING_CONFIG, SENDING_CONFIG, RECEIVING_CONFIG};
            for (int objectNumber = 0; objectNumber < OBJECT_COUNT; ++objectNumber)
            {
                comObjectsTables::appendPointer<ComConfigBCU2>(table, valueAddresses[objectNumber]);
                table.push_back(configs[objectNumber]);
                table.push_back(comObjectsTables::OneOctetType);
            }
            comObjectsTables::writeTable(bcu, comObjectsTables::ObjectTableAddress, table);
            clearFlags();
            comObjectsTables::writeTable(bcu, comObjectsTables::ValuesAddress, std::vector<uint8_t>(OBJECT_COUNT, 0));
        }

        void clearFlags()
        {
            comObjectsTables::writeTable(bcu, comObjectsTables::FlagsTableAddress,
                                         std::vector<uint8_t>(comObjectsTables::MaxObjects / 2, 0));
        }

        /// The RAM flags of the objects 0 and 1 share the first octet of the flags table (low nibble: object 0)
        uint8_t flagsOctet()
        {
            uint8_t flags = 0;
            REQUIRE(bcu.readUserMemory(comObjectsTables::FlagsTableAddress, &flags, 1));
            return flags;
        }

        /// Sets the request to send in the flags of object 0 (low nibble), as an objectWrite() before a change of the
        /// group object table would have left it
        void requestSendingOfObjectWithoutValue()
        {
            static_assert(OBJECT_WITHOUT_VALUE == 0, "the flags of object 0 are in the low nibble");
            comObjectsTables::writeTable(bcu, comObjectsTables::FlagsTableAddress, {COMFLAG_TRANSREQ, 0});
        }

        /// True once a telegram was sent: the bus keeps it, nothing is cleared before the next one
        bool telegramWasSent() { return bcu.bus->sendingFrame(); }

        void finishSending() { bcu.finishedSendingTelegram(true); }

        void receiveGroupValueRead(const uint16_t groupAddress)
        {
            uint8_t telegram[TelegramBufferSize] = {};
            initLpdu(telegram, PRIORITY_LOW, false, FRAME_STANDARD);
            setDestinationAddress(telegram, groupAddress);
            telegramSetGroupApduLength(telegram, 1);
            setApciCommand(telegram, APCI_GROUP_VALUE_READ_PDU, 0);
            bcu.comObjects->processGroupTelegram(groupAddress, APCI_GROUP_VALUE_READ_PDU, telegram);
        }
    };
} // namespace

TEST_CASE("BCU2 reads 0 from a group object without value", "[com_objects]")
{
    ObjectWithoutValueFixture f;
    f.bcu.comObjects->objectWrite(OBJECT_WITH_VALUE, SENT_VALUE);

    CHECK(f.bcu.comObjects->objectRead(OBJECT_WITHOUT_VALUE) == 0);
    CHECK(f.bcu.comObjects->objectRead(OBJECT_WITH_VALUE) == SENT_VALUE);
}

TEST_CASE("BCU2 writes no flags to a group object without value", "[com_objects]")
{
    ObjectWithoutValueFixture f;
    const uint8_t value[] = {SENT_VALUE};

    SECTION("objectWrite() with an integer")
    {
        f.bcu.comObjects->objectWrite(OBJECT_WITHOUT_VALUE, static_cast<unsigned int>(SENT_VALUE));
        CHECK(f.flagsOctet() == 0);
    }

    SECTION("objectWrite() with octets")
    {
        f.bcu.comObjects->objectWrite(OBJECT_WITHOUT_VALUE, value);
        CHECK(f.flagsOctet() == 0);
    }

    SECTION("objectUpdate() with octets")
    {
        f.bcu.comObjects->objectUpdate(OBJECT_WITHOUT_VALUE, value);
        CHECK(f.flagsOctet() == 0);
    }

    SECTION("an object with value gets its flag as before")
    {
        f.bcu.comObjects->objectWrite(OBJECT_WITH_VALUE, value);
        CHECK(f.flagsOctet() == (COMFLAG_TRANSREQ << 4));
    }
}

TEST_CASE("BCU2 sends nothing for a group object without value", "[com_objects]")
{
    ObjectWithoutValueFixture f;
    f.requestSendingOfObjectWithoutValue();

    SECTION("the request is finished, the object is not sent again, another object is sent")
    {
        CHECK(f.bcu.comObjects->sendNextGroupTelegram());
        CHECK_FALSE(f.telegramWasSent());
        CHECK(f.flagsOctet() == COMFLAG_ERROR); // like after any attempt to send (sendNextGroupTelegram())

        f.bcu.comObjects->objectWrite(OBJECT_WITH_VALUE, SENT_VALUE);
        CHECK(f.bcu.comObjects->sendNextGroupTelegram());
        CHECK(f.telegramWasSent());
        CHECK(f.bcu.comObjects->objectRead(OBJECT_RECEIVING) == SENT_VALUE);
        f.finishSending();

        CHECK_FALSE(f.bcu.comObjects->sendNextGroupTelegram());
    }
}

TEST_CASE("BCU2 answers a group value read of an object without value with no telegram", "[com_objects]")
{
    ObjectWithoutValueFixture f;
    f.bcu.comObjects->objectWrite(OBJECT_WITH_VALUE, SENT_VALUE);
    f.clearFlags();

    f.receiveGroupValueRead(FIRST_GROUP_ADDRESS);
    CHECK_FALSE(f.telegramWasSent());
    CHECK(f.bcu.comObjects->objectRead(OBJECT_RECEIVING) == 0);

    // the send buffer is free: the response of the object with value is sent
    f.receiveGroupValueRead(SECOND_GROUP_ADDRESS);
    CHECK(f.telegramWasSent());
    CHECK(f.bcu.comObjects->objectRead(OBJECT_RECEIVING) == SENT_VALUE);
    f.finishSending();
}
