/*
 * Tests of the table addresses of SYSTEM B at the odd offsets 0x3321 and 0x3323 of the user EEPROM: the getters,
 * UserEepromSYSTEMB::tableAddr() and AddrTablesSYSTEMB read them byte by byte, low byte first like the setters write.
 * A 16 bit load at an odd address faults on the Cortex-M0, so the getters return the value and no uint16_t reference.
 */
#include <protocol.h>
#include <cstdint>
#include <type_traits>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint32_t AddrTabAddrField = 0x3321;
    constexpr uint16_t AddrTableAddress = 0x3412;
    constexpr uint16_t AssocTableAddress = 0x3856;

    class TestBcu final : public SYSTEMB
    {
    public:
        explicit TestBcu(UserEepromSYSTEMB* eeprom) :
            SYSTEMB(new UserRamSYSTEMB(), eeprom, new ComObjectsSYSTEMB(this), new AddrTablesSYSTEMB(this),
                    new PropertiesSYSTEMB(this))
        {}
    };

    struct Fixture
    {
        UserEepromSYSTEMB* eeprom = new UserEepromSYSTEMB();
        TestBcu bcu{eeprom};

        Fixture()
        {
            REQUIRE(eeprom->setAddrTabAddr(AddrTableAddress));
            REQUIRE(eeprom->setAssocTabAddr(AssocTableAddress));
        }

        uint8_t* memory(const uint16_t address) { return &eeprom->userEepromData[address - eeprom->startAddr()]; }
    };
}

TEST_CASE("SYSTEM B table address getters return the value", "[systemb-tabaddr]")
{
    CHECK(std::is_same<decltype(std::declval<UserEepromSYSTEMB&>().addrTabAddr()), uint16_t>::value);
    CHECK(std::is_same<decltype(std::declval<UserEepromSYSTEMB&>().assocTabAddr()), uint16_t>::value);
    CHECK(std::is_same<decltype(std::declval<UserEepromBCU2&>().addrTabAddr()), uint16_t>::value);
    CHECK(std::is_same<decltype(std::declval<UserEepromBCU2&>().assocTabAddr()), uint16_t>::value);
}

TEST_CASE("SYSTEM B reads the table addresses at the odd offsets", "[systemb-tabaddr]")
{
    Fixture f;

    SECTION("bytes in the user EEPROM, low byte first")
    {
        // the bytes the setters wrote before the getters read by value
        const uint8_t expected[4] = {0x12, 0x34, 0x56, 0x38};
        uint8_t bytes[4] = {};
        REQUIRE(f.bcu.readUserMemory(AddrTabAddrField, bytes, sizeof(bytes)));
        for (uint32_t idx = 0; idx < sizeof(bytes); idx++)
        {
            INFO("address 0x" << std::hex << (AddrTabAddrField + idx));
            CHECK(bytes[idx] == expected[idx]);
        }
    }

    SECTION("getters and tableAddr()")
    {
        CHECK(f.eeprom->addrTabAddr() == AddrTableAddress);
        CHECK(f.eeprom->assocTabAddr() == AssocTableAddress);
        CHECK(f.eeprom->addrTabAddress() == AddrTableAddress);
        CHECK(f.eeprom->assocTabAddress() == AssocTableAddress);
        CHECK(f.eeprom->tableAddr(0) == AddrTableAddress);
        CHECK(f.eeprom->tableAddr(1) == AssocTableAddress);
    }

    SECTION("readAddrTable() and readAssocTable() find the tables")
    {
        // address table: count, then the group addresses; association table: count, then 4 octets per entry
        const uint8_t addrTable[6] = {0x00, 0x02, 0x08, 0x01, 0x08, 0x02};
        const uint8_t assocTable[6] = {0x00, 0x01, 0x00, 0x01, 0x00, 0x03};
        for (uint32_t idx = 0; idx < sizeof(addrTable); idx++)
        {
            f.memory(AddrTableAddress)[idx] = addrTable[idx];
            f.memory(AssocTableAddress)[idx] = assocTable[idx];
        }

        uint8_t buffer[6] = {};
        REQUIRE(f.bcu.addrTables->readAddrTable(0, buffer, sizeof(addrTable)));
        for (uint32_t idx = 0; idx < sizeof(addrTable); idx++)
        {
            INFO("address table octet " << idx);
            CHECK(buffer[idx] == addrTable[idx]);
        }
        REQUIRE(f.bcu.addrTables->readAssocTable(0, buffer, sizeof(assocTable)));
        for (uint32_t idx = 0; idx < sizeof(assocTable); idx++)
        {
            INFO("association table octet " << idx);
            CHECK(buffer[idx] == assocTable[idx]);
        }
    }
}
