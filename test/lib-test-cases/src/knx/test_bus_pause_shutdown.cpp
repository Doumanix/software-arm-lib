/*
 * A bus voltage failure during a flush of the user memory from BcuDefault::loop()
 *
 * The flush from loop() pauses the bus (Bus::pause() leaves it in INIT, without match and capture interrupt) and
 * notifies the application. A failure of the bus voltage in between calls bcu.end() from the ADC interrupt: end()
 * flushes again and its Bus::pause() waits for a pausable state, which the bus in INIT never reaches.
 *
 * The test is hidden ([.]) until the shutdown path no longer waits there. Run it with "[pause-shutdown]".
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "mask0701_fixture.h"
#include "mask07xx_test_helpers.h"

#include <flush_pause.h>
#include <sblib/eib/bcu_default.h>
#include <sblib/eib/bus.h>
#include <sblib/usr_callback.h>
#include <wait_hook.h>

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0701Fixture;
using namespace mask07xx;

namespace
{
    /** UserEeprom::modified(true) defers the flush from loop() by 50 ms (userEeprom.cpp:272), one more to be due */
    constexpr uint32_t FLUSH_DELAY_MS = 51;

    /**
     * Waits of the inner pause until the test gives up. Bus::pause() checks canPause() before its first WFI
     * (bus.cpp:238, the WFI at :252), a pausable bus returns without any. Every further wait needs a bus interrupt
     * the host doesn't emulate, so one wait already means waiting forever; eight show it's the loop of pause().
     */
    constexpr unsigned int WAIT_LIMIT = 8;

    /** Lets the host test pause the bus in BcuDefault::flushUserMemory() like the device does */
    class FlushPause
    {
    public:
        FlushPause()
        {
            testFlushPauseEnabled = true;
        }
        ~FlushPause()
        {
            testFlushPauseEnabled = false;
        }
        FlushPause(const FlushPause&) = delete;
        FlushPause& operator=(const FlushPause&) = delete;
    };

    /** Thrown by the wait hook at @ref WAIT_LIMIT, it ends the wait of the inner pause */
    struct WaitLimitReached
    {
    };

    /**
     * Stands in for the application: its notification of the flush from loop() is the place where the ADC interrupt
     * of a failing bus voltage saves the application data and calls bcu.end().
     */
    class BusVoltageFailure final : public UsrCallback
    {
    public:
        explicit BusVoltageFailure(BcuDefault& bcu)
            : bcu(bcu)
        {
        }

        void Notify(const UsrCallbackType reason) override
        {
            if (reason != UsrCallbackType::flash)
            {
                return;
            }
            // flushUserMemory() notifies after its pause, before it writes and resumes
            outerPauseEntered = (bcu.bus->state == Bus::INIT);
            WaitHook limit([this](bool)
            {
                waits++;
                if (waits == WAIT_LIMIT)
                {
                    stateAtLimit = bcu.bus->state;
                    throw WaitLimitReached{};
                }
                return false;
            });
            bcu.end();
            shutdownReturned = true;
        }

        unsigned int waits = 0;
        bool outerPauseEntered = false;
        bool shutdownReturned = false;
        Bus::State stateAtLimit = Bus::IDLE; //!< state of the bus when the wait hook gave up

    private:
        BcuDefault& bcu;
    };
} // namespace

TEST_CASE("Bus voltage failure during the flush from loop: bcu.end() returns", "[.][pause-shutdown]")
{
    F f(std::vector<F::Range>{});
    startBus(f);
    Bus& bus = *f.bcu->bus;
    REQUIRE(bus.state == Bus::IDLE);
    LPC_TMR16B1->IR = 0; // the register of the host stays set after the interrupt of startBus()

    f.bcu->userEeprom->modified(true);
    setMillis(millis() + FLUSH_DELAY_MS);
    REQUIRE(f.bcu->userEeprom->writeDelayElapsed());

    BusVoltageFailure failure(*f.bcu);
    f.bcu->usrCallback = &failure;
    const FlushPause pause;
    bool limitReached = false;
    try
    {
        f.bcu->loop();
    }
    catch (const WaitLimitReached&)
    {
        limitReached = true;
    }
    f.bcu->usrCallback = nullptr;

    REQUIRE(failure.outerPauseEntered);
    CAPTURE(failure.waits);
    if (limitReached)
    {
        CHECK(failure.stateAtLimit == Bus::INIT); // the inner pause waits for a bus that stays paused
    }
    CHECK_FALSE(limitReached);
    CHECK(failure.shutdownReturned);
}
