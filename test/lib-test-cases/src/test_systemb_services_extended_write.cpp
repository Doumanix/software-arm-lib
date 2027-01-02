/*
 * Tests of SystemBServices: A_PropertyExtValue_WriteCon (KNX 03_03_07 v02.01.01 3.4.5.2), A_PropertyExtValue_WriteUnCon
 * (3.4.5.3) and A_PropertyExtValue_InfoReport (3.4.5.4) with the cases of 08_TSSJ v1.11 4.2, 4.3 and 4.4. The
 * requests and responses are APDUs from the TPCI octet on, as in the telegrams of the TSSJ. Built with the CMake
 * option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    // PID_MAX_RETRY_COUNT: busy_retry in bit 6..4, nak_retry in bit 2..0 (KNX 03_05_01 v01.10.01 4.3.7)
    constexpr uint8_t MAX_RETRY_BUSY_Pos = 4;
    constexpr uint8_t MAX_RETRY_BUSY = 2;
    constexpr uint8_t MAX_RETRY_NAK = 3;
    constexpr uint8_t MAX_RETRY_VALUE = (MAX_RETRY_BUSY << MAX_RETRY_BUSY_Pos) | MAX_RETRY_NAK;

    constexpr uint8_t SERIAL_NUMBER[KNX_SERIAL_NUMBER_LENGTH] = {0x00, 0x4C, 0x11, 0x22, 0x33, 0x44};

    /** Stores the serial number of the test, which a request that is refused must not change */
    void storeSerialNumber(ExtendedFixture& f)
    {
        REQUIRE(f.store.write(START + SERIAL_NUMBER_OFFSET, SERIAL_NUMBER, sizeof(SERIAL_NUMBER)));
    }

    /** @return true if a read of PID_SERIAL_NUMBER (0Bh) gives the serial number of storeSerialNumber() */
    bool serialNumberUnchanged(ExtendedFixture& f)
    {
        const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x01, 0x00, 0x01};
        REQUIRE(f.request(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, lengthOf(sizeof(read))) ==
                SystemBServiceResult::Response);
        return memcmp(f.response + PROPERTY_EXT_DATA_OFFSET, SERIAL_NUMBER, sizeof(SERIAL_NUMBER)) == 0;
    }

    /** @return the response to a read of the PID_PROGMODE of the device object, the answer of the TSSJ 4.2.1 (3) */
    bool programmingModeSet(ExtendedFixture& f)
    {
        const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01};
        REQUIRE(f.request(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, lengthOf(sizeof(read))) ==
                SystemBServiceResult::Response);
        return f.response[PROPERTY_EXT_DATA_OFFSET] == 0x01;
    }
} // namespace

// TSSJ 4.2.1: PID_PROGMODE (0036h) of the device object, one element of one octet; the response repeats the address
// and the start index and has nr_of_elem 1 and the Return Code E_SUCCESS (00h). The read gives the value written.
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to a data property", "[systemb][services][ext]")
{
    ExtendedFixture f;
    REQUIRE_FALSE(programmingModeSet(f));

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(programmingModeSet(f));
}

// TSSJ 4.2.1: a PDT_CONTROL property takes the 10 octets of a load event; PID_RUN_STATE_CONTROL (0006h) of the
// application program object (type 3). Figure 55 of 3.4.5.5 names PDT_CONTROL as a data type conflict, the TSSJ
// expects E_SUCCESS
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to a PDT_CONTROL property", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x01,
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);
}

// TSSJ 4.2.2: the types 000Fh and 8000h are not there, E_ADDRESS_VOID (FDh) with nr_of_elem 0; nothing is written
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to an object type that is not there",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t writeLow[] = {0x01, 0xCE, 0x00, 0x0F, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t voidLow[] = {0x01, 0xCF, 0x00, 0x0F, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeLow, voidLow);

    const uint8_t writeHigh[] = {0x01, 0xCE, 0x80, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t voidHigh[] = {0x01, 0xCF, 0x80, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeHigh, voidHigh);

    CHECK_FALSE(programmingModeSet(f));
}

