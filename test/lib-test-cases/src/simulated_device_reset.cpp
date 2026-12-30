/*
 * Host tests: every test case starts with the simulated device of a processor start
 *
 * The test cases share the simulated device of the test program. What one test case leaves in it must not reach the
 * next one, else the result depends on the order of the test cases (--order rand). This listener resets it before
 * each test case, so neither a test case nor its fixture has to clean up.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#define CATCH_CONFIG_EXTERNAL_INTERFACES // Catch::TestEventListenerBase outside of the main source file

#include <iap_emu.h>
#include <sblib/timer.h>

#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    class SimulatedDeviceReset : public Catch::TestEventListenerBase
    {
    public:
        using TestEventListenerBase::TestEventListenerBase;

        void testCaseStarting(const Catch::TestCaseInfo& testInfo) override
        {
            TestEventListenerBase::testCaseStarting(testInfo);
            // The system time starts at 0 as after a processor start. BcuDefault::begin() takes millis() as the time
            // of the last group telegram, a later time of an earlier test case delays the first group telegram.
            setMillis(0);
            // The flash is erased. The constructor of a BCU reads the user EEPROM from the flash, a fixture with a
            // BCU as member constructs it before its own IAP_Init_Flash() and would see the flash of an earlier test
            // case.
            IAP_Init_Flash(ERASED_FLASH);
        }

    private:
        static constexpr uint8_t ERASED_FLASH = 0xff; //!< the value of an erased flash byte
    };
} // namespace

CATCH_REGISTER_LISTENER(SimulatedDeviceReset)
