/**
 * System and clock initialization of the LPC111x (Cortex-M0)
 *
 * Written from the NXP user manual UM10398 (Rev. 12.4, 22 December 2016), chapter 3
 * "LPC111x/LPC11Cxx System configuration (SYSCON)". Section numbers below refer to this manual.
 *
 * SystemInit() uses the same register sequence and values as the CMSIS system_LPC11xx.c V1.00 (ARM, 2009)
 * it replaces, including the 200-loop oscillator wait and the 1-0-1 writes to the clock update registers;
 * each value was checked against UM10398.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "system_LPC11xx.h"
#include "LPC11xx.h"

enum
{
    // Clock sources (3.4)
    IrcFrequency = 12000000,    //!< Internal RC oscillator, Hz
    SysOscFrequency = 12000000, //!< Crystal at the system oscillator, Hz

    // PDRUNCFG power-down bits, 0 = powered (3.5.36, Table 44)
    PdrunSysOscPd = 1 << 5, //!< SYSOSC_PD system oscillator
    PdrunSysPllPd = 1 << 7, //!< SYSPLL_PD system PLL

    // SYSOSCCTRL (3.5.5, Table 12): oscillator not bypassed, FREQRANGE 1 - 20 MHz
    SysOscCtrlValue = 0x00,

    // Busy loop after powering up the system oscillator, before it is selected as PLL input
    SysOscStartupLoops = 200,

    // SYSPLLCLKSEL (3.5.9, Table 16)
    PllClkSelIrc = 0x0,    //!< IRC oscillator
    PllClkSelSysOsc = 0x1, //!< System oscillator
    PllClkSelMsk = 0x3,

    // SYSPLLCLKUEN, MAINCLKUEN (3.5.10, 3.5.12): ENA
    ClockUpdateEnable = 0x1,

    // SYSPLLCTRL (3.5.3, Table 10): M = MSEL + 1, P = 2^PSEL. 12 MHz * 4 = 48 MHz, FCCO = 2 * P * 48 MHz
    // = 192 MHz (3.11.4.1, Table 47)
    PllMselMsk = 0x1f,
    PllPselPos = 5,
    PllMsel = 3, //!< M = 4
    PllPsel = 1, //!< P = 2
    PllCtrlValue = (PllPsel << PllPselPos) | PllMsel,

    // SYSPLLSTAT (3.5.4, Table 11)
    PllStatLock = 0x1,

    // MAINCLKSEL (3.5.11, Table 18)
    MainClkSelIrc = 0x0,      //!< IRC oscillator
    MainClkSelPllInput = 0x1, //!< Input clock to the system PLL
    MainClkSelWdtOsc = 0x2,   //!< Watchdog oscillator
    MainClkSelPllOut = 0x3,   //!< System PLL clock out
    MainClkSelMsk = 0x3,

    // SYSAHBCLKDIV (3.5.13, Table 20): divide by 1, 0 = system clock disabled
    AhbClkDivValue = 1,
    AhbClkDivMsk = 0xff,

    // SYSAHBCLKCTRL (3.5.14, Table 21): SYS, ROM, RAM, FLASHREG, FLASHARRAY, GPIO, IOCON
    AhbClkCtrlValue = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) | (1 << 6) | (1 << 16),

    // SSP0CLKDIV, UARTCLKDIV, SSP1CLKDIV (3.5.15 - 3.5.17): divide by 1
    PeripheralClkDivValue = 1,

    // WDTOSCCTRL (3.5.6, Table 13): wdt_osc_clk = Fclkana / (2 * (1 + DIVSEL))
    WdtOscDivSelMsk = 0x1f,
    WdtOscFreqSelPos = 5,
    WdtOscFreqSelMsk = 0xf,
};

uint32_t SystemCoreClock = SysOscFrequency * (PllMsel + 1) / AhbClkDivValue;

/**
 * @brief Analog output frequency Fclkana of the watchdog oscillator per FREQSEL value (3.5.6, Table 13).
 * @details FREQSEL 0 is not listed in the manual, 0 Hz is used for it.
 */
static const uint32_t WdtOscAnalogFrequency[16] = {
        0,       600000,  1050000, 1400000, 1750000, 2100000, 2400000, 2700000,
        3000000, 3250000, 3500000, 3750000, 4000000, 4200000, 4400000, 4600000,
};

/**
 * @brief Frequency of the watchdog oscillator output wdt_osc_clk from WDTOSCCTRL (3.5.6).
 */