// TSSJ 4.2.3: the instances 0000h, 0002h and 0800h of the device object are not there
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to an object instance that is not there",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write0[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x00, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t void0[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write0, void0);

    const uint8_t write2[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x20, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t void2[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x20, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write2, void2);

    const uint8_t write0800[] = {0x01, 0xCE, 0x00, 0x00, 0x80, 0x00, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t void0800[] = {0x01, 0xCF, 0x00, 0x00, 0x80, 0x00, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write0800, void0800);

    CHECK_FALSE(programmingModeSet(f));
}

// TSSJ 4.2.4: the property ids 0003h, 0800h and 080Ch are not in the device object. 080Ch must not be taken for
// 0Ch (PID_MANUFACTURER_ID), the id has 12 bit; the property id 0Ch is the last octet only
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to a property that is not there", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write03[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x03, 0x01, 0x00, 0x01, 0x01};
    const uint8_t void03[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x03, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write03, void03);

    const uint8_t write0800[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x18, 0x00, 0x01, 0x00, 0x01, 0x10};
    const uint8_t void0800[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write0800, void0800);

    const uint8_t write080C[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x18, 0x0C, 0x01, 0x00, 0x01, 0x10};
    const uint8_t void080C[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x18, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write080C, void080C);

    // 0136h must not be taken for PID_PROGMODE (36h)
    const uint8_t write0136[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x11, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t void0136[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x11, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write0136, void0136);

    CHECK_FALSE(programmingModeSet(f));
}

// TSSJ 4.2.5: nr_of_elem 0 is E_ADDRESS_VOID, a request without data
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon with no element", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);
}

// TSSJ 4.2.6: two elements of PID_PROGMODE, which has one
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon with too many elements", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x02, 0x00, 0x01, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);
}

// TSSJ 4.2.7: the start index 0 is the current number of elements, 2 octets; 3 octets are E_DATA_TYPE_CONFLICT (FEh)
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon at the start index 0 with 3 octets",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x00, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);
}

// TSSJ 4.2.8: the start index 2 of PID_PROGMODE, which has one element
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon with a start index that is too big",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x02, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x02, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);
}

// TSSJ 4.2.9: PID_SERIAL_NUMBER (000Bh) is read only, E_ACCESS_READ_ONLY (FBh)
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to a read only property", "[systemb][services][ext]")
{
    ExtendedFixture f;
    storeSerialNumber(f);

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x01, 0x00, 0x01,
                             0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, 0x00, 0x01, 0xFB};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(serialNumberUnchanged(f));
}

// TSSJ 4.2.10: 3 octets for PID_PROGMODE (one octet), 9 and 11 octets for PID_RUN_STATE_CONTROL (PDT_CONTROL, 10
// octets) are E_DATA_TYPE_CONFLICT (FEh)
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon with data of the wrong length", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t progmode[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00};
    const uint8_t progmodeConflict[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, progmode, progmodeConflict);

    const uint8_t control9[] = {0x01, 0xCE, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x01,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t controlConflict[] = {0x01, 0xCF, 0x00, 0x03, 0x00, 0x10, 0x06, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, control9, controlConflict);

    const uint8_t control11[] = {0x01, 0xCE, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x01,
                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, control11, controlConflict);

    CHECK_FALSE(programmingModeSet(f));
}

// TSSJ 4.2.12: PID 201 of the user object accepts 1 to 254 but not 128: 0 is E_DATA_MIN (F6h), 255 E_DATA_MAX (F7h),
// 128 E_DATA_VOID (F8h); the value stays
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon with a value out of range", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t writeMin[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, RANGE_MIN};
    const uint8_t okMin[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeMin, okMin);

    const uint8_t writeBelow[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, RANGE_MIN - 1};
    const uint8_t belowMin[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x01, 0xF6};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeBelow, belowMin);
    CHECK(f.firstHandler.range == RANGE_MIN);

    const uint8_t writeMax[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, RANGE_MAX};
    const uint8_t okMax[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeMax, okMax);

    const uint8_t writeAbove[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, RANGE_MAX + 1};
    const uint8_t aboveMax[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x01, 0xF7};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeAbove, aboveMax);
    CHECK(f.firstHandler.range == RANGE_MAX);

    const uint8_t writeVoid[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x01, RANGE_VOID};
    const uint8_t voidValue[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x01, 0xF8};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, writeVoid, voidValue);
    CHECK(f.firstHandler.range == RANGE_MAX);
}

// 3.4.5.1 Figure 49: the start index has 16 bit, the high octet first. The write to element 258 of PID_LONG_TABLE
// (0038h, 300 elements) reaches the handler with the start index 0102h, not with 02h or 0100h
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon with a start index above 255", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x02, 0x42};
    const uint8_t expected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x02, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.firstHandler.lastStart == 0x0102);
    CHECK(f.firstHandler.range == 0x42);

    const uint8_t beyond[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x2D, 0x42};
    const uint8_t beyondExpected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x00, 0x01, 0x2D, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, beyond, beyondExpected);
    CHECK(f.firstHandler.writes == 1);
}

// 3.4.5.1 Error and exception handling: the element 0 is written as one element of 2 octets. A handler that takes
// the number of elements answers E_SUCCESS with nr_of_elem 1; the request reaches it with start index 0 and 2 octets
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to the element 0 that the handler accepts",
          "[systemb][services][ext]")
{
    ExtendedFixture f;
    f.firstHandler.acceptElementZero = true;

    const uint8_t write[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x00, 0x00, 0x05};
    const uint8_t expected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.firstHandler.writes == 1);
    CHECK(f.firstHandler.lastStart == 0);
    CHECK(f.firstHandler.lastDataLength == 2);
}

