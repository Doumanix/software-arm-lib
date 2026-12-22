/*
 * Characterization tests of sending group telegrams with a MASK0705 configuration
 *
 * Holds the current behavior of ComObjects::sendNextGroupTelegram() with the tables of a MASK0705 download: the
 * destination of a group write and group read, the transmission flags, other objects of the same group address, the
 * objects that are not sent and the scan order of pending objects. The tests document the current behavior, even where
 * it looks wrong.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0705_fixture.h"
#include "mask07xx_test_helpers.h"

#include <sblib/eib/apci.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/eib/knx_npdu.h>

using F = Mask0705Fixture;
using Data = std::vector<uint8_t>;
using namespace mask07xx;

TEST_CASE("MASK0705 sending of group telegrams", "[comobjects][mask0705][no_eeprom_pointer]")
{
    F f;
    f.downloadTables();
    REQUIRE(f.bcu->applicationRunning());
    startBus(f);
    ComObjects* com = f.bcu->comObjects;

    SECTION("nothing to send")
    {
        REQUIRE_FALSE(com->sendNextGroupTelegram());
        REQUIRE(sending(f).empty());
    }

    SECTION("objectWrite sends a group write to the first associated group address")
    {
        com->objectWrite(1, 0x42);
        REQUIRE(flags(f, 1) == COMFLAG_TRANSREQ);
        REQUIRE(com->sendNextGroupTelegram());
        const Data telegram = sending(f);
        REQUIRE(destination(telegram) == F::GROUP_ADDRESS_1);
        REQUIRE(apci(telegram) == APCI_GROUP_VALUE_WRITE_PDU);
        REQUIRE(telegram[8] == 0x42);
        finishSending(f);
        // the transmission status is cleared, but the error bit is set (status check is commented out in the code)
        REQUIRE(flags(f, 1) == COMFLAG_ERROR);
    }

    SECTION("the sent value does not update other objects with the same group address and another size")
    {
        com->objectWrite(1, 0x42); // 1 byte; object 3 on the same group address has 2 bytes
        REQUIRE(com->sendNextGroupTelegram());
        finishSending(f);
        REQUIRE((flags(f, 3) & COMFLAG_UPDATE) == 0);
        REQUIRE(com->objectRead(3) == 0); // a value of another size is rejected
    }

    SECTION("the sent value updates another object of the same size with the same group address")
    {
        // group address 1 -> objects 2 (entry 1) and 3 (entry 3), both 2 bytes
        f.memoryWrite(F::ASSOC_TABLE + 1, {1, 2, 2, 2, 1, 3});
        com->objectWrite(2, 0x1234);
        REQUIRE(com->sendNextGroupTelegram());
        REQUIRE(destination(sending(f)) == F::GROUP_ADDRESS_1);
        REQUIRE(com->objectRead(3) == 0x1234);
        REQUIRE(flags(f, 3) == COMFLAG_UPDATE);
        REQUIRE(com->objectRead(2) == 0x1234);
        REQUIRE((flags(f, 2) & COMFLAG_UPDATE) == 0); // the sending object is not updated by its own value
        finishSending(f);
    }

    SECTION("requestObjectRead sends a group read")
    {
        com->requestObjectRead(2);
        REQUIRE(com->sendNextGroupTelegram());
        const Data telegram = sending(f);
        REQUIRE(destination(telegram) == F::GROUP_ADDRESS_2);
        REQUIRE(apci(telegram) == APCI_GROUP_VALUE_READ_PDU);
        finishSending(f);
    }

    SECTION("an object without group address is not sent and stays requested")
    {
        com->objectWrite(0, 1);
        REQUIRE_FALSE(com->sendNextGroupTelegram());
        REQUIRE(sending(f).empty());
        REQUIRE(flags(f, 0) == COMFLAG_TRANSREQ);
    }

    SECTION("an object without communication enable is not sent")
    {
        // config byte of object 2: table + 1 count + 2 flags pointer + 4 per object, data pointer 2 bytes before
        f.memoryWrite(F::COM_TABLE + 3 + 2 * 4 + 2, {COMCONF_READ | COMCONF_WRITE | COMCONF_TRANS});
        com->objectWrite(2, 0x1234);
        REQUIRE_FALSE(com->sendNextGroupTelegram());
        REQUIRE(flags(f, 2) == COMFLAG_TRANSREQ);
    }

    SECTION("pending objects are sent one per call, the scan continues behind the last sent object")
    {
        com->objectWrite(2, 0x1234);
        com->objectWrite(1, 0x11);
        std::vector<uint16_t> order;
        for (int i = 0; i < 4 && com->sendNextGroupTelegram(); i++)
        {
            order.push_back(destination(sending(f)));
            finishSending(f);
        }
        REQUIRE(order == std::vector<uint16_t> {F::GROUP_ADDRESS_1, F::GROUP_ADDRESS_2});

        // the third call found nothing and moved the index behind the last object;
        // the next call wraps around to 0 and finds a new request for object 1 right away
        com->objectWrite(1, 0x22);
        REQUIRE(com->sendNextGroupTelegram());
        REQUIRE(destination(sending(f)) == F::GROUP_ADDRESS_1);
        finishSending(f);
    }
}

TEST_CASE("MASK0705 sending after a restart uses the downloaded tables", "[comobjects][mask0705][no_eeprom_pointer]")
{
    F f;
    f.downloadTables();
    REQUIRE(f.bcu->flushUserMemory(UsrCallbackType::flash));
    f.restart();
    REQUIRE(f.bcu->applicationRunning());
    startBus(f);

    f.bcu->comObjects->objectWrite(2, 0x1234);
    REQUIRE(f.bcu->comObjects->sendNextGroupTelegram());
    REQUIRE(destination(sending(f)) == F::GROUP_ADDRESS_2);
    finishSending(f);
}
