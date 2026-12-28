/*
 * Unit tests of the analog input of the LPC111x (sblib/src/analog_pin.cpp): analogBegin(), analogEnd(), analogRead()
 * and analogValidRead() against the registers of the host emulation
 *
 * The data registers of the emulation keep the value a test writes, a read does not clear DONE. A test writes the
 * result with DONE before it reads, so the conversion is finished at the first poll. A result without DONE never
 * finishes, so the poll limit of analogPoll() ends the read. Register bits are the ones of UM10398 Rev. 12.4.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/analog_pin.h>
#include <sblib/platform.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /** PDRUNCFG bit 4 ADC_PD, 1 = powered down (Table 44) */
    constexpr uint32_t PDRUNCFG_ADC_PD_Msk = uint32_t{1} << 4;

    /** SYSAHBCLKCTRL bit 13 ADC, 1 = clock enabled (Table 21) */
    constexpr uint32_t SYSAHBCLKCTRL_ADC_Msk = uint32_t{1} << 13;

    /** AD0CR fields (Table 364) */
    constexpr uint32_t ADC_CR_SEL_Msk = 0xff;
    constexpr uint32_t ADC_CR_CLKDIV_Pos = 8;
    constexpr uint32_t ADC_CR_CLKDIV_Msk = uint32_t{0xff} << ADC_CR_CLKDIV_Pos;
    constexpr uint32_t ADC_CR_START_Pos = 24;
    constexpr uint32_t ADC_CR_START_Msk = uint32_t{7} << ADC_CR_START_Pos;
    constexpr uint32_t ADC_CR_EDGE_Pos = 27;
    constexpr uint32_t ADC_CR_EDGE_Msk = uint32_t{1} << ADC_CR_EDGE_Pos;

    /** AD0DR0 to AD0DR7 fields (Table 367) */
    constexpr uint32_t ADC_DR_RESERVED_LOW_Msk = 0x3f;
    constexpr uint32_t ADC_DR_V_VREF_Pos = 6;
    constexpr uint32_t ADC_DR_OVERRUN_Msk = uint32_t{1} << 30;
    constexpr uint32_t ADC_DR_DONE_Msk = uint32_t{1} << 31;

    /** Results of the 10 bit field V_VREF (Table 367) */
    constexpr int RESULT_LOWEST = 0;
    constexpr int RESULT_MIDDLE = 0x200;
    constexpr int RESULT_HIGHEST = 0x3ff;

    /** Return value of analogValidRead() on a read error (analog_pin.h) */
    constexpr int READ_ERROR = -1;

    /** Channels AD0 to AD7 (ioports.h, Table 364 SEL) */
    constexpr int CHANNEL_COUNT = 8;

    /** Core clock of the host emulation (cpu-emu/system_lpc11xx.cpp) */
    constexpr uint32_t CORE_CLOCK_HZ = 48000000;

    /** Clock the sblib chooses for the ADC (analog_pin.cpp: ADC_CLOCK), at most 4.5 MHz (Table 364 CLKDIV) */
    constexpr uint32_t ADC_CLOCK_HZ = 2400000;
    constexpr uint32_t ADC_CLOCK_MAX_HZ = 4500000;

    /** A register value with all bits set, to see which bits a function changes */
    constexpr uint32_t ALL_BITS = 0xffffffff;

    /**
     * @brief Saves the registers of the ADC and its clock and restores them at the end of the case, also
     *        SystemCoreClock, which a case sets to the system clock of its SYSAHBCLKDIV.
     */
    class AdcRegisters
    {
    public:
        AdcRegisters() :
            powerDown(LPC_SYSCON->PDRUNCFG),
            clockControl(LPC_SYSCON->SYSAHBCLKCTRL),
            clockDivider(LPC_SYSCON->SYSAHBCLKDIV),
            control(LPC_ADC->CR),
            coreClock(SystemCoreClock)
        {
            for (int channel = 0; channel < CHANNEL_COUNT; channel++)
            {
                data[channel] = LPC_ADC->DR[channel];
            }
            LPC_SYSCON->SYSAHBCLKDIV = 1;
        }

        ~AdcRegisters()
        {
            LPC_SYSCON->PDRUNCFG = powerDown;
            LPC_SYSCON->SYSAHBCLKCTRL = clockControl;
            LPC_SYSCON->SYSAHBCLKDIV = clockDivider;
            LPC_ADC->CR = control;
            for (int channel = 0; channel < CHANNEL_COUNT; channel++)
            {
                LPC_ADC->DR[channel] = data[channel];
            }
            SystemCoreClock = coreClock;
        }

        AdcRegisters(const AdcRegisters&) = delete;
        AdcRegisters& operator=(const AdcRegisters&) = delete;

    private:
        const uint32_t powerDown;
        const uint32_t clockControl;
        const uint32_t clockDivider;
        const uint32_t control;
        const uint32_t coreClock;
        uint32_t data[CHANNEL_COUNT] = {};
    };

    /**
     * @brief Data register of a finished conversion with the result in V_VREF.
     */
    uint32_t finishedConversion(const int result)
    {
        return ADC_DR_DONE_Msk | (static_cast<uint32_t>(result) << ADC_DR_V_VREF_Pos);
    }

    /**
     * @brief Clock of the ADC from the clock divider in CR: PCLK / (CLKDIV + 1) (Table 364).
     */
    uint32_t adcClock(const uint32_t peripheralClock)
    {
        const uint32_t clockDivider = (LPC_ADC->CR & ADC_CR_CLKDIV_Msk) >> ADC_CR_CLKDIV_Pos;
        return peripheralClock / (clockDivider + 1);
    }

    /**
     * @brief Reads each channel while all channels hold a result and were selected before. Checks the result and
     *        CR: only the read channel is selected, no conversion is started, the clock divider stays.
     */
    void checkChannelSelection(int (*read)(int))
    {
        const AdcRegisters registers;
        analogBegin();
        const uint32_t clockDivider = LPC_ADC->CR & ADC_CR_CLKDIV_Msk;

        for (int channel = 0; channel < CHANNEL_COUNT; channel++)
        {
            INFO("channel " << channel);
            for (int other = 0; other < CHANNEL_COUNT; other++)
            {
                LPC_ADC->DR[other] = finishedConversion(RESULT_HIGHEST);
            }
            LPC_ADC->DR[channel] = finishedConversion(channel);
            LPC_ADC->CR = clockDivider | ADC_CR_SEL_Msk;

            REQUIRE(read(channel) == channel);

            REQUIRE((LPC_ADC->CR & ADC_CR_SEL_Msk) == (uint32_t{1} << channel));
            REQUIRE((LPC_ADC->CR & ADC_CR_START_Msk) == 0);
            REQUIRE((LPC_ADC->CR & ADC_CR_CLKDIV_Msk) == clockDivider);
        }
    }

    /**
     * @brief Reads a channel while CR holds an old start on an edge (START 0x7, EDGE 1) as an interrupt may leave
     *        it. Checks the result and CR: the old start is cleared, the read channel is selected, the clock
     *        divider and EDGE stay.
     */
    void checkOldStartCleared(int (*read)(int))
    {
        const AdcRegisters registers;
        analogBegin();
        const uint32_t clockDivider = LPC_ADC->CR & ADC_CR_CLKDIV_Msk;
        LPC_ADC->CR = clockDivider | ADC_CR_START_Msk | ADC_CR_EDGE_Msk;
        LPC_ADC->DR[AD5] = finishedConversion(RESULT_MIDDLE);

        REQUIRE(read(AD5) == RESULT_MIDDLE);

        REQUIRE(LPC_ADC->CR == (clockDivider | ADC_CR_EDGE_Msk | (uint32_t{1} << AD5)));
    }
} // namespace

