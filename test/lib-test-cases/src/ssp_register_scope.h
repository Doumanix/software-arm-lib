/**
 * Registers of the SSP ports for the unit tests of SPI and SpiEepromBusSsp (test_spi.cpp,
 * test_spi_eeprom_bus_ssp.cpp): the bits of the user manual (UM10398 Rev. 12.4) and a scope that saves and restores
 * the registers SPI writes
 *
 * On the host the registers only store values. A FIFO is not modelled: a test sets the status register SR itself,
 * and DR reads back what was written last.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_LIB_TEST_CASES_SSP_REGISTER_SCOPE_H_
#define TEST_LIB_TEST_CASES_SSP_REGISTER_SCOPE_H_

#include <sblib/platform.h>

#include <cstddef>
#include <cstdint>

namespace ssp_registers
{
    // SYSAHBCLKCTRL, UM10398 Table 21
    constexpr uint32_t SYSAHBCLKCTRL_GPIO_Msk = uint32_t{1} << 6;
    constexpr uint32_t SYSAHBCLKCTRL_SSP0_Msk = uint32_t{1} << 11;
    constexpr uint32_t SYSAHBCLKCTRL_IOCON_Msk = uint32_t{1} << 16;
    constexpr uint32_t SYSAHBCLKCTRL_SSP1_Msk = uint32_t{1} << 18;

    // PRESETCTRL, UM10398 Table 9
    constexpr uint32_t PRESETCTRL_SSP0_RST_N_Msk = uint32_t{1} << 0;
    constexpr uint32_t PRESETCTRL_I2C_RST_N_Msk = uint32_t{1} << 1;
    constexpr uint32_t PRESETCTRL_SSP1_RST_N_Msk = uint32_t{1} << 2;

    // SSPnCR0, UM10398 Table 209: DSS is the number of bits per frame minus one
    constexpr uint32_t CR0_DSS_Pos = 0;
    constexpr uint32_t CR0_DSS_Msk = uint32_t{0xF} << CR0_DSS_Pos;
    // FRF: 0 SPI, 1 TI, 2 Microwire
    constexpr uint32_t CR0_FRF_Pos = 4;
    constexpr uint32_t CR0_FRF_Msk = uint32_t{0x3} << CR0_FRF_Pos;
    constexpr uint32_t CR0_FRF_SPI = uint32_t{0} << CR0_FRF_Pos;
    constexpr uint32_t CR0_FRF_TI = uint32_t{1} << CR0_FRF_Pos;
    constexpr uint32_t CR0_FRF_MICROWIRE = uint32_t{2} << CR0_FRF_Pos;
    constexpr uint32_t CR0_CPOL_Msk = uint32_t{1} << 6;
    constexpr uint32_t CR0_CPHA_Msk = uint32_t{1} << 7;
    constexpr uint32_t CR0_SCR_Pos = 8;
    constexpr uint32_t CR0_SCR_Msk = uint32_t{0xFF} << CR0_SCR_Pos;

    // SSPnCR1, UM10398 Table 210: MS = 0 is master mode
    constexpr uint32_t CR1_LBM_Msk = uint32_t{1} << 0;
    constexpr uint32_t CR1_SSE_Msk = uint32_t{1} << 1;
    constexpr uint32_t CR1_ALL_Msk = 0xF;

    // SSPnSR, UM10398 Table 212: TNF = transmit FIFO not full
    constexpr uint32_t SR_TNF_Msk = uint32_t{1} << 1;

    // SSPnICR, UM10398 Table 217: RORIC and RTIC
    constexpr uint32_t ICR_RORIC_Msk = uint32_t{1} << 0;
    constexpr uint32_t ICR_RTIC_Msk = uint32_t{1} << 1;

    /// Value the tests put into a register before a call, to see which bits the call writes
    constexpr uint32_t UNTOUCHED = 0xA5A5A5A5;

    inline uint32_t dss(const uint32_t bitsPerFrame)
    {
        return ((bitsPerFrame - 1) << CR0_DSS_Pos) & CR0_DSS_Msk;
    }

    inline uint32_t scr(const uint32_t divider)
    {
        return ((divider - 1) << CR0_SCR_Pos) & CR0_SCR_Msk;
    }

    /**
     * @brief Saves the registers SPI writes and restores them at the end of the test case; in between they start
     *        from known values.
     */
    class SspRegisterScope
    {
    public:
        SspRegisterScope() :
            ahbClock(LPC_SYSCON->SYSAHBCLKCTRL),
            peripheralReset(LPC_SYSCON->PRESETCTRL),
            ssp0ClockDivider(LPC_SYSCON->SSP0CLKDIV),
            ssp1ClockDivider(LPC_SYSCON->SSP1CLKDIV),
            ssp0(save(LPC_SSP0)),
            ssp1(save(LPC_SSP1)),
            interruptSetEnable(NVIC->ISER[0]),
            interruptClearEnable(NVIC->ICER[0])
        {
            for (size_t i = 0; i < PRIORITY_REGISTERS; i++)
            {
                savedPriorities[i] = NVIC->IP[i];
            }
            NVIC->ISER[0] = 0;
            NVIC->ICER[0] = 0;
            LPC_SYSCON->SYSAHBCLKCTRL = SYSAHBCLKCTRL_IOCON_Msk;
            LPC_SYSCON->PRESETCTRL = PRESETCTRL_I2C_RST_N_Msk;
            LPC_SYSCON->SSP0CLKDIV = UNTOUCHED;
            LPC_SYSCON->SSP1CLKDIV = UNTOUCHED;
            clear(LPC_SSP0);
            clear(LPC_SSP1);
        }

        ~SspRegisterScope()
        {
            LPC_SYSCON->SYSAHBCLKCTRL = ahbClock;
            LPC_SYSCON->PRESETCTRL = peripheralReset;
            LPC_SYSCON->SSP0CLKDIV = ssp0ClockDivider;
            LPC_SYSCON->SSP1CLKDIV = ssp1ClockDivider;
            restore(LPC_SSP0, ssp0);
            restore(LPC_SSP1, ssp1);
            for (size_t i = 0; i < PRIORITY_REGISTERS; i++)
            {
                NVIC->IP[i] = savedPriorities[i];
            }
            NVIC->ISER[0] = interruptSetEnable;
            NVIC->ICER[0] = interruptClearEnable;
        }

        SspRegisterScope(const SspRegisterScope&) = delete;
        SspRegisterScope& operator=(const SspRegisterScope&) = delete;

    private:
        struct Ssp
        {
            uint32_t cr0;
            uint32_t cr1;
            uint32_t dr;
            uint32_t sr;
            uint32_t cpsr;
            uint32_t imsc;
            uint32_t icr;
        };

        static constexpr size_t PRIORITY_REGISTERS = sizeof(NVIC_Type::IP) / sizeof(NVIC_Type::IP[0]);

        uint32_t ahbClock;
        uint32_t peripheralReset;
        uint32_t ssp0ClockDivider;
        uint32_t ssp1ClockDivider;
        Ssp ssp0;
        Ssp ssp1;
        uint32_t interruptSetEnable;
        uint32_t interruptClearEnable;
        uint32_t savedPriorities[PRIORITY_REGISTERS] = {};

        static Ssp save(const LPC_SSP_TypeDef* ssp)
        {
            return {ssp->CR0, ssp->CR1, ssp->DR, ssp->SR, ssp->CPSR, ssp->IMSC, ssp->ICR};
        }

        static void restore(LPC_SSP_TypeDef* ssp, const Ssp& values)
        {
            ssp->CR0 = values.cr0;
            ssp->CR1 = values.cr1;
            ssp->DR = values.dr;
            ssp->SR = values.sr;
            ssp->CPSR = values.cpsr;
            ssp->IMSC = values.imsc;
            ssp->ICR = values.icr;
        }

        static void clear(LPC_SSP_TypeDef* ssp) { restore(ssp, {UNTOUCHED, UNTOUCHED, 0, 0, UNTOUCHED, 0, 0}); }
    };
} // namespace ssp_registers

#endif /* TEST_LIB_TEST_CASES_SSP_REGISTER_SCOPE_H_ */