// a type without a size (PDT_VARIABLE_LENGTH) has no length to check: the service passes the data on
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to a property without a fixed size", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_VARIABLE, 0x01, 0x00, 0x01, 0x42};
    const uint8_t expected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_VARIABLE, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.firstHandler.lastDataLength == 1);
    CHECK(f.firstHandler.range == 0x42);
}

// what a write to PID_MAX_RETRY_COUNT of the device object does for A_PropertyValue_Write: the host gets busy_retry and
// nak_retry (KNX 03_05_01 v01.10.01 4.3.7), here by the extended service
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to PID_MAX_RETRY_COUNT", "[systemb][services][ext]")
{
    ExtendedFixture f;
    f.services.begin();
    const int before = f.host.maxRetryUpdates;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x34, 0x01, 0x00, 0x01, MAX_RETRY_VALUE};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x34, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.host.maxRetryUpdates == before + 1);
    CHECK(f.host.maxRetryBusy == MAX_RETRY_BUSY);
    CHECK(f.host.maxRetryNak == MAX_RETRY_NAK);
}

// a write to PID_MAX_RETRY_COUNT that fails (2 octets for one element) does not go to the host
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to PID_MAX_RETRY_COUNT with data of the wrong length",
          "[systemb][services][ext]")
{
    ExtendedFixture f;
    f.services.begin();
    const int before = f.host.maxRetryUpdates;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x34, 0x01, 0x00, 0x01, MAX_RETRY_VALUE, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x34, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.host.maxRetryUpdates == before);
}

// 3.4.5.2 Figure 51: the request has 10 octets from the TPCI octet on without data; a shorter one is ignored
TEST_CASE("SystemBServices ignores an A_PropertyExtValue_WriteCon that is too short", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, lengthOf(sizeof(write))) ==
          SystemBServiceResult::NoResponse);
}

// TSSJ 4.3.1: A_PropertyExtValue_WriteUnCon writes and is not answered
TEST_CASE("SystemBServices A_PropertyExtValue_WriteUnCon writes without a response", "[systemb][services][ext]")
{
    ExtendedFixture f;
    REQUIRE_FALSE(programmingModeSet(f));

    const uint8_t write[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write, lengthOf(sizeof(write))) ==
          SystemBServiceResult::NoResponse);
    CHECK(programmingModeSet(f));

    const uint8_t writeOff[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x00};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, writeOff, lengthOf(sizeof(writeOff))) ==
          SystemBServiceResult::NoResponse);
    CHECK_FALSE(programmingModeSet(f));
}

// TSSJ 4.3.2 to 4.3.10: a request with a fault is ignored, without a response and without a write. Each request
// writes the value 1 to PID_PROGMODE (4.3.9: PID_SERIAL_NUMBER, 4.3.10: PID_PROGMODE with 2 octets); the first
// check is the request, the second the value that stays
TEST_CASE("SystemBServices A_PropertyExtValue_WriteUnCon with a fault is ignored", "[systemb][services][ext]")
{
    ExtendedFixture f;
    storeSerialNumber(f);

    // 4.3.2: the types 000Fh and 8000h
    const uint8_t type000F[] = {0x01, 0xD0, 0x00, 0x0F, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t type8000[] = {0x01, 0xD0, 0x80, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    // 4.3.3: the instances 0000h, 0002h and 0800h
    const uint8_t instance0[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x00, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t instance2[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x20, 0x36, 0x01, 0x00, 0x01, 0x01};
    const uint8_t instance0800[] = {0x01, 0xD0, 0x00, 0x00, 0x80, 0x00, 0x36, 0x01, 0x00, 0x01, 0x01};
    // 4.3.4: the property ids 0003h, 0800h and 080Ch
    const uint8_t pid03[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x03, 0x01, 0x00, 0x01, 0x01};
    const uint8_t pid0800[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x18, 0x00, 0x01, 0x00, 0x01, 0x01};
    const uint8_t pid080C[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x18, 0x0C, 0x01, 0x00, 0x01, 0x01};
    // 4.3.5 no element, 4.3.6 two elements, 4.3.7 the start index 0 with 3 octets, 4.3.8 the start index 2
    const uint8_t noElement[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01, 0x01};
    const uint8_t twoElements[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x02, 0x00, 0x01, 0x01, 0x01};
    const uint8_t startZero[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x00, 0x01, 0x01, 0x01};
    const uint8_t startTwo[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x02, 0x01};
    // 4.3.9 the read only PID_SERIAL_NUMBER, 4.3.10 two octets for one element
    const uint8_t readOnly[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x01, 0x00, 0x01,
                                0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    const uint8_t conflict[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01, 0x01};

    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, type000F, lengthOf(sizeof(type000F))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, type8000, lengthOf(sizeof(type8000))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, instance0, lengthOf(sizeof(instance0))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, instance2, lengthOf(sizeof(instance2))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, instance0800, lengthOf(sizeof(instance0800))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, pid03, lengthOf(sizeof(pid03))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, pid0800, lengthOf(sizeof(pid0800))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, pid080C, lengthOf(sizeof(pid080C))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, noElement, lengthOf(sizeof(noElement))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, twoElements, lengthOf(sizeof(twoElements))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, startZero, lengthOf(sizeof(startZero))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, startTwo, lengthOf(sizeof(startTwo))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, readOnly, lengthOf(sizeof(readOnly))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, conflict, lengthOf(sizeof(conflict))) ==
          SystemBServiceResult::NoResponse);

    CHECK_FALSE(programmingModeSet(f));
    CHECK(serialNumberUnchanged(f));
}

// the write of A_PropertyExtValue_WriteUnCon has the effects of the confirmed one: PID_MAX_RETRY_COUNT goes to the host
TEST_CASE("SystemBServices A_PropertyExtValue_WriteUnCon to PID_MAX_RETRY_COUNT", "[systemb][services][ext]")
{
    ExtendedFixture f;
    f.services.begin();
    const int before = f.host.maxRetryUpdates;

    const uint8_t write[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x34, 0x01, 0x00, 0x01, MAX_RETRY_VALUE};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write, lengthOf(sizeof(write))) ==
          SystemBServiceResult::NoResponse);

    CHECK(f.host.maxRetryUpdates == before + 1);
    CHECK(f.host.maxRetryBusy == MAX_RETRY_BUSY);
    CHECK(f.host.maxRetryNak == MAX_RETRY_NAK);
}

