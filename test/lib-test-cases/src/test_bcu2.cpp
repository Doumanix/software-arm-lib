/*
 * Tests for the individual address while the address table is loading (BCU2::setOwnAddress(), BCU2::begin()) and
 * for the pause of the bus while a backend of the user memory writes the flash (BCU2::BusFlashGuard)
 *
 * BCU2 and MASK07xx keep the individual address behind the 1 octet count of the address table.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "knx/mask0701_fixture.h"
#include "knx/mask07xx_test_helpers.h"

#include <flush_pause.h>
#include <sblib/eib/bus.h>
#include <wait_hook.h>

#include <functional>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int Manufacturer = 0x0004;
    constexpr int DeviceType = 0x0001;
    constexpr int Version = 0x01;

    constexpr uint16_t AddrTableAddressBCU2 = 0x0300;    // inside the BCU2 UserEeprom 0x0100..0x04ff

    template<class Bcu, uint16_t AddrTableAddress>
    struct Fixture
    {
        Bcu bcu;

        Fixture()
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(AddrTableAddress));
            REQUIRE(bcu.userEeprom->setLoadState(OT_ADDR_TABLE, LS_LOADING));
        }

        uint8_t* table() { return &bcu.userEeprom->userEepromData[AddrTableAddress - bcu.userEeprom->startAddr()]; }

        void fillTable()
        {
            const uint8_t content[] = {0x00, 0x02, 0x08, 0x01, 0x08, 0x02};
            for (unsigned int i = 0; i < sizeof(content); ++i)
            {
                table()[i] = content[i];
            }
        }
    };
} // namespace

TEST_CASE("BCU2 stores the individual address in the loading address table", "[bcu2]")
{
    IAP_Init_Flash(0xff);
    Fixture<BCU2, AddrTableAddressBCU2> fixture;
    fixture.fillTable();

    SECTION("setOwnAddress writes behind the count")
    {
        fixture.bcu.setOwnAddress(0x1101);

        CHECK(fixture.table()[0] == 0x00);
        CHECK(fixture.table()[1] == 0x11);
        CHECK(fixture.table()[2] == 0x01);
        CHECK(fixture.table()[3] == 0x01);
        CHECK(fixture.bcu.ownAddress() == 0x1101);
    }

    SECTION("begin keeps the individual address in the table")
    {
        fixture.bcu.setOwnAddress(0x1101);
        fixture.bcu.begin(Manufacturer, DeviceType, Version);

        CHECK(fixture.bcu.ownAddress() == 0x1101);
        CHECK(fixture.table()[1] == 0x11);
        CHECK(fixture.table()[2] == 0x01);
    }
}

namespace
{
    using F = Mask0701Fixture;

    /** Lets the host test pause the bus in the flash guard of the BCU like the device does (flush_pause.h) */
    class FlushPause
    {
    public:
        FlushPause() { testFlushPauseEnabled = true; }
        ~FlushPause() { testFlushPauseEnabled = false; }
        FlushPause(const FlushPause&) = delete;
        FlushPause& operator=(const FlushPause&) = delete;
    };

    /**
     * A telegram is being received when a flash write starts: Bus::pause() waits for its end. Each wait runs the wait
     * hooks (wait_hook.h); the first one notes what the backend wrote so far and lets the telegram end, as the bus
     * interrupt would.
     */
    class TelegramDuringFlash
    {
    public:
        TelegramDuringFlash(Bus& bus, std::function<bool()> written) :
            hook(
                    [this, &bus, written](bool)
                    {
                        waits++;
                        if (waits == 1)
                        {
                            writtenBeforeEnd = written();
                        }
                        bus.state = Bus::IDLE;
                        return false;
                    })
        {
            bus.state = Bus::RECV_WAIT_FOR_STARTBIT_OR_TELEND;
        }

        unsigned int waits = 0;
        bool writtenBeforeEnd = false;

    private:
        WaitHook hook;
    };

    /** True if the bus timer has a source of its interrupt: a capture or a timeout */
    bool busInterruptSource(const Bus& bus)
    {
        const bool capture = (bus.timer.captureMode(bus.captureChannel) & INTERRUPT) != 0;
        const bool timeout = (bus.timer.matchMode(bus.timeChannel) & INTERRUPT) != 0;
        return capture || timeout;
    }

    /** Two bytes of the user EEPROM in different flash pages (FLASH_PAGE_SIZE) */
    constexpr uint32_t FIRST_PAGE_BYTE = F::USER_EEPROM_FIRST + 0x22;
    constexpr uint32_t SECOND_PAGE_BYTE = FIRST_PAGE_BYTE + FLASH_PAGE_SIZE;
} // namespace

