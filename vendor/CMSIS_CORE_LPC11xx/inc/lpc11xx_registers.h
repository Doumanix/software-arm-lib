/**
 * Register layout of the LPC111x system blocks (LPC1100XL series, e.g. LPC1115/303): SYSCON, PMU, IOCON, GPIO
 *
 * Written from the NXP user manual UM10398 (Rev. 12.4, 22 December 2016). Each block below names the chapter and
 * the table of its register overview; offsets, access, gaps and order of the members follow these tables. Access:
 * R -> __I, W -> __O, R/W -> __IO. Member and type names are the CMSIS names the callers use.
 *
 * Intermediate step: the other peripheral blocks are still defined in LPC11xx.h.
 *
 * The file defines no addresses and no instances. It needs the access qualifiers __I, __O and __IO of core_cm0.h
 * and is therefore read by LPC11xx.h after core_cm0.h. The interrupt numbers are in lpc11xx_irqn.h.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef __IO
#   error "lpc11xx_registers.h needs __I, __O and __IO of core_cm0.h: include LPC11xx.h instead of this file"
#endif

#ifndef LPC11XX_REGISTERS_H_
#define LPC11XX_REGISTERS_H_

#include <stddef.h>
#include <stdint.h>

// Compile time check of the layout, for C (C11) and C++ translation units
#ifdef __cplusplus
#   define LPC11XX_ASSERT(cond, msg) static_assert(cond, msg)
#else
#   define LPC11XX_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

// Member at the given offset, or block of the given size
#define LPC11XX_AT(type, member, offset) LPC11XX_ASSERT(offsetof(type, member) == (offset), #type "." #member)
#define LPC11XX_SIZE(type, size) LPC11XX_ASSERT(sizeof(type) == (size), "size of " #type)

/**
 * SYSCON system configuration, chapter 3, Table 7 (base 0x4004 8000).
 * 0x210..0x22C are reserved in Table 7 and therefore a gap here.
 */
typedef struct
{
    __IO uint32_t SYSMEMREMAP;      // 0x000
    __IO uint32_t PRESETCTRL;       // 0x004
    __IO uint32_t SYSPLLCTRL;       // 0x008
    __I  uint32_t SYSPLLSTAT;       // 0x00C
         uint32_t gap_010[4];
    __IO uint32_t SYSOSCCTRL;       // 0x020
    __IO uint32_t WDTOSCCTRL;       // 0x024
    __IO uint32_t IRCCTRL;          // 0x028
         uint32_t gap_02c;
    __IO uint32_t SYSRSTSTAT;       // 0x030
         uint32_t gap_034[3];
    __IO uint32_t SYSPLLCLKSEL;     // 0x040
    __IO uint32_t SYSPLLCLKUEN;     // 0x044
         uint32_t gap_048[10];
    __IO uint32_t MAINCLKSEL;       // 0x070
    __IO uint32_t MAINCLKUEN;       // 0x074
    __IO uint32_t SYSAHBCLKDIV;     // 0x078
         uint32_t gap_07c;
    __IO uint32_t SYSAHBCLKCTRL;    // 0x080
         uint32_t gap_084[4];
    __IO uint32_t SSP0CLKDIV;       // 0x094
    __IO uint32_t UARTCLKDIV;       // 0x098
    __IO uint32_t SSP1CLKDIV;       // 0x09C
         uint32_t gap_0a0[12];
    __IO uint32_t WDTCLKSEL;        // 0x0D0
    __IO uint32_t WDTCLKUEN;        // 0x0D4
    __IO uint32_t WDTCLKDIV;        // 0x0D8
         uint32_t gap_0dc;
    __IO uint32_t CLKOUTCLKSEL;     // 0x0E0
    __IO uint32_t CLKOUTUEN;        // 0x0E4
    __IO uint32_t CLKOUTDIV;        // 0x0E8, CLKOUTCLKDIV in the manual
         uint32_t gap_0ec[5];
    __I  uint32_t PIOPORCAP0;       // 0x100
    __I  uint32_t PIOPORCAP1;       // 0x104
         uint32_t gap_108[18];
    __IO uint32_t BODCTRL;          // 0x150
    __IO uint32_t SYSTCKCAL;        // 0x154
         uint32_t gap_158[6];
    __IO uint32_t IRQLATENCY;       // 0x170
    __IO uint32_t NMISRC;           // 0x174
         uint32_t gap_178[34];
    __IO uint32_t STARTAPRP0;       // 0x200
    __IO uint32_t STARTERP0;        // 0x204
    __O  uint32_t STARTRSRP0CLR;    // 0x208
    __I  uint32_t STARTSRP0;        // 0x20C
         uint32_t gap_210[8];
    __IO uint32_t PDSLEEPCFG;       // 0x230
    __IO uint32_t PDAWAKECFG;       // 0x234
    __IO uint32_t PDRUNCFG;         // 0x238
         uint32_t gap_23c[110];
    __I  uint32_t DEVICE_ID;        // 0x3F4
} LPC_SYSCON_TypeDef;

