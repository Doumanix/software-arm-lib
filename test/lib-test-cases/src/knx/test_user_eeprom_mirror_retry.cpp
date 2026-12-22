/*
 * Tests for the write of the RAM mirror of the user EEPROM (UserEeprom::writeMirror) that follows a failed one: after
 * a change BcuDefault::loop() writes again, with the user EEPROM of BCU1 and BCU2
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "../fatal_error_throws.h"
#include <iap_emu.h>
#include <sblib/eib/bcu1.h>
#include <sblib/eib/bcu2.h>
#include <sblib/platform.h>
#include <sblib/timer.h>
#include <memory>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /** In the user EEPROM from 0x0100 of both masks (userEepromBCU1.h:25, userEepromBCU2.h:27) */
    constexpr uint16_t Address = 0x01f0;
    constexpr uint32_t WriteDelayMs = 50; //!< write delay after a change of the user EEPROM (UserEeprom::modified)
    constexpr uint32_t TargetPage = 2; //!< the failing copy is the third page of the sector, not its first one
    constexpr uint8_t OldValue = 0x22; //!< content of the valid page before the failing copy
    constexpr uint8_t NewValue = 0x6c; //!< content of the failing copy, not IAP_EMU_CUT_PATTERN_BYTE (iap_emu.h:97)
    constexpr uint8_t NextValue = 0x6d; //!< the change after the failing copy, not IAP_EMU_CUT_PATTERN_BYTE either

    template<class Bcu>
    struct Mask;

    template<>
    struct Mask<BCU1>
    {
        static constexpr uint32_t PAGE_SIZE = 256; //!< flash page of the user EEPROM, userEepromBCU1.h:25
    };

    template<>
    struct Mask<BCU2>
    {
        static constexpr uint32_t PAGE_SIZE = 1024; //!< flash page of the user EEPROM, userEepromBCU2.h:27
    };

    /** Index of the page of the sector of @p eeprom that the last RAM to flash copy programmed */
    uint32_t lastProgrammedPage(const UserEeprom& eeprom)
    {
        REQUIRE(iap_program_log_count > 0);
        const uint32_t sector = static_cast<uint32_t>(eeprom.flashSectorAddress() - FLASH_BASE_ADDRESS);
        return (iap_program_log[iap_program_log_count - 1] - sector) / eeprom.flashSize();
    }

    /** Changes the byte at @ref Address and lets loop() flush the user EEPROM after the write delay */
    void changeAndFlush(BcuDefault& bcu, UserEeprom& eeprom, const uint8_t value)
    {
        REQUIRE(eeprom.setUInt8(Address, value));
        setMillis(millis() + WriteDelayMs + 1);
        bcu.loop();
    }

    /**
     * Starts a BCU with an empty flash and flushes from loop() until the valid copy of the user EEPROM is the page
     * before @p targetPage of the sector, with @ref OldValue at @ref Address. The flash programs like real flash.
     */
    template<class Bcu>
    std::unique_ptr<Bcu> startBeforeTargetPage(const uint32_t targetPage = TargetPage)
    {
        IAP_Init_Flash(0xff);
        iap_program_log_count = 0;
        setMillis(1000);
        auto bcu = std::make_unique<Bcu>();
        bcu->begin(0x004c, 0x03f2, 0x10);
        UserEeprom& eeprom = *bcu->userEeprom;
        REQUIRE(eeprom.backend() == nullptr); // the RAM mirror
        REQUIRE(eeprom.flashSize() == Mask<Bcu>::PAGE_SIZE);
        REQUIRE(eeprom.numEepromPages() == FLASH_SECTOR_SIZE / Mask<Bcu>::PAGE_SIZE);
        REQUIRE(targetPage > 0);
        REQUIRE(targetPage < eeprom.numEepromPages());

        uint8_t value = OldValue - targetPage;
        do
        {
            changeAndFlush(*bcu, eeprom, ++value);
            REQUIRE_FALSE(eeprom.isModified());
        }
        while (lastProgrammedPage(eeprom) + 1 < targetPage);
        REQUIRE(lastProgrammedPage(eeprom) == targetPage - 1);
        REQUIRE(value == OldValue);
        return bcu;
    }

    /** Content at @ref Address after a restart, the user EEPROM is read from the flash */
    template<class Bcu>
    uint8_t valueAfterRestart(std::unique_ptr<Bcu>& bcu)
    {
        bcu.reset();
        IAP_Emu_PowerOn();
        const Bcu restarted;
        return restarted.userEeprom->getUInt8(Address);
    }
} // namespace

