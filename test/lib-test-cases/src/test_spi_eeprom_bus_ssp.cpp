/**
 * Unit tests of SpiEepromBusSsp (sblib/src/spi_eeprom.cpp), the SSP port behind the SPI EEPROM driver: pins, chip
 * select and port setup of begin(), select() and deselect()
 *
 * On the host the SSP, SYSCON, IOCON and GPIO registers only store values. The tests check them against the bits of
 * the user manual (UM10398 Rev. 12.4, chapter 3, 7 and 14). transfer() needs a receive FIFO that fills while it
 * sends; the host has none, so transfer() is not tested here.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/digital_pin.h>
#include <sblib/platform.h>
#include <sblib/spi_eeprom.h>

#include "ssp_register_scope.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace ssp_registers;

namespace
{
    // Pins of SSP0 in the tests of SpiEepromBusSsp, with the IOCON function of SSP0 (UM10398 Table 75, 80, 81)
    constexpr uint32_t PIN_CLOCK = PIO0_6;
    constexpr uint32_t PIN_MISO = PIO0_8;
    constexpr uint32_t PIN_MOSI = PIO0_9;
    constexpr uint32_t PIN_SELECT = PIO0_2;
    constexpr uint32_t FUNC_PIO = 0x0;
    constexpr uint32_t FUNC_SCK0_AT_PIO0_6 = 0x2;
    constexpr uint32_t FUNC_MISO0_AT_PIO0_8 = 0x1;
    constexpr uint32_t FUNC_MOSI0_AT_PIO0_9 = 0x1;
    // IOCON FUNC field (bits 2:0) and IOCON_SCK_LOC value for SCK0 at PIO0_6 (UM10398 Table 100)
    constexpr uint32_t IOCON_FUNC_Msk = 0x7;
    constexpr uint32_t SCK_LOC_PIO0_6 = 0x2;

    // SPI clock of the chip, spi_eeprom.h: 12 MHz at a 48 MHz system clock. Bit frequency = system clock /
    // SSPnCLKDIV / (CPSDVSR * (SCR + 1)) (UM10398 Table 22 and Table 209)
    constexpr uint32_t SYSTEM_CLOCK_HZ = 48000000;
    constexpr uint32_t EEPROM_SPI_CLOCK_HZ = 12000000;

    uint32_t ioconFunction(const uint32_t pin)
    {
        uint32_t iocon = 0;
        switch (pin)
        {
            case PIN_CLOCK:
                iocon = LPC_IOCON->PIO0_6;
                break;
            case PIN_MISO:
                iocon = LPC_IOCON->PIO0_8;
                break;
            case PIN_MOSI:
                iocon = LPC_IOCON->PIO0_9;
                break;
            default:
                iocon = LPC_IOCON->PIO0_2;
                break;
        }
        return iocon & IOCON_FUNC_Msk;
    }

    bool isOutput(const uint32_t pin)
    {
        return (LPC_GPIO0->DIR & digitalPinToBitMask(pin)) != 0;
    }

    /**
     * @brief Saves the pin registers SpiEepromBusSsp::begin() writes and restores them at the end of the test case;
     *        in between the pins start as inputs with IOCON function 0 and chip select low.
     */
    class PinRegisterScope
    {
    public:
        PinRegisterScope() :
            clock(LPC_IOCON->PIO0_6),
            miso(LPC_IOCON->PIO0_8),
            mosi(LPC_IOCON->PIO0_9),
            select(LPC_IOCON->PIO0_2),
            sckLocation(LPC_IOCON->SCK_LOC),
            direction(LPC_GPIO0->DIR),
            selectLevel(LPC_GPIO0->MASKED_ACCESS[SELECT_Msk])
        {
            LPC_IOCON->PIO0_6 = 0;
            LPC_IOCON->PIO0_8 = 0;
            LPC_IOCON->PIO0_9 = 0;
            LPC_IOCON->PIO0_2 = 0;
            LPC_IOCON->SCK_LOC = 0;
            LPC_GPIO0->DIR = 0;
            LPC_GPIO0->MASKED_ACCESS[SELECT_Msk] = 0;
        }

        ~PinRegisterScope()
        {
            LPC_IOCON->PIO0_6 = clock;
            LPC_IOCON->PIO0_8 = miso;
            LPC_IOCON->PIO0_9 = mosi;
            LPC_IOCON->PIO0_2 = select;
            LPC_IOCON->SCK_LOC = sckLocation;
            LPC_GPIO0->DIR = direction;
            LPC_GPIO0->MASKED_ACCESS[SELECT_Msk] = selectLevel;
        }

        PinRegisterScope(const PinRegisterScope&) = delete;
        PinRegisterScope& operator=(const PinRegisterScope&) = delete;

    private:
        static constexpr uint32_t SELECT_Msk = digitalPinToBitMask(PIN_SELECT);

        uint32_t clock;
        uint32_t miso;
        uint32_t mosi;
        uint32_t select;
        uint32_t sckLocation;
        uint32_t direction;
        uint32_t selectLevel;
    };
} // namespace