LPC11XX_AT(LPC_SYSCON_TypeDef, SYSMEMREMAP, 0x000);
LPC11XX_AT(LPC_SYSCON_TypeDef, PRESETCTRL, 0x004);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSPLLCTRL, 0x008);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSPLLSTAT, 0x00C);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSOSCCTRL, 0x020);
LPC11XX_AT(LPC_SYSCON_TypeDef, WDTOSCCTRL, 0x024);
LPC11XX_AT(LPC_SYSCON_TypeDef, IRCCTRL, 0x028);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSRSTSTAT, 0x030);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSPLLCLKSEL, 0x040);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSPLLCLKUEN, 0x044);
LPC11XX_AT(LPC_SYSCON_TypeDef, MAINCLKSEL, 0x070);
LPC11XX_AT(LPC_SYSCON_TypeDef, MAINCLKUEN, 0x074);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSAHBCLKDIV, 0x078);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSAHBCLKCTRL, 0x080);
LPC11XX_AT(LPC_SYSCON_TypeDef, SSP0CLKDIV, 0x094);
LPC11XX_AT(LPC_SYSCON_TypeDef, UARTCLKDIV, 0x098);
LPC11XX_AT(LPC_SYSCON_TypeDef, SSP1CLKDIV, 0x09C);
LPC11XX_AT(LPC_SYSCON_TypeDef, WDTCLKSEL, 0x0D0);
LPC11XX_AT(LPC_SYSCON_TypeDef, WDTCLKUEN, 0x0D4);
LPC11XX_AT(LPC_SYSCON_TypeDef, WDTCLKDIV, 0x0D8);
LPC11XX_AT(LPC_SYSCON_TypeDef, CLKOUTCLKSEL, 0x0E0);
LPC11XX_AT(LPC_SYSCON_TypeDef, CLKOUTUEN, 0x0E4);
LPC11XX_AT(LPC_SYSCON_TypeDef, CLKOUTDIV, 0x0E8);
LPC11XX_AT(LPC_SYSCON_TypeDef, PIOPORCAP0, 0x100);
LPC11XX_AT(LPC_SYSCON_TypeDef, PIOPORCAP1, 0x104);
LPC11XX_AT(LPC_SYSCON_TypeDef, BODCTRL, 0x150);
LPC11XX_AT(LPC_SYSCON_TypeDef, SYSTCKCAL, 0x154);
LPC11XX_AT(LPC_SYSCON_TypeDef, IRQLATENCY, 0x170);
LPC11XX_AT(LPC_SYSCON_TypeDef, NMISRC, 0x174);
LPC11XX_AT(LPC_SYSCON_TypeDef, STARTAPRP0, 0x200);
LPC11XX_AT(LPC_SYSCON_TypeDef, STARTERP0, 0x204);
LPC11XX_AT(LPC_SYSCON_TypeDef, STARTRSRP0CLR, 0x208);
LPC11XX_AT(LPC_SYSCON_TypeDef, STARTSRP0, 0x20C);
LPC11XX_AT(LPC_SYSCON_TypeDef, PDSLEEPCFG, 0x230);
LPC11XX_AT(LPC_SYSCON_TypeDef, PDAWAKECFG, 0x234);
LPC11XX_AT(LPC_SYSCON_TypeDef, PDRUNCFG, 0x238);
LPC11XX_AT(LPC_SYSCON_TypeDef, DEVICE_ID, 0x3F4);
LPC11XX_SIZE(LPC_SYSCON_TypeDef, 0x3F8);

/**
 * PMU power management unit, chapter 4, Table 49 (base 0x4003 8000).
 */
typedef struct
{
    __IO uint32_t PCON;             // 0x000
    __IO uint32_t GPREG0;           // 0x004
    __IO uint32_t GPREG1;           // 0x008
    __IO uint32_t GPREG2;           // 0x00C
    __IO uint32_t GPREG3;           // 0x010
    __IO uint32_t GPREG4;           // 0x014
} LPC_PMU_TypeDef;

LPC11XX_AT(LPC_PMU_TypeDef, PCON, 0x000);
LPC11XX_AT(LPC_PMU_TypeDef, GPREG0, 0x004);
LPC11XX_AT(LPC_PMU_TypeDef, GPREG1, 0x008);
LPC11XX_AT(LPC_PMU_TypeDef, GPREG2, 0x00C);
LPC11XX_AT(LPC_PMU_TypeDef, GPREG3, 0x010);
LPC11XX_AT(LPC_PMU_TypeDef, GPREG4, 0x014);
LPC11XX_SIZE(LPC_PMU_TypeDef, 0x018);