TEMPLATE_TEST_CASE("After a failed program of a copy in the middle of the sector the next change takes the same page",
                   "[userEeprom][mirror-retry]", BCU1, BCU2)
{
    auto bcu = startBeforeTargetPage<TestType>();
    UserEeprom& eeprom = *bcu->userEeprom;
    const int erases = iap_calls[I_ERASE];
    const unsigned int programs = iap_program_log_count;

    iap_fail_countdown = 1; // the copy to the next page fails and writes nothing (iap_emu.h:47-49)
    FAILS_HARD_IN_DEBUG(changeAndFlush(*bcu, eeprom, NewValue));
    REQUIRE(iap_fail_countdown == 0);
    CHECK(eeprom.isModified());
    CHECK(iap_program_log_count == programs);

    changeAndFlush(*bcu, eeprom, NextValue); // a failed flush isn't repeated, a change writes again
    CHECK_FALSE(eeprom.isModified());
    CHECK(iap_program_log_count == programs + 1);
    CHECK(lastProgrammedPage(eeprom) == TargetPage);
    CHECK(iap_calls[I_ERASE] == erases);
    CHECK(IAP_Emu_GetProgramOnDirty() == 0);
    CHECK(valueAfterRestart(bcu) == NextValue);
}

// The power cut of the IAP emulation programs a part of the copy, the compare of iapProgram() (iap.cpp:199-205)
// fails. IAP_Emu_PowerOn() without new objects lets the device run on, as after a short drop of the supply.

TEMPLATE_TEST_CASE("After a partly programmed copy the next change doesn't take the same page",
                   "[userEeprom][mirror-retry]", BCU1, BCU2)
{
    auto bcu = startBeforeTargetPage<TestType>();
    UserEeprom& eeprom = *bcu->userEeprom;

    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF); // the first half of the page, without the mark in its last byte
    FAILS_HARD_IN_DEBUG(changeAndFlush(*bcu, eeprom, NewValue));
    REQUIRE(IAP_Emu_PowerCutOccurred());
    CHECK(eeprom.isModified());
    CHECK(lastProgrammedPage(eeprom) == TargetPage);
    IAP_Emu_PowerOn();
    const unsigned int dirty = IAP_Emu_GetProgramOnDirty();

    changeAndFlush(*bcu, eeprom, NextValue);
    CHECK_FALSE(eeprom.isModified());
    CHECK(IAP_Emu_GetProgramOnDirty() == dirty); // not the same page again without erasing
    CHECK(valueAfterRestart(bcu) == NextValue);
}

TEMPLATE_TEST_CASE("A partly programmed copy with its mark doesn't become the valid copy",
                   "[userEeprom][mirror-retry]", BCU1, BCU2)
{
    auto bcu = startBeforeTargetPage<TestType>();
    UserEeprom& eeprom = *bcu->userEeprom;

    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_PATTERN); // the whole page, also the mark, is neither erased nor programmed
    FAILS_HARD_IN_DEBUG(changeAndFlush(*bcu, eeprom, NewValue));
    REQUIRE(IAP_Emu_PowerCutOccurred());
    CHECK(eeprom.isModified());
    CHECK(lastProgrammedPage(eeprom) == TargetPage);

    SECTION("the next change writes again")
    {
        IAP_Emu_PowerOn();
        changeAndFlush(*bcu, eeprom, NextValue);
        CHECK_FALSE(eeprom.isModified());
        CHECK(IAP_Emu_GetProgramOnDirty() == 0);
        CHECK(valueAfterRestart(bcu) == NextValue);
    }

    SECTION("a restart comes first")
    {
        CHECK(valueAfterRestart(bcu) == OldValue); // the page of the power cut isn't valid
    }
}

TEMPLATE_TEST_CASE("After a partly programmed copy in the last page the next change erases the sector",
                   "[userEeprom][mirror-retry]", BCU1, BCU2)
{
    const uint32_t lastPage = FLASH_SECTOR_SIZE / Mask<TestType>::PAGE_SIZE - 1;
    auto bcu = startBeforeTargetPage<TestType>(lastPage);
    UserEeprom& eeprom = *bcu->userEeprom;

    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF); // the first half of the last page, without the mark
    FAILS_HARD_IN_DEBUG(changeAndFlush(*bcu, eeprom, NewValue));
    REQUIRE(IAP_Emu_PowerCutOccurred());
    CHECK(lastProgrammedPage(eeprom) == lastPage);
    IAP_Emu_PowerOn();
    const int erases = iap_calls[I_ERASE];
    const unsigned int dirty = IAP_Emu_GetProgramOnDirty();

    changeAndFlush(*bcu, eeprom, NextValue); // no erased page is left behind the valid copy
    CHECK_FALSE(eeprom.isModified());
    CHECK(iap_calls[I_ERASE] == erases + 1);
    CHECK(lastProgrammedPage(eeprom) == 0);
    CHECK(IAP_Emu_GetProgramOnDirty() == dirty);
    CHECK(valueAfterRestart(bcu) == NextValue);
}