TEST_CASE("SpiEepromBusSsp begin: SSP0 pins, chip deselected, port enabled in mode 0", "[spi]")
{
    const SspRegisterScope sspScope;
    const PinRegisterScope pinScope;
    SpiEepromBusSsp bus(SPI_PORT_0, PIN_CLOCK, PIN_MISO, PIN_MOSI, PIN_SELECT);

    bus.begin();

    // The master drives SCK and MOSI and receives MISO (UM10398 Table 210, MS); chip select is a GPIO output
    REQUIRE(isOutput(PIN_CLOCK));
    REQUIRE_FALSE(isOutput(PIN_MISO));
    REQUIRE(isOutput(PIN_MOSI));
    REQUIRE(isOutput(PIN_SELECT));
    REQUIRE(ioconFunction(PIN_CLOCK) == FUNC_SCK0_AT_PIO0_6);
    REQUIRE(LPC_IOCON->SCK_LOC == SCK_LOC_PIO0_6);
    REQUIRE(ioconFunction(PIN_MISO) == FUNC_MISO0_AT_PIO0_8);
    REQUIRE(ioconFunction(PIN_MOSI) == FUNC_MOSI0_AT_PIO0_9);
    REQUIRE(ioconFunction(PIN_SELECT) == FUNC_PIO);
    // The chip is deselected after begin() (spi_eeprom.h), chip select is active low
    REQUIRE(digitalRead(PIN_SELECT));

    // SPI mode 0 (CPOL 0, CPHA 0), 8 bit frames, port enabled
    REQUIRE((LPC_SSP0->CR0 & (CR0_CPOL_Msk | CR0_CPHA_Msk)) == 0);
    REQUIRE((LPC_SSP0->CR0 & CR0_DSS_Msk) == dss(SPI_DATA_8BIT));
    REQUIRE((LPC_SSP0->CR1 & CR1_SSE_Msk) != 0);
    const uint32_t serialClockRate = ((LPC_SSP0->CR0 & CR0_SCR_Msk) >> CR0_SCR_Pos) + 1;
    REQUIRE(LPC_SYSCON->SSP0CLKDIV * LPC_SSP0->CPSR * serialClockRate == SYSTEM_CLOCK_HZ / EEPROM_SPI_CLOCK_HZ);
}

TEST_CASE("SpiEepromBusSsp select and deselect: chip select low and high", "[spi]")
{
    const SspRegisterScope sspScope;
    const PinRegisterScope pinScope;
    SpiEepromBusSsp bus(SPI_PORT_0, PIN_CLOCK, PIN_MISO, PIN_MOSI, PIN_SELECT);
    bus.begin();

    bus.select();
    REQUIRE_FALSE(digitalRead(PIN_SELECT));
    REQUIRE(isOutput(PIN_SELECT));

    bus.deselect();
    REQUIRE(digitalRead(PIN_SELECT));
    REQUIRE(isOutput(PIN_SELECT));
}
