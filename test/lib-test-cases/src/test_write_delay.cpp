/*
 * Tests for the delay of a write after the last change of a memory (writeDelay.h).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/writeDelay.h>
#include <sblib/timer.h>
#include <cstdint>
#include <catch.hpp>

namespace
{
    void observe(const WriteDelay& delay, const char* scenario, const uint32_t now, const bool expected)
    {
        setMillis(now);
        INFO(scenario << " now=" << now);
        CHECK(delay.elapsed() == expected);
    }
}

TEST_CASE("Write delay elapses only after more than its delay", "[write-delay]")
{
    constexpr uint32_t Start = 1000;
    setMillis(Start);
    WriteDelay delay;
    delay.start();
    observe(delay, "before", Start + WriteDelay::DELAY_MS - 1, false);
    observe(delay, "at", Start + WriteDelay::DELAY_MS, false);
    observe(delay, "after", Start + WriteDelay::DELAY_MS + 1, true);
}

TEST_CASE("Write delay across the wrap around of millis()", "[write-delay]")
{
    // The deadline lies behind the unsigned and the signed limit of millis()
    const uint32_t starts[] = { UINT32_MAX - 25, INT32_MAX - 25 };
    for (const uint32_t start : starts)
    {
        setMillis(start);
        WriteDelay delay;
        delay.start();
        observe(delay, "started", start, false);
        observe(delay, "twice the delay", start + 2 * WriteDelay::DELAY_MS, true);
    }
}
