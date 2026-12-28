/**
 * Unit tests of SPI (sblib/src/spi.cpp) on the LPC11xx registers: constructor, begin(), end(), setClockDivider(),
 * setDataSize(), transfer() and the port of transferBlock()
 *
 * On the host the SSP and SYSCON registers only store values. The tests check the registers after each call against
 * the bits of the user manual (UM10398 Rev. 12.4, chapter 3 and 14), see ssp_register_scope.h. A FIFO is not
 * modelled: SR is 0 unless a test sets it, so the loops of transfer() on RNE and BSY end at once, and DR reads back
 * what was written last. transferBlock() is tested only in the asynchronous mode with a block that fits into the
 * transmit FIFO: there the call returns after the first fill of the FIFO. The synchronous mode would wait for
 * received frames that the model never delivers; the received frames and the interrupt service routine are not
 * tested.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/platform.h>
#include <sblib/spi.h>

#include "ssp_register_scope.h"

#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace ssp_registers;

namespace
{
    // The constructor divides the system clock by 2 in SSPnCLKDIV (UM10398 Table 22, 24) and the SSP clock by 2 in
    // CPSR (Table 213, even values 2..254); the bit rate is then PCLK / (CPSDVSR * (SCR + 1)) (Table 209). Values of
    // spi.cpp today (SSP0CLKDIV, SSP1CLKDIV and CPSR in the constructor)
    constexpr uint32_t SSP_CLOCK_DIVIDER = 2;
    constexpr uint32_t SSP_PRESCALER = 2;

    struct PortRegisters
    {
        int spiPort;
        LPC_SSP_TypeDef* ssp;
        LPC_SSP_TypeDef* otherSsp;
        volatile uint32_t* clockDivider;
        volatile uint32_t* otherClockDivider;
        uint32_t clockMsk;
        uint32_t resetMsk;
    };

    const std::vector<PortRegisters> PORTS{
            {SPI_PORT_0, LPC_SSP0, LPC_SSP1, &LPC_SYSCON->SSP0CLKDIV, &LPC_SYSCON->SSP1CLKDIV, SYSAHBCLKCTRL_SSP0_Msk,
             PRESETCTRL_SSP0_RST_N_Msk},
            {SPI_PORT_1, LPC_SSP1, LPC_SSP0, &LPC_SYSCON->SSP1CLKDIV, &LPC_SYSCON->SSP0CLKDIV, SYSAHBCLKCTRL_SSP1_Msk,
             PRESETCTRL_SSP1_RST_N_Msk},
    };
} // namespace

TEST_CASE("SPI constructor: clock, reset and frame format of the port", "[spi]")
{
    const PortRegisters& port = GENERATE(from_range(PORTS));
    const int mode = GENERATE(int{SPI_DEFAULT_MODE}, int{SPI_CPOL_HIGH | SPI_CPHASE_FALL});
    CAPTURE(port.spiPort, mode);
    const SspRegisterScope scope;

    const SPI spi(port.spiPort, mode);

    REQUIRE(LPC_SYSCON->SYSAHBCLKCTRL == (SYSAHBCLKCTRL_IOCON_Msk | SYSAHBCLKCTRL_GPIO_Msk | port.clockMsk));
    REQUIRE(LPC_SYSCON->PRESETCTRL == (PRESETCTRL_I2C_RST_N_Msk | port.resetMsk));
    // 8 bit frames, SPI frame format, CPOL and CPHA from the mode, serial clock rate 0 (divider 1)
    REQUIRE(port.ssp->CR0 == (static_cast<uint32_t>(mode) | dss(SPI_DATA_8BIT)));
    // master mode, disabled until begin()
    REQUIRE(port.ssp->CR1 == 0);
    REQUIRE(*port.clockDivider == SSP_CLOCK_DIVIDER);
    REQUIRE(port.ssp->CPSR == SSP_PRESCALER);
    REQUIRE(port.otherSsp->CR0 == UNTOUCHED);
    REQUIRE(port.otherSsp->CR1 == UNTOUCHED);
    REQUIRE(port.otherSsp->CPSR == UNTOUCHED);
    REQUIRE(*port.otherClockDivider == UNTOUCHED);
}

TEST_CASE("SPI mode values are the CPOL and CPHA bits of CR0", "[spi]")
{
    REQUIRE(static_cast<uint32_t>(SPI_CPOL_HIGH) == CR0_CPOL_Msk);
    REQUIRE(static_cast<uint32_t>(SPI_CPHASE_FALL) == CR0_CPHA_Msk);
}

TEST_CASE("SPI constructor: frame format in the field FRF of CR0", "[spi]")
{
    struct FrameFormat
    {
        int mode;
        uint32_t frf;
    };
    const FrameFormat format = GENERATE(FrameFormat{SPI_FORMAT_SPI, CR0_FRF_SPI},
                                        FrameFormat{SPI_FORMAT_TI, CR0_FRF_TI},
                                        FrameFormat{SPI_FORMAT_MICROWIRE, CR0_FRF_MICROWIRE});
    CAPTURE(format.mode);
    const SspRegisterScope scope;

    const SPI spi(SPI_PORT_0, format.mode);

    REQUIRE((LPC_SSP0->CR0 & CR0_FRF_Msk) == format.frf);
    REQUIRE((LPC_SSP0->CR0 & CR0_DSS_Msk) == dss(SPI_DATA_8BIT));
}

TEST_CASE("SPI begin and end: SSE in CR1, other bits kept", "[spi]")
{
    const PortRegisters& port = GENERATE(from_range(PORTS));
    CAPTURE(port.spiPort);
    const SspRegisterScope scope;
    const SPI spi(port.spiPort);
    port.ssp->CR1 = CR1_LBM_Msk;

    spi.begin();
    REQUIRE(port.ssp->CR1 == (CR1_LBM_Msk | CR1_SSE_Msk));

    spi.end();
    REQUIRE(port.ssp->CR1 == CR1_LBM_Msk);

    port.ssp->CR1 = CR1_ALL_Msk;
    spi.end();
    REQUIRE(port.ssp->CR1 == (CR1_ALL_Msk & ~CR1_SSE_Msk));
    REQUIRE(port.otherSsp->CR1 == UNTOUCHED);
}

TEST_CASE("SPI setClockDivider: SCR is the divider minus one, other bits kept", "[spi]")
{
    // The header allows the dividers 1..256 (spi.h, setClockDivider())
    const int divider = GENERATE(1, 2, 120, 256);
    const PortRegisters& port = GENERATE(from_range(PORTS));
    CAPTURE(divider, port.spiPort);
    const SspRegisterScope scope;
    const SPI spi(port.spiPort, SPI_CPOL_HIGH | SPI_CPHASE_FALL);
    spi.setDataSize(SPI_DATA_16BIT);
    const uint32_t before = port.ssp->CR0;

    spi.setClockDivider(divider);
    REQUIRE(port.ssp->CR0 == ((before & ~CR0_SCR_Msk) | scr(static_cast<uint32_t>(divider))));
}

TEST_CASE("SPI setDataSize: DSS is the number of bits minus one, other bits kept", "[spi]")
{
    const SpiDataSize size = GENERATE(SPI_DATA_4BIT, SPI_DATA_7BIT, SPI_DATA_8BIT, SPI_DATA_9BIT, SPI_DATA_16BIT);
    const PortRegisters& port = GENERATE(from_range(PORTS));
    CAPTURE(size, port.spiPort);
    const SspRegisterScope scope;
    const SPI spi(port.spiPort, SPI_CPOL_HIGH | SPI_CPHASE_FALL);
    constexpr int DIVIDER = 120;
    spi.setClockDivider(DIVIDER);
    const uint32_t before = port.ssp->CR0;

    spi.setDataSize(size);
    REQUIRE(port.ssp->CR0 == ((before & ~CR0_DSS_Msk) | dss(size)));
}

TEST_CASE("SPI transfer: interrupts cleared, value written to DR, DR returned", "[spi]")
{
    constexpr int SENT = 0x5A;
    const PortRegisters& port = GENERATE(from_range(PORTS));
    CAPTURE(port.spiPort);
    const SspRegisterScope scope;
    const SPI spi(port.spiPort);
    spi.begin();

    REQUIRE(spi.transfer(SENT) == SENT);
    REQUIRE(port.ssp->DR == static_cast<uint32_t>(SENT));
    REQUIRE(port.ssp->ICR == (ICR_RORIC_Msk | ICR_RTIC_Msk));
    REQUIRE(port.otherSsp->DR == 0);
    REQUIRE(port.otherSsp->ICR == 0);
}

TEST_CASE("SPI transferBlock: frames go to DR of the own port, the other port untouched", "[spi]")
{
    // SR with TNF and without RNE: the driver writes each frame to DR and reads none. The block fits into the
    // transmit FIFO (eight frames, UM10398 14.3), so the asynchronous call sends it in its first fill. DR keeps only
    // the last frame (ssp_register_scope.h).
    const std::vector<uint16_t> frames{0x1234, 0x5678, 0x9ABC};
    const PortRegisters& port = GENERATE(from_range(PORTS));
    CAPTURE(port.spiPort);
    const SspRegisterScope scope;
    SPI spi(port.spiPort);
    spi.begin();
    port.ssp->SR = SR_TNF_Msk;
    std::vector<uint16_t> sent = frames;

    spi.transferBlock(sent.data(), static_cast<int>(sent.size()), nullptr, true);

    REQUIRE(port.ssp->DR == frames.back());
    REQUIRE(port.otherSsp->DR == 0);
}