// 3.4.5.3 Figure 53: a request without the start index low is ignored
TEST_CASE("SystemBServices ignores an A_PropertyExtValue_WriteUnCon that is too short", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write, lengthOf(sizeof(write))) ==
          SystemBServiceResult::NoResponse);
}

// TSSJ 4.4.1 to 4.4.10, 3.4.5.4: A_PropertyExtValue_InfoReport is ignored, a correct one and one that would be refused
// as a write (the read only PID_SERIAL_NUMBER); the properties keep their values. The faults of 4.4.2 to 4.4.8 and
// 4.4.10 end in the same branch, the service is not served, so one request stands for them
TEST_CASE("SystemBServices ignores A_PropertyExtValue_InfoReport", "[systemb][services][ext]")
{
    ExtendedFixture f;
    storeSerialNumber(f);

    const uint8_t correct[] = {0x01, 0xD1, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU, correct, lengthOf(sizeof(correct))) ==
          SystemBServiceResult::NoResponse);
    CHECK_FALSE(programmingModeSet(f));

    const uint8_t readOnly[] = {0x01, 0xD1, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x01, 0x00, 0x01,
                                0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU, readOnly, lengthOf(sizeof(readOnly))) ==
          SystemBServiceResult::NoResponse);
    CHECK(serialNumberUnchanged(f));

    const uint8_t tooShort[] = {0x01, 0xD1};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU, tooShort, lengthOf(sizeof(tooShort))) ==
          SystemBServiceResult::NoResponse);
}

// a run event Restart (03_05_01 v01.10.01 4.24.2.3.2 Table 96) at PID_RUN_STATE_CONTROL (06h) of the application
// program object (type 0003h) restarts a loaded device, like the same event of A_PropertyValue_Write
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon of a run event restarts a loaded application",
          "[systemb][services][ext]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x01, RUN_EVENT_RESTART,
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.host.restarts == 1);
    CHECK(f.host.restartType == RestartType::Basic);
}

// Figure 55 (3.4.5.5): the element 0 (the start index 0) is written with nr_of_elem 1 only. No element is
// E_ADDRESS_VOID (FDh); 1 element is left to the handler of the property, PID_RANGE (C9h) refuses the 2 octets of the
// number of elements with E_DATA_MIN (F6h); 2 elements are E_DATA_TYPE_CONFLICT (FEh) without a call of the handler,
// also with the 4 octets that fit 2 elements of 2 octets
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon at the start index 0 with 0, 1 and 2 elements",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t none[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t noneExpected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x00, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, none, noneExpected);
    CHECK(f.firstHandler.writes == 0);

    const uint8_t one[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t oneExpected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x00, 0xF6};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, one, oneExpected);
    CHECK(f.firstHandler.writes == 1);

    const uint8_t two[] = {0x01, 0xCE, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t twoExpected[] = {0x01, 0xCF, 0xC3, 0x51, 0x00, 0x10, PID_RANGE, 0x00, 0x00, 0x00, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, two, twoExpected);
    CHECK(f.firstHandler.writes == 1);
}
