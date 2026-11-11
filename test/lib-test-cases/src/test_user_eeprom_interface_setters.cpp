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
    /// Expected byte of a setter: offset relative to startAddr() and value
    struct ExpectedByte
    {
        uint32_t offset; //!< Offset relative to startAddr()
        uint8_t value;   //!< Expected value
    };

    /**
     * Offsets of the fields relative to startAddr(), the same for all masks. The values are copied from the
     * private constants in userEepromBCU1.h (appPeiTypeOffset ... addrTabOffset), so a wrong offset in a derived
     * class is found.
     */
    constexpr uint32_t AppPeiTypeOffset = 0x09;
    constexpr uint32_t ManufacturerHOffset = 0x03;
    constexpr uint32_t ManufacturerLOffset = 0x04;
    constexpr uint32_t DeviceTypeHOffset = 0x05;
    constexpr uint32_t DeviceTypeLOffset = 0x06;
    constexpr uint32_t VersionOffset = 0x07;
    constexpr uint32_t PortADDROffset = 0x0c;
    constexpr uint32_t RunErrorOffset = 0x0d;
    constexpr uint32_t AddrTabOffset = 0x17; //!< Own address, high byte first

    /// One setter, called once through the UserEepromBCU1 implementation (not virtual) and once through the interface
    template<class T>
    struct SetterCase
    {
        const char* name;                         //!< Name of the setter
        bool (*viaConcrete)(T& eeprom);           //!< Non-virtual call of the UserEepromBCU1 implementation
        bool (*viaInterface)(UserEeprom* eeprom); //!< Virtual call through the interface
        std::vector<ExpectedByte> expected;       //!< The only bytes the setter changes
    };

    template<class T>
    std::vector<SetterCase<T>> setterCases()
    {
        return {
                {"setAppPeiType",
                 [](T& e) { return e.UserEepromBCU1::setAppPeiType(0x5A); },
                 [](UserEeprom* e) { return e->setAppPeiType(0x5A); },
                 {{AppPeiTypeOffset, 0x5A}}},
                {"setManufacturerH",
                 [](T& e) { return e.UserEepromBCU1::setManufacturerH(0x12); },
                 [](UserEeprom* e) { return e->setManufacturerH(0x12); },
                 {{ManufacturerHOffset, 0x12}}},
                {"setManufacturerL",
                 [](T& e) { return e.UserEepromBCU1::setManufacturerL(0x34); },
                 [](UserEeprom* e) { return e->setManufacturerL(0x34); },
                 {{ManufacturerLOffset, 0x34}}},
                {"setDeviceTypeH",
                 [](T& e) { return e.UserEepromBCU1::setDeviceTypeH(0x56); },
                 [](UserEeprom* e) { return e->setDeviceTypeH(0x56); },
                 {{DeviceTypeHOffset, 0x56}}},
                {"setDeviceTypeL",
                 [](T& e) { return e.UserEepromBCU1::setDeviceTypeL(0x78); },
                 [](UserEeprom* e) { return e->setDeviceTypeL(0x78); },
                 {{DeviceTypeLOffset, 0x78}}},
                {"setVersion",
                 [](T& e) { return e.UserEepromBCU1::setVersion(0x9A); },
                 [](UserEeprom* e) { return e->setVersion(0x9A); },
                 {{VersionOffset, 0x9A}}},
                {"setPortADDR",
                 [](T& e) { return e.UserEepromBCU1::setPortADDR(0xBC); },
                 [](UserEeprom* e) { return e->setPortADDR(0xBC); },
                 {{PortADDROffset, 0xBC}}},
                {"setRunError",
                 [](T& e) { return e.UserEepromBCU1::setRunError(0xDE); },
                 [](UserEeprom* e) { return e->setRunError(0xDE); },
                 {{RunErrorOffset, 0xDE}}},
                {"setOwnAddressInAddrTable",
                 [](T& e) { return e.UserEepromBCU1::setOwnAddressInAddrTable(0x11C3); },
                 [](UserEeprom* e) { return e->setOwnAddressInAddrTable(0x11C3); },
                 {{AddrTabOffset, 0x11}, {AddrTabOffset + 1, 0xC3}}},
        };
    }

    /// Check that the EEPROM equals @p before except for the @p expected bytes
    void checkOnlyExpectedBytes(const UserEeprom& eeprom, const std::vector<uint8_t>& before,
                                const std::vector<ExpectedByte>& expected)
    {
        for (uint32_t offset = 0; offset < eeprom.size(); offset++)
        {
            uint32_t expectedValue = before[offset];
            for (const auto& byte: expected)
            {
                if (byte.offset == offset)
                {
                    expectedValue = byte.value;
                }
            }
            INFO("offset 0x" << std::hex << offset);
            CHECK(static_cast<uint32_t>(eeprom[eeprom.startAddr() + offset]) == expectedValue);
        }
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
        for (const auto& byte: setter.expected)
        {
            REQUIRE(before[byte.offset] != byte.value); // the setter really writes
        }
        concrete.modified(false);
        other.modified(false);

        const bool concreteResult = setter.viaConcrete(concrete);
        const bool interfaceResult = setter.viaInterface(viaInterface);

        CHECK(concreteResult);
        CHECK(interfaceResult == concreteResult);
        checkOnlyExpectedBytes(concrete, before, setter.expected);
        checkOnlyExpectedBytes(other, before, setter.expected);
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
