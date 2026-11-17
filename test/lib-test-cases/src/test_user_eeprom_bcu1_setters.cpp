/*
 * Tests for the non-virtual setters of the 8 bit system fields of UserEepromBCU1: each one writes its value at the
 * address of its field, changes no other byte and marks the user EEPROM as modified only if the byte changes.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/userEepromBCU1.h>
#include <sblib/eib/userEepromMASK0701.h>
#include <iap_emu.h>
#include <cstdint>
#include <cstring>
#include <vector>
#include <catch.hpp>

namespace
{
    /// One setter with the getter of the same field
    template<class T>
    struct FieldCase
    {
        const char* name;                      //!< Name of the setter
        uint32_t offset;                       //!< Offset of the field relative to startAddr(), from userEepromBCU1.h
        bool (*set)(T& eeprom, uint8_t value); //!< Non-virtual call of the setter
        uint8_t (*get)(const T& eeprom);       //!< The getter of the field
    };

    template<class T>
    std::vector<FieldCase<T>> fieldCases()
    {
        return {
                {"setOptionReg", 0x00, [](T& e, uint8_t v) { return e.setOptionReg(v); },
                 [](const T& e) { return e.optionReg(); }},
                {"setManuDataH", 0x01, [](T& e, uint8_t v) { return e.setManuDataH(v); },
                 [](const T& e) { return e.manuDataH(); }},
                {"setManuDataL", 0x02, [](T& e, uint8_t v) { return e.setManuDataL(v); },
                 [](const T& e) { return e.manuDataL(); }},
                {"setCheckLimit", 0x08, [](T& e, uint8_t v) { return e.setCheckLimit(v); },
                 [](const T& e) { return e.checkLimit(); }},
                {"setSyncRate", 0x0a, [](T& e, uint8_t v) { return e.setSyncRate(v); },
                 [](const T& e) { return e.syncRate(); }},
                {"setPortCDDR", 0x0b, [](T& e, uint8_t v) { return e.setPortCDDR(v); },
                 [](const T& e) { return e.portCDDR(); }},
                {"setRouteCnt", 0x0e, [](T& e, uint8_t v) { return e.setRouteCnt(v); },
                 [](const T& e) { return e.routeCnt(); }},
                {"setMaxRetransmit", 0x0f, [](T& e, uint8_t v) { return e.setMaxRetransmit(v); },
                 [](const T& e) { return e.maxRetransmit(); }},
                {"setConfDesc", 0x10, [](T& e, uint8_t v) { return e.setConfDesc(v); },
                 [](const T& e) { return e.confDesc(); }},
                {"setAssocTabPtr", 0x11, [](T& e, uint8_t v) { return e.setAssocTabPtr(v); },
                 [](const T& e) { return e.assocTabPtr(); }},
                {"setCommsTabPtr", 0x12, [](T& e, uint8_t v) { return e.setCommsTabPtr(v); },
                 [](const T& e) { return e.commsTabPtr(); }},
                {"setUsrInitPtr", 0x13, [](T& e, uint8_t v) { return e.setUsrInitPtr(v); },
                 [](const T& e) { return e.usrInitPtr(); }},
                {"setUsrProgPtr", 0x14, [](T& e, uint8_t v) { return e.setUsrProgPtr(v); },
                 [](const T& e) { return e.usrProgPtr(); }},
                {"setAddrTabSize", 0x16, [](T& e, uint8_t v) { return e.setAddrTabSize(v); },
                 [](const T& e) { return e.addrTabSize(); }},
        };
    }
} // namespace

TEMPLATE_TEST_CASE("User EEPROM setters of the 8 bit system fields write their field only", "[eeprom-setters]",
                   UserEepromBCU1, UserEepromMASK0701)
{
    IAP_Init_Flash(0xff);
    TestType eeprom;
    const uint32_t size = eeprom.size();
    std::vector<uint8_t> before(size);
    uint8_t value = 0x51;

    for (const auto& field: fieldCases<TestType>())
    {
        INFO(field.name);
        value++;
        std::memcpy(before.data(), eeprom.userEepromData, size);
        REQUIRE(before[field.offset] != value); // the setter really writes
        eeprom.modified(false);

        CHECK(field.set(eeprom, value));
        CHECK(field.get(eeprom) == value);
        CHECK(eeprom[eeprom.startAddr() + field.offset] == value);
        before[field.offset] = value;
        CHECK(std::memcmp(eeprom.userEepromData, before.data(), size) == 0);
        CHECK(eeprom.isModified());

        // The same value again changes nothing and doesn't mark the user EEPROM as modified
        eeprom.modified(false);
        CHECK(field.set(eeprom, value));
        CHECK(std::memcmp(eeprom.userEepromData, before.data(), size) == 0);
        CHECK_FALSE(eeprom.isModified());
    }

    delete[] eeprom.userEepromData;
}