static uint32_t wdtOscFrequency(void)
{
    const uint32_t control = LPC_SYSCON->WDTOSCCTRL;
    const uint32_t analogFrequency = WdtOscAnalogFrequency[(control >> WdtOscFreqSelPos) & WdtOscFreqSelMsk];
    return analogFrequency / (2 * (1 + (control & WdtOscDivSelMsk)));
}

/**
 * @brief Frequency of the system PLL input sys_pllclkin from SYSPLLCLKSEL (3.5.9), 0 for a reserved value.
 */
static uint32_t pllInputFrequency(void)
{
    switch (LPC_SYSCON->SYSPLLCLKSEL & PllClkSelMsk)
    {
        case PllClkSelIrc:
            return IrcFrequency;
        case PllClkSelSysOsc:
            return SysOscFrequency;
        default:
            return 0;
    }
}

void SystemCoreClockUpdate(void)
{
    uint32_t mainClock = 0;
    switch (LPC_SYSCON->MAINCLKSEL & MainClkSelMsk)
    {
        case MainClkSelIrc:
            mainClock = IrcFrequency;
            break;
        case MainClkSelPllInput:
            mainClock = pllInputFrequency();
            break;
        case MainClkSelWdtOsc:
            mainClock = wdtOscFrequency();
            break;
        default: // MainClkSelPllOut: FCLKOUT = M * FCLKIN (3.11.4.1)
            mainClock = pllInputFrequency() * ((LPC_SYSCON->SYSPLLCTRL & PllMselMsk) + 1);
            break;
    }

    const uint32_t divider = LPC_SYSCON->SYSAHBCLKDIV & AhbClkDivMsk;
    if (divider == 0)
    {
        SystemCoreClock = 0; // System clock disabled (3.5.13)
    }
    else
    {
        SystemCoreClock = mainClock / divider;
    }
}

void SystemInit(void)
{
    // System oscillator on (3.5.36), frequency range 1 - 20 MHz (3.5.5), short wait for it to start
    LPC_SYSCON->PDRUNCFG &= ~PdrunSysOscPd;
    LPC_SYSCON->SYSOSCCTRL = SysOscCtrlValue;
    for (uint32_t i = 0; i < SysOscStartupLoops; ++i)
    {
        __NOP();
    }

    // System oscillator as PLL input (3.5.9). The update takes effect when ENA goes from 0 to 1 (3.5.10).
    LPC_SYSCON->SYSPLLCLKSEL = PllClkSelSysOsc;
    LPC_SYSCON->SYSPLLCLKUEN = ClockUpdateEnable;
    LPC_SYSCON->SYSPLLCLKUEN = 0;
    LPC_SYSCON->SYSPLLCLKUEN = ClockUpdateEnable;
    while ((LPC_SYSCON->SYSPLLCLKUEN & ClockUpdateEnable) == 0)
    {
    }

    // PLL dividers, then power up the PLL and wait for lock (3.11.1, 3.11.2). After reset the PLL is still
    // powered down when the dividers are written (3.11.3); after the bootloader it already runs with these values.
    LPC_SYSCON->SYSPLLCTRL = PllCtrlValue;
    LPC_SYSCON->PDRUNCFG &= ~PdrunSysPllPd;
    while ((LPC_SYSCON->SYSPLLSTAT & PllStatLock) == 0)
    {
    }

    // Main clock = PLL output (3.5.11), update with ENA from 0 to 1 (3.5.12)
    LPC_SYSCON->MAINCLKSEL = MainClkSelPllOut;
    LPC_SYSCON->MAINCLKUEN = ClockUpdateEnable;
    LPC_SYSCON->MAINCLKUEN = 0;
    LPC_SYSCON->MAINCLKUEN = ClockUpdateEnable;
    while ((LPC_SYSCON->MAINCLKUEN & ClockUpdateEnable) == 0)
    {
    }

    // System clock divider (3.5.13), clock gates (3.5.14), peripheral clock dividers (3.5.15 - 3.5.17)
    LPC_SYSCON->SYSAHBCLKDIV = AhbClkDivValue;
    LPC_SYSCON->SYSAHBCLKCTRL = AhbClkCtrlValue;
    LPC_SYSCON->SSP0CLKDIV = PeripheralClkDivValue;
    LPC_SYSCON->UARTCLKDIV = PeripheralClkDivValue;
    LPC_SYSCON->SSP1CLKDIV = PeripheralClkDivValue;
}
