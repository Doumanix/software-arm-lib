/*
 * Tests for the setters of the user EEPROM interface: a call through UserEeprom* behaves like the call through
 * the concrete type of every mask.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/userEeprom.h>
#include <sblib/eib/userEepromBCU1.h>
#include <sblib/eib/userEepromBCU2.h>
#include <sblib/eib/userEepromMASK0701.h>
#include <sblib/eib/userEepromMASK0705.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <iap_emu.h>
#include <cstdint>
#include <cstring>
#include <vector>
#include <catch.hpp>

namespace
{
    /// One setter, called once through the concrete type and once through the interface
    template<class T>
    struct SetterCase
    {
        const char* name;                         //!< Name of the setter
        bool (*viaConcrete)(T& eeprom);           //!< Call through the concrete type
        bool (*viaInterface)(UserEeprom* eeprom); //!< Call through the interface
    };

    template<class T>
    std::vector<SetterCase<T>> setterCases()
    {
        return {
                {"setAppPeiType", [](T& e) { return e.setAppPeiType(0x5A); },
                 [](UserEeprom* e) { return e->setAppPeiType(0x5A); }},
                {"setManufacturerH", [](T& e) { return e.setManufacturerH(0x12); },
                 [](UserEeprom* e) { return e->setManufacturerH(0x12); }},
                {"setManufacturerL", [](T& e) { return e.setManufacturerL(0x34); },
                 [](UserEeprom* e) { return e->setManufacturerL(0x34); }},
                {"setDeviceTypeH", [](T& e) { return e.setDeviceTypeH(0x56); },
                 [](UserEeprom* e) { return e->setDeviceTypeH(0x56); }},
                {"setDeviceTypeL", [](T& e) { return e.setDeviceTypeL(0x78); },
                 [](UserEeprom* e) { return e->setDeviceTypeL(0x78); }},
                {"setVersion", [](T& e) { return e.setVersion(0x9A); },
                 [](UserEeprom* e) { return e->setVersion(0x9A); }},
                {"setPortADDR", [](T& e) { return e.setPortADDR(0xBC); },
                 [](UserEeprom* e) { return e->setPortADDR(0xBC); }},
                {"setRunError", [](T& e) { return e.setRunError(0xDE); },
                 [](UserEeprom* e) { return e->setRunError(0xDE); }},
                {"setOwnAddressInAddrTable", [](T& e) { return e.setOwnAddressInAddrTable(0x11C3); },
                 [](UserEeprom* e) { return e->setOwnAddressInAddrTable(0x11C3); }},
        };
    }
} // namespace

TEMPLATE_TEST_CASE("User EEPROM setters through the interface are equal to the concrete type", "[eeprom-setters]",
                   UserEepromBCU1, UserEepromBCU2, UserEepromMASK0701, UserEepromMASK0705, UserEepromSYSTEMB)
{
    IAP_Init_Flash(0xff);
    TestType concrete;
    TestType other;
    UserEeprom* viaInterface = &other;

    REQUIRE(concrete.size() == other.size());
    const uint32_t size = concrete.size();
    REQUIRE(std::memcmp(concrete.userEepromData, other.userEepromData, size) == 0);
    std::vector<uint8_t> before(size);

    for (const auto& setter: setterCases<TestType>())
    {
        INFO(setter.name);
        std::memcpy(before.data(), concrete.userEepromData, size);
        concrete.modified(false);
        other.modified(false);

        const bool concreteResult = setter.viaConcrete(concrete);
        const bool interfaceResult = setter.viaInterface(viaInterface);

        CHECK(concreteResult);
        CHECK(interfaceResult == concreteResult);
        CHECK(std::memcmp(other.userEepromData, concrete.userEepromData, size) == 0);
        CHECK(std::memcmp(before.data(), concrete.userEepromData, size) != 0); // the setter really writes
        CHECK(concrete.isModified());
        CHECK(other.isModified() == concrete.isModified());

        // The same value again changes nothing, both stay unmodified
        concrete.modified(false);
        other.modified(false);
        CHECK(setter.viaInterface(viaInterface) == setter.viaConcrete(concrete));
        CHECK(std::memcmp(other.userEepromData, concrete.userEepromData, size) == 0);
        CHECK_FALSE(concrete.isModified());
        CHECK(other.isModified() == concrete.isModified());
    }

    delete[] concrete.userEepromData;
    delete[] other.userEepromData;
}
