/*
 * Tests for the interrupt enable status query.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/interrupt.h>
#include <cstdint>
#include <catch.hpp>

namespace
{
    class NvicEnableState
    {
    public:
        NvicEnableState() :
            savedSetEnable(NVIC->ISER[0]),
            savedClearEnable(NVIC->ICER[0])
        {
        }

        ~NvicEnableState()
        {
            NVIC->ISER[0] = savedSetEnable;
            NVIC->ICER[0] = savedClearEnable;
        }

        void set(const uint32_t mask)
        {
            // Both registers read the same enabled-bit state on the LPC11xx.
            // The CPU emulator stores them as independent ordinary RAM words.
            NVIC->ISER[0] = mask;
            NVIC->ICER[0] = mask;
        }

    private:
        const uint32_t savedSetEnable;
        const uint32_t savedClearEnable;
    };
}

TEST_CASE("Interrupt enable status ignores other enabled interrupts", "[interrupt-enabled]")
{
    NvicEnableState state;
    constexpr uint32_t TargetBit = uint32_t{1} << TIMER_16_0_IRQn;
    constexpr uint32_t HigherBit = uint32_t{1} << TIMER_16_1_IRQn;

    SECTION("only the target is enabled")
    {
        state.set(TargetBit);
        CHECK(getInterruptEnabled(TIMER_16_0_IRQn));
    }

    SECTION("only the next higher interrupt is enabled")
    {
        state.set(HigherBit);
        CHECK_FALSE(getInterruptEnabled(TIMER_16_0_IRQn));
    }

    SECTION("only the next lower interrupt is enabled")
    {
        static_assert(TIMER_16_0_IRQn > 0, "the target needs a lower interrupt");
        state.set(uint32_t{1} << (TIMER_16_0_IRQn - 1));
        CHECK_FALSE(getInterruptEnabled(TIMER_16_0_IRQn));
    }

    SECTION("all interrupts are enabled")
    {
        state.set(UINT32_MAX);
        CHECK(getInterruptEnabled(TIMER_16_0_IRQn));
    }
}