TEST_CASE("BCU2 pauses the bus while the backend of the user EEPROM writes a page back", "[bcu2][no_eeprom_pointer]")
{
    // The backend in the flash shares one cache page: a write to another page writes the cached one back first
    const mask07xx::BackendChoice backend("flash");
    F f(std::vector<F::Range>{});
    mask07xx::startBus(f);
    Bus& bus = *f.bcu->bus;
    REQUIRE(bus.state == Bus::IDLE);
    f.memoryWrite(FIRST_PAGE_BYTE, {0x5A});
    REQUIRE(F::flashByte(FIRST_PAGE_BYTE) != 0x5A); // in the cache only

    const FlushPause pause;
    TelegramDuringFlash telegram(bus, [] { return F::flashByte(FIRST_PAGE_BYTE) == 0x5A; });
    f.memoryWrite(SECOND_PAGE_BYTE, {0xA5}); // the next page of the download

    CHECK(telegram.waits == 1);             // the bus paused after the telegram
    CHECK_FALSE(telegram.writtenBeforeEnd); // and before the write back
    CHECK(F::flashByte(FIRST_PAGE_BYTE) == 0x5A);
    CHECK(bus.state == Bus::INIT); // resumed: the bus starts again
    CHECK(busInterruptSource(bus));
}

TEST_CASE("BCU2 pauses the bus while the extension of the user memory is written back", "[bcu2][no_eeprom_pointer]")
{
    // The extension in the flash shares the cache page with the user EEPROM, at the place of the MemMapper range
    const mask07xx::BackendChoice backend("flash");
    F f;
    REQUIRE(f.extension != nullptr);
    mask07xx::startBus(f);
    Bus& bus = *f.bcu->bus;
    REQUIRE(bus.state == Bus::IDLE);
    const FlushPause pause;

    SECTION("a write to the extension writes back the page of the user EEPROM")
    {
        f.memoryWrite(FIRST_PAGE_BYTE, {0x5A});
        TelegramDuringFlash telegram(bus, [] { return F::flashByte(FIRST_PAGE_BYTE) == 0x5A; });
        f.memoryWrite(F::MAPPER_START, {0x11});

        CHECK(telegram.waits == 1);
        CHECK_FALSE(telegram.writtenBeforeEnd);
        CHECK(F::flashByte(FIRST_PAGE_BYTE) == 0x5A);
        CHECK(bus.state == Bus::INIT);
        CHECK(busInterruptSource(bus));
    }

    SECTION("the flush of the extension before a load state")
    {
        f.memoryWrite(F::MAPPER_START, {0x11});
        REQUIRE(f.extension->isModified());
        TelegramDuringFlash telegram(bus, [&f] { return !f.extension->isModified(); });
        CHECK(f.bcu->storeLoadState(OT_APPLICATION, LS_LOADED) == LS_LOADED);

        CHECK(telegram.waits >= 1);
        CHECK_FALSE(telegram.writtenBeforeEnd);
        CHECK_FALSE(f.extension->isModified());
        CHECK(bus.state == Bus::INIT);
        CHECK(busInterruptSource(bus));
    }
}