TEST_CASE("analogBegin() powers the ADC and enables its clock", "[analog_pin]")
{
    const AdcRegisters registers;
    LPC_SYSCON->PDRUNCFG = ALL_BITS;
    LPC_SYSCON->SYSAHBCLKCTRL = 0;
    LPC_ADC->CR = ALL_BITS;

    analogBegin();

    REQUIRE(LPC_SYSCON->PDRUNCFG == (ALL_BITS & ~PDRUNCFG_ADC_PD_Msk));
    REQUIRE(LPC_SYSCON->SYSAHBCLKCTRL == SYSAHBCLKCTRL_ADC_Msk);
    // CR holds the clock divider only: no channel, no burst, no start
    REQUIRE((LPC_ADC->CR & ~ADC_CR_CLKDIV_Msk) == 0);
    REQUIRE(adcClock(CORE_CLOCK_HZ) == ADC_CLOCK_HZ);
}

TEST_CASE("analogBegin() divides the system clock down to the ADC clock", "[analog_pin]")
{
    // SYSAHBCLKDIV divides the main clock to the system clock (Table 20), which is PCLK of the ADC and the value of
    // SystemCoreClock (system_LPC11xx.c, SystemCoreClockUpdate()). The host emulation keeps SystemCoreClock fixed,
    // so the case sets it to the system clock of its divider.
    struct ClockCase
    {
        uint32_t ahbDivider;   ///< SYSAHBCLKDIV (Table 20)
        uint32_t clockDivider; ///< CLKDIV = PCLK / ADC clock - 1 (Table 364)
    };
    constexpr ClockCase CLOCK_CASES[] = {
        {1, 19}, // 48 MHz / 20 = 2.4 MHz
        {2, 9},  // 24 MHz / 10 = 2.4 MHz
        {4, 4},  // 12 MHz / 5 = 2.4 MHz
    };

    const AdcRegisters registers;
    for (const ClockCase& clockCase: CLOCK_CASES)
    {
        INFO("SYSAHBCLKDIV " << clockCase.ahbDivider);
        const uint32_t peripheralClock = CORE_CLOCK_HZ / clockCase.ahbDivider;
        LPC_SYSCON->SYSAHBCLKDIV = clockCase.ahbDivider;
        SystemCoreClock = peripheralClock;

        analogBegin();

        REQUIRE(LPC_ADC->CR == (clockCase.clockDivider << ADC_CR_CLKDIV_Pos));
        REQUIRE(adcClock(peripheralClock) == ADC_CLOCK_HZ);
        REQUIRE(adcClock(peripheralClock) <= ADC_CLOCK_MAX_HZ);
    }
}

