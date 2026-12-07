/*
 * Group address, association and group object tables of BCU1 and BCU2 for the tests of the com objects,
 * written through the user memory of the bcu like a download does
 */

#ifndef TEST_LIB_TEST_CASES_COM_OBJECTS_TABLES_H_
#define TEST_LIB_TEST_CASES_COM_OBJECTS_TABLES_H_

#include <protocol.h>

#include <sblib/bits.h>

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace comObjectsTables
{
    /// The group address table is at the fixed address 0116h (KNX 03_05_01 4.16.3.2 and 4.16.4.2)
    constexpr uint16_t AddressTableAddress = 0x116;

    /// Connection number of the first group address, number 0 is the individual address (KNX 03_05_01 4.16.3.1)
    constexpr uint8_t FirstConnection = 1;

    /// TSAP of an unused association (KNX 03_05_01 4.17.3.4.1)
    constexpr uint8_t UnusedTsap = 0xFE;

    /// Largest association table of the tests: the first entry of the third chunk is its last entry
    constexpr int MaxAssociations = 2 * AddrTables::TableReadChunk + 1;

    /// Behind an address table with up to two group addresses (one octet length, two octets per address).
    /// BCU1 adds 100h to the pointer, which must be between 19h and FEh (KNX 03_05_01 4.17.3.2).
    constexpr uint16_t AssociationTableAddress = 0x120;

    /// Behind the largest association table (one octet size, two octets per association) and one stale association
    constexpr uint16_t ObjectTableAddress = AssociationTableAddress + 1 + 2 * (MaxAssociations + 1);

    /// BCU1 adds 100h to the table pointers (KNX 03_05_01 4.17.3.2 and 4.18.3.2)
    constexpr uint16_t Bcu1PointerOffset = 0x100;

    /// The RAM the Management Client clears for an application: 00CEh-00DFh for BCU1, 00BDh-00DFh for BCU2
    /// (KNX 06 Profiles 4.2.9). The RAM flags table is in the user RAM (KNX 03_05_01 4.18.3.1.1).
    constexpr uint16_t FlagsTableAddress = 0xCE;

    /// The tests use up to four group objects, the RAM flags table has four bits per object (KNX 03_05_01 4.18.3.1.1.1)
    constexpr int MaxObjects = 4;

    /// The values follow the RAM flags table, one octet per group object
    constexpr uint16_t ValuesAddress = FlagsTableAddress + MaxObjects / 2;

    /// Type octet of a value of one octet (KNX 03_05_01 4.18.3.1.2.1, Type Octet)
    constexpr uint8_t OneOctetType = BYTE_1;

    inline void writeTable(BcuDefault& bcu, const uint16_t address, const std::vector<uint8_t>& table)
    {
        REQUIRE(bcu.writeUserMemory(address, table.data(), table.size()));
    }

    /** Sets the addresses of the association table and the group object table. */
    inline void locateTables(BcuDefault& bcu)
    {
        auto* eepromBcu2 = dynamic_cast<UserEepromBCU2*>(bcu.userEeprom);
        if (eepromBcu2 != nullptr)
        {
            // BCU2: the addresses as the load state machine stores them (propertiesBCU2.cpp, handleAllocAbsTaskSegment)
            REQUIRE(eepromBcu2->setAddrTabAddr(AddressTableAddress));
            REQUIRE(eepromBcu2->setAssocTabAddr(AssociationTableAddress));
            REQUIRE(eepromBcu2->setCommsTabAddr(ObjectTableAddress));
        }
        else
        {
            auto* eepromBcu1 = dynamic_cast<UserEepromBCU1*>(bcu.userEeprom);
            REQUIRE(eepromBcu1 != nullptr);
            REQUIRE(eepromBcu1->setUInt8(eepromBcu1->startAddr() + UserEepromBCU1::assocTabPtrOffset,
                                         AssociationTableAddress - Bcu1PointerOffset));
            REQUIRE(eepromBcu1->setUInt8(eepromBcu1->startAddr() + UserEepromBCU1::commsTabPtrOffset,
                                         ObjectTableAddress - Bcu1PointerOffset));
        }
    }

    /** Address table: length, individual address, group addresses in ascending order (KNX 03_05_01 4.16.3.1). */
    inline void writeAddressTable(BcuDefault& bcu, const uint16_t individualAddress,
                                  const std::vector<uint16_t>& groupAddresses)
    {
        std::vector<uint8_t> table{static_cast<uint8_t>(1 + groupAddresses.size())};
        table.push_back(HIGH_BYTE(individualAddress));
        table.push_back(lowByte(individualAddress));
        for (const uint16_t groupAddress : groupAddresses)
        {
            table.push_back(HIGH_BYTE(groupAddress));
            table.push_back(lowByte(groupAddress));
        }
        writeTable(bcu, AddressTableAddress, table);
    }

    /**
     * Association table with @p associationCount associations (TSAP, ASAP; KNX 03_05_01 4.17.3.1). Only the last
     * one is used, it connects the first group address with @p groupObject. Directly behind the table a stale
     * association connects the same group address with @p staleObject, as left over from a longer table. It is not
     * part of the table, the search stops at its end (KNX 03_05_01 4.17.3.3.2).
     */
    inline void writeAssociationTable(BcuDefault& bcu, const int associationCount, const uint8_t groupObject,
                                      const uint8_t staleObject)
    {
        REQUIRE(associationCount <= MaxAssociations);
        std::vector<uint8_t> table{static_cast<uint8_t>(associationCount)};
        for (int association = 0; association < associationCount - 1; ++association)
        {
            table.push_back(UnusedTsap);
            table.push_back(static_cast<uint8_t>(association));
        }
        table.push_back(FirstConnection);
        table.push_back(groupObject);
        table.push_back(FirstConnection);
        table.push_back(staleObject);
        writeTable(bcu, AssociationTableAddress, table);
    }

    /// A pointer of the group object table, high octet first like the default of ComObjects (com_objects.cpp, le_ptr)
    template<class ComConfigType>
    void appendPointer(std::vector<uint8_t>& table, const uint16_t address)
    {
        if (sizeof(typename ComConfigType::DataPtrType) > 1)
        {
            table.push_back(HIGH_BYTE(address));
        }
        table.push_back(lowByte(address));
    }

    /**
     * Group object table: number of objects, pointer to the RAM flags table, then per object the pointer to its
     * value in the user RAM, the config octet and the type octet (KNX 03_05_01 4.18.3.1 and 4.18.4.1). The pointers
     * have one octet in BCU1 and two octets in the BCU2 of the sblib (typesBCU1.h and typesBCU2.h, DataPtrType).
     */
    template<class ComConfigType>
    void writeObjectTable(BcuDefault& bcu, const std::vector<uint8_t>& configOctets)
    {
        REQUIRE(configOctets.size() <= MaxObjects);
        std::vector<uint8_t> table{static_cast<uint8_t>(configOctets.size())};
        appendPointer<ComConfigType>(table, FlagsTableAddress);
        for (size_t groupObject = 0; groupObject < configOctets.size(); ++groupObject)
        {
            appendPointer<ComConfigType>(table, ValuesAddress + groupObject);
            table.push_back(configOctets[groupObject]);
            table.push_back(OneOctetType);
        }
        writeTable(bcu, ObjectTableAddress, table);
        writeTable(bcu, FlagsTableAddress, std::vector<uint8_t>(MaxObjects / 2, 0));
        writeTable(bcu, ValuesAddress, std::vector<uint8_t>(MaxObjects, 0));
    }

    /** Group object table of the BCU1 or of the BCU2, see @ref writeObjectTable */
    inline void writeObjectTable(BcuDefault& bcu, const std::vector<uint8_t>& configOctets)
    {
        if (dynamic_cast<UserEepromBCU2*>(bcu.userEeprom) != nullptr)
        {
            writeObjectTable<ComConfigBCU2>(bcu, configOctets);
        }
        else
        {
            writeObjectTable<ComConfigBCU1>(bcu, configOctets);
        }
    }
} // namespace comObjectsTables

#endif /* TEST_LIB_TEST_CASES_COM_OBJECTS_TABLES_H_ */