/**
 * IOCON pin configuration of the LPC1100XL series, chapter 8, Table 104 (base 0x4004 4000).
 * The order is the register order of the manual, not the pin order. The reserved word at 0x004 keeps the name
 * RESERVED0 as an array of one word: platform.cpp takes its offset for the pins that port 3 does not have, and the
 * host tests compare against RESERVED0[0].
 */
typedef struct
{
    __IO uint32_t PIO2_6;           // 0x000
         uint32_t RESERVED0[1];     // 0x004 reserved
    __IO uint32_t PIO2_0;           // 0x008
    __IO uint32_t RESET_PIO0_0;     // 0x00C
    __IO uint32_t PIO0_1;           // 0x010
    __IO uint32_t PIO1_8;           // 0x014
    __IO uint32_t SSEL1_LOC;        // 0x018
    __IO uint32_t PIO0_2;           // 0x01C
    __IO uint32_t PIO2_7;           // 0x020
    __IO uint32_t PIO2_8;           // 0x024
    __IO uint32_t PIO2_1;           // 0x028
    __IO uint32_t PIO0_3;           // 0x02C
    __IO uint32_t PIO0_4;           // 0x030
    __IO uint32_t PIO0_5;           // 0x034
    __IO uint32_t PIO1_9;           // 0x038
    __IO uint32_t PIO3_4;           // 0x03C
    __IO uint32_t PIO2_4;           // 0x040
    __IO uint32_t PIO2_5;           // 0x044
    __IO uint32_t PIO3_5;           // 0x048
    __IO uint32_t PIO0_6;           // 0x04C
    __IO uint32_t PIO0_7;           // 0x050
    __IO uint32_t PIO2_9;           // 0x054
    __IO uint32_t PIO2_10;          // 0x058
    __IO uint32_t PIO2_2;           // 0x05C
    __IO uint32_t PIO0_8;           // 0x060
    __IO uint32_t PIO0_9;           // 0x064
    __IO uint32_t SWCLK_PIO0_10;    // 0x068
    __IO uint32_t PIO1_10;          // 0x06C
    __IO uint32_t PIO2_11;          // 0x070
    __IO uint32_t R_PIO0_11;        // 0x074
    __IO uint32_t R_PIO1_0;         // 0x078
    __IO uint32_t R_PIO1_1;         // 0x07C
    __IO uint32_t R_PIO1_2;         // 0x080
    __IO uint32_t PIO3_0;           // 0x084
    __IO uint32_t PIO3_1;           // 0x088
    __IO uint32_t PIO2_3;           // 0x08C
    __IO uint32_t SWDIO_PIO1_3;     // 0x090
    __IO uint32_t PIO1_4;           // 0x094
    __IO uint32_t PIO1_11;          // 0x098
    __IO uint32_t PIO3_2;           // 0x09C
    __IO uint32_t PIO1_5;           // 0x0A0
    __IO uint32_t PIO1_6;           // 0x0A4
    __IO uint32_t PIO1_7;           // 0x0A8
    __IO uint32_t PIO3_3;           // 0x0AC
    __IO uint32_t SCK_LOC;          // 0x0B0, SCK0_LOC in the manual
    __IO uint32_t DSR_LOC;          // 0x0B4
    __IO uint32_t DCD_LOC;          // 0x0B8
    __IO uint32_t RI_LOC;           // 0x0BC
    __IO uint32_t CT16B0_CAP0_LOC;  // 0x0C0
    __IO uint32_t SCK1_LOC;         // 0x0C4
    __IO uint32_t MISO1_LOC;        // 0x0C8
    __IO uint32_t MOSI1_LOC;        // 0x0CC
    __IO uint32_t CT32B0_CAP0_LOC;  // 0x0D0
    __IO uint32_t RXD_LOC;          // 0x0D4
} LPC_IOCON_TypeDef;

LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_6, 0x000);
LPC11XX_AT(LPC_IOCON_TypeDef, RESERVED0, 0x004);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_0, 0x008);
LPC11XX_AT(LPC_IOCON_TypeDef, RESET_PIO0_0, 0x00C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_1, 0x010);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_8, 0x014);
LPC11XX_AT(LPC_IOCON_TypeDef, SSEL1_LOC, 0x018);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_2, 0x01C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_7, 0x020);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_8, 0x024);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_1, 0x028);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_3, 0x02C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_4, 0x030);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_5, 0x034);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_9, 0x038);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO3_4, 0x03C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_4, 0x040);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_5, 0x044);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO3_5, 0x048);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_6, 0x04C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_7, 0x050);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_9, 0x054);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_10, 0x058);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_2, 0x05C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_8, 0x060);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO0_9, 0x064);
LPC11XX_AT(LPC_IOCON_TypeDef, SWCLK_PIO0_10, 0x068);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_10, 0x06C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_11, 0x070);
LPC11XX_AT(LPC_IOCON_TypeDef, R_PIO0_11, 0x074);
LPC11XX_AT(LPC_IOCON_TypeDef, R_PIO1_0, 0x078);
LPC11XX_AT(LPC_IOCON_TypeDef, R_PIO1_1, 0x07C);
LPC11XX_AT(LPC_IOCON_TypeDef, R_PIO1_2, 0x080);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO3_0, 0x084);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO3_1, 0x088);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO2_3, 0x08C);
LPC11XX_AT(LPC_IOCON_TypeDef, SWDIO_PIO1_3, 0x090);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_4, 0x094);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_11, 0x098);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO3_2, 0x09C);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_5, 0x0A0);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_6, 0x0A4);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO1_7, 0x0A8);
LPC11XX_AT(LPC_IOCON_TypeDef, PIO3_3, 0x0AC);
LPC11XX_AT(LPC_IOCON_TypeDef, SCK_LOC, 0x0B0);
LPC11XX_AT(LPC_IOCON_TypeDef, DSR_LOC, 0x0B4);
LPC11XX_AT(LPC_IOCON_TypeDef, DCD_LOC, 0x0B8);
LPC11XX_AT(LPC_IOCON_TypeDef, RI_LOC, 0x0BC);
LPC11XX_AT(LPC_IOCON_TypeDef, CT16B0_CAP0_LOC, 0x0C0);
LPC11XX_AT(LPC_IOCON_TypeDef, SCK1_LOC, 0x0C4);
LPC11XX_AT(LPC_IOCON_TypeDef, MISO1_LOC, 0x0C8);
LPC11XX_AT(LPC_IOCON_TypeDef, MOSI1_LOC, 0x0CC);
LPC11XX_AT(LPC_IOCON_TypeDef, CT32B0_CAP0_LOC, 0x0D0);
LPC11XX_AT(LPC_IOCON_TypeDef, RXD_LOC, 0x0D4);
LPC11XX_SIZE(LPC_IOCON_TypeDef, 0x0D8);

/**
 * GPIO port n, chapter 12, Table 173 (port n at 0x5000 0000 + n * 0x1 0000).
 * GPIOnDATA 0x0000..0x3FF8: address bits 13:2 mask the pins that a read or write affects, so word i of
 * MASKED_ACCESS reaches the pins set in i. Word 0x3FFC (all pins) is DATA.
 */
typedef struct
{
    union
    {
        __IO uint32_t MASKED_ACCESS[0x1000];     // 0x0000..0x3FFC
        __extension__ struct
        {
                 uint32_t gap_0000[0xFFF];
            __IO uint32_t DATA;                 // 0x3FFC
        };
    };
         uint32_t gap_4000[0x1000];             // 0x4000..0x7FFC
    __IO uint32_t DIR;                          // 0x8000
    __IO uint32_t IS;                           // 0x8004
    __IO uint32_t IBE;                          // 0x8008
    __IO uint32_t IEV;                          // 0x800C
    __IO uint32_t IE;                           // 0x8010
    __I  uint32_t RIS;                          // 0x8014
    __I  uint32_t MIS;                          // 0x8018
    __O  uint32_t IC;                           // 0x801C
} LPC_GPIO_TypeDef;

LPC11XX_AT(LPC_GPIO_TypeDef, MASKED_ACCESS, 0x0000);
LPC11XX_AT(LPC_GPIO_TypeDef, DATA, 0x3FFC);
LPC11XX_AT(LPC_GPIO_TypeDef, DIR, 0x8000);
LPC11XX_AT(LPC_GPIO_TypeDef, IS, 0x8004);
LPC11XX_AT(LPC_GPIO_TypeDef, IBE, 0x8008);
LPC11XX_AT(LPC_GPIO_TypeDef, IEV, 0x800C);
LPC11XX_AT(LPC_GPIO_TypeDef, IE, 0x8010);
LPC11XX_AT(LPC_GPIO_TypeDef, RIS, 0x8014);
LPC11XX_AT(LPC_GPIO_TypeDef, MIS, 0x8018);
LPC11XX_AT(LPC_GPIO_TypeDef, IC, 0x801C);
LPC11XX_SIZE(LPC_GPIO_TypeDef, 0x8020);

#undef LPC11XX_AT
#undef LPC11XX_SIZE

#endif /* LPC11XX_REGISTERS_H_ */