TEST_CASE("analogEnd() powers the ADC down and disables its clock", "[analog_pin]")
{
    const AdcRegisters registers;
    LPC_SYSCON->PDRUNCFG = 0;
    LPC_SYSCON->SYSAHBCLKCTRL = ALL_BITS;

    analogEnd();

    REQUIRE(LPC_SYSCON->PDRUNCFG == PDRUNCFG_ADC_PD_Msk);
    REQUIRE(LPC_SYSCON->SYSAHBCLKCTRL == (ALL_BITS & ~SYSAHBCLKCTRL_ADC_Msk));
}

TEST_CASE("analogRead() and analogValidRead() select the channel and leave no start in CR", "[analog_pin]")
{
    SECTION("analogRead()")
    {
        checkChannelSelection(analogRead);
    }

    SECTION("analogValidRead()")
    {
        checkChannelSelection(analogValidRead);
    }
}

TEST_CASE("analogRead() and analogValidRead() return the result of the data register", "[analog_pin]")
{
    const AdcRegisters registers;
    analogBegin();
    const int result = GENERATE(RESULT_LOWEST, RESULT_MIDDLE, RESULT_HIGHEST);
    INFO("result " << result);
    // The reserved bits 5:0 are not defined when read (Table 367)
    LPC_ADC->DR[AD5] = finishedConversion(result) | ADC_DR_RESERVED_LOW_Msk;

    REQUIRE(analogRead(AD5) == result);
    REQUIRE(analogValidRead(AD5) == result);
}

TEST_CASE("Overrun: analogRead() returns 0 and analogValidRead() a read error", "[analog_pin]")
{
    const AdcRegisters registers;
    analogBegin();
    LPC_ADC->DR[AD5] = finishedConversion(RESULT_MIDDLE) | ADC_DR_OVERRUN_Msk;

    REQUIRE(analogRead(AD5) == RESULT_LOWEST);
    REQUIRE(analogValidRead(AD5) == READ_ERROR);
}

TEST_CASE("analogRead() and analogValidRead() clear an old start and keep the clock divider", "[analog_pin]")
{
    SECTION("analogRead()")
    {
        checkOldStartCleared(analogRead);
    }

    SECTION("analogValidRead()")
    {
        checkOldStartCleared(analogValidRead);
    }
}

TEST_CASE("Conversion does not finish: analogRead() returns 0, analogValidRead() -1, ADC stops", "[analog_pin]")
{
    const AdcRegisters registers;
    analogBegin();
    // A result without DONE: the conversion does not finish
    LPC_ADC->DR[AD5] = static_cast<uint32_t>(RESULT_MIDDLE) << ADC_DR_V_VREF_Pos;

    REQUIRE(analogRead(AD5) == RESULT_LOWEST);
    REQUIRE((LPC_ADC->CR & ADC_CR_START_Msk) == 0);

    REQUIRE(analogValidRead(AD5) == READ_ERROR);
    REQUIRE((LPC_ADC->CR & ADC_CR_START_Msk) == 0);
}
