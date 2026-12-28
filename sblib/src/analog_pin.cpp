/*
 *  analog_pin.cpp - Functions for analog I/O
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/analog_pin.h>

#include <sblib/platform.h>

// ADC conversion complete
#define ADC_DONE  0x80000000

// ADC overrun
#define ADC_OVERRUN  0x40000000

// Start ADC now
#define ADC_START_NOW  (1 << 24)

// Clock for AD conversion
#define ADC_CLOCK  2400000

namespace
{
    /** AD0CR SEL: one bit per channel AD0 to AD7 (UM10398 Table 364) */
    constexpr uint32_t ADC_CR_SEL_Msk = 0xff;

    /** AD0CR CLKDIV: PCLK divided by CLKDIV + 1 is the ADC clock (UM10398 Table 364) */
    constexpr uint32_t ADC_CR_CLKDIV_Pos = 8;

    /** AD0CR START: when the conversion starts, 0 = no start (UM10398 Table 364) */
    constexpr uint32_t ADC_CR_START_Pos = 24;
    constexpr uint32_t ADC_CR_START_Msk = uint32_t{7} << ADC_CR_START_Pos;

    /** ADC clocks of one conversion in software-controlled mode (UM10398 Table 364, CLKS) */
    constexpr uint32_t ADC_CONVERSION_CLOCKS = 11;

    /** Highest CPU clock of the LPC111x (UM10398 chapter 1.1) */
    constexpr uint32_t CPU_CLOCK_MAX_HZ = 50000000;

    /**
     * Upper bound of the CPU clocks of one conversion. analogBegin() rounds CLKDIV down, so the ADC clock is at
     * least ADC_CLOCK.
     */
    constexpr uint32_t ADC_CONVERSION_CPU_CLOCKS = ADC_CONVERSION_CLOCKS * CPU_CLOCK_MAX_HZ / ADC_CLOCK;

    /** Number of conversions the poll loop waits at least before it gives up */
    constexpr uint32_t ADC_POLL_MARGIN = 8;

    /**
     * Polls of the data register before analogPoll() gives up. A poll takes at least one CPU clock, so the loop
     * waits at least ADC_POLL_MARGIN conversions.
     */
    constexpr uint32_t ADC_MAX_POLLS = ADC_CONVERSION_CPU_CLOCKS * ADC_POLL_MARGIN;
} // namespace


void analogBegin()
{
    // Disable power down bit to the ADC block.
    LPC_SYSCON->PDRUNCFG &= ~(1 << 4);

    // Enable AHB clock to the ADC.
    LPC_SYSCON->SYSAHBCLKCTRL |= (1 << 13);
    // PCLK is the system clock, SystemCoreClock already contains the divider SYSAHBCLKDIV
    LPC_ADC->CR = (SystemCoreClock / ADC_CLOCK - 1) << ADC_CR_CLKDIV_Pos;
}

void analogEnd()
{
    // Enable power down bit to the ADC block.
    LPC_SYSCON->PDRUNCFG |= 1 << 4;

    // Disable AHB clock to the ADC.
    LPC_SYSCON->SYSAHBCLKCTRL &= ~(1 << 13);
}

static unsigned int analogPoll(const int channel)
{
    // Clear the channel and an old start, keep the clock divider and the other bits
    const uint32_t control = LPC_ADC->CR & ~(ADC_CR_SEL_Msk | ADC_CR_START_Msk);
    const uint32_t selected = control | (uint32_t{1} << channel);
    LPC_ADC->CR = control;
    LPC_ADC->DR[channel]; // read the channel to clear the "done" flag

    LPC_ADC->CR = selected | ADC_START_NOW; // start the ADC reading

    unsigned int regVal;
    uint32_t polls = 0;
    do
    {
        regVal = LPC_ADC->DR[channel];
        polls++;
    }
    while (((regVal & ADC_DONE) == 0) && (polls < ADC_MAX_POLLS));

    LPC_ADC->CR = selected; // Stop ADC
    if ((regVal & ADC_DONE) == 0)
    {
        return ADC_OVERRUN; // no result within the limit counts as a lost conversion
    }
    return regVal;
}

int analogRead(const int channel)
{
    const unsigned int regVal = analogPoll(channel);
    // This bit is 1 if the result of one or more conversions was lost and
    // overwritten before the conversion that produced the result.
    if (regVal & ADC_OVERRUN)
        return 0;

    return (int)(regVal >> 6) & 0x3ff;
}

int analogValidRead(const int channel)
{
    const unsigned int regVal = analogPoll(channel);
    // This bit is 1 if the result of one or more conversions was lost and
    // overwritten before the conversion that produced the result.
    if (regVal & ADC_OVERRUN)
        return -1;

    return (int)(regVal >> 6) & 0x3ff;
}
