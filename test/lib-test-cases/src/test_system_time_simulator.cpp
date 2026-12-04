/*
 *  Unit tests for SystemTimeSimulator class
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "system_time_simulator.h"
#include "wait_hook.h"
#include <sblib/timer.h>
#include <vector>

#include <catch.hpp>


TEST_CASE("SystemTimeSimulator::", "[system_time_simulator]") {
    SECTION("Simulate time increments as expected")
    {
        setMillis(0);
        SystemTimeSimulator sim;  // one millisecond per wait
        sim.start();
        delay(50);  // wait till 50 ms elapsed
        REQUIRE(millis() >= 50);
        sim.stop();
    }
}

TEST_CASE("Wait hooks run in the order they were installed", "[system_time_simulator]")
{
    std::vector<int> calls;
    bool secondSawFirstActed = false;
    WaitHook first([&calls](bool)
    {
        calls.push_back(1);
        return true;
    });
    WaitHook second([&calls, &secondSawFirstActed](const bool actedBefore)
    {
        calls.push_back(2);
        secondSawFirstActed = actedBefore;
        return false;
    });

    REQUIRE(runWaitHooks());
    REQUIRE(calls == std::vector<int> {1, 2});
    REQUIRE(secondSawFirstActed);
}

TEST_CASE("A removed wait hook no longer runs", "[system_time_simulator]")
{
    std::vector<int> calls;
    WaitHook kept([&calls](bool)
    {
        calls.push_back(1);
        return false;
    });
    {
        WaitHook removed([&calls](bool)
        {
            calls.push_back(2);
            return true;
        });
    }

    REQUIRE_FALSE(runWaitHooks());
    REQUIRE(calls == std::vector<int> {1});
}
