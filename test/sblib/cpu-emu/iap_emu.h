/*
 *  iap_emu.h - Emulation of the In App Programming functions
 *
 *  Copyright (c) 2014 Martin Glueck <martin@mangari.org>
 *  Copyright (c) 2026 Doumanix <doumanix@gmx.de>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef IAP_EMU_H_
#define IAP_EMU_H_

#include <stdbool.h>
#include <stdint.h> // uintptr_t

#ifdef __cplusplus
extern "C"
{
#endif

enum IAP_Function
{
    I_PREPARE = 0,
    I_ERASE = 1,
    I_BLANK_CHECK = 2,
    I_RAM2FLASH = 3,
    I_COMPARE = 4,
    I_READ_UID = 5,
    I_ERASE_PAGE = 6
};

extern int iap_calls[7];

#define IAP_PROGRAM_LOG_SIZE 64
extern unsigned int iap_program_log[IAP_PROGRAM_LOG_SIZE]; //!< flash offsets of the last RAM to flash copies, in order
extern unsigned int iap_program_log_count;                 //!< number of entries in iap_program_log
extern unsigned int iap_fail_countdown; //!< 0: no error, n: the n-th following erase or RAM to flash call fails once
extern bool iap_fail_all; //!< true: every erase and RAM to flash call fails

/**
 * Fill the flash with value and reset the emulation: strict mode, program-on-dirty and erase counters, power cut,
 * part ID, page erase switch and PREPARE. It does not reset iap_calls, iap_program_log_count, iap_fail_countdown
 * and iap_fail_all; a test that uses them sets them itself.
 *
 * A writing call (IAP_ERASE, IAP_ERASE_PAGE, IAP_COPY_RAM2FLASH) checks its parameters and the PREPARE first. Only a
 * call that passes the checks counts for iap_fail_countdown and iap_fail_all; it ends with BUSY, uses up the PREPARE
 * and writes and logs nothing.
 */
void IAP_Init_Flash(unsigned char value);
void IAP_Call (uintptr_t * cmd, uintptr_t * stat);

// Initial value of the strict programming mode, IAP_Init_Flash() restores it
#ifndef IAP_EMU_STRICT_DEFAULT
#define IAP_EMU_STRICT_DEFAULT  false
#endif

/**
 * Switch the programming behaviour of IAP_COPY_RAM2FLASH.
 * Off (default): the RAM content replaces the flash content (memcpy).
 * On: like real flash, each byte is combined with AND (FLASH[i] &= ram[i]), bits only change from 1 to 0.
 */
void IAP_Emu_SetStrictProgram(bool strict);

/** Number of bytes that were programmed although they were not erased (not 0xFF) since IAP_Init_Flash(). */
unsigned int IAP_Emu_GetProgramOnDirty(void);

/** How often the flash page (FLASH_PAGE_SIZE bytes) was erased by IAP_ERASE_PAGE or as part of IAP_ERASE. */
unsigned int IAP_Emu_GetEraseCount(unsigned int page);

/** Set all erase counters to 0. IAP_Init_Flash() does it, too. */
void IAP_Emu_ResetEraseCounts(void);

// Part ID of the default part LPC1115/303 (LPC11xx.xml, match_ID)
#define IAP_EMU_PART_ID_LPC1115_303  0x00050080
// Part ID of LPC1114/302, a part without page erase (LPC11xx.xml, match_ID)
#define IAP_EMU_PART_ID_LPC1114_302  0x2540102B

/** Part ID that IAP_READ_PART_ID reports. IAP_Init_Flash() sets IAP_EMU_PART_ID_LPC1115_303. */
void IAP_Emu_SetPartId(uint32_t partId);

/**
 * Select whether the part knows IAP_ERASE_PAGE (command 59, LPC1100XL series only). If not, the command ends with
 * INVALID_COMMAND. IAP_Init_Flash() sets true.
 */
void IAP_Emu_SetPageEraseSupported(bool supported);

/** How the write operation that is hit by a power cut ends. */
typedef enum
{
    IAP_EMU_CUT_DROP,   //!< the operation is not executed at all
    IAP_EMU_CUT_HALF,   //!< only the first half of the bytes is executed
    IAP_EMU_CUT_PATTERN //!< the affected bytes contain IAP_EMU_CUT_PATTERN_BYTE (half erased/programmed)
} IAP_Emu_CutMode;

#define IAP_EMU_CUT_PATTERN_BYTE  0x5A

/**
 * Cut the power during the n-th following writing operation (IAP_ERASE, IAP_ERASE_PAGE, IAP_COPY_RAM2FLASH),
 * n = 1 is the next one, n = 0 disarms. That operation ends as selected by mode. All further writing
 * operations have no effect: the device under test is off. The flash content stays. To restart the device,
 * a test calls IAP_Emu_PowerOn() and creates its objects anew. IAP_Init_Flash() disarms, too.
 */
void IAP_Emu_PowerCutAfter(unsigned int n, IAP_Emu_CutMode mode);

/**
 * Switch the power on again after a power cut: writing operations work again. Flash content, erase counters,
 * modes, part ID and the page erase switch stay. A power cut that did not happen yet is disarmed.
 */
void IAP_Emu_PowerOn(void);

/** True if the power cut has happened since IAP_Emu_PowerCutAfter(). */
bool IAP_Emu_PowerCutOccurred(void);


// Size of a flash sector: 4k
#define SECTOR_SIZE  0x1000

// Size for smaller LPC1114 simulated flash: 32k (8 * 4k)
// #define FLASH_SIZE  0x8000

// Size for the simulated flash: 64k (16 * 4k), value for LPC1115.
// The MemMapper tests with wide allocation-table entries (MEMMAPPER_LARGE_INDICES) need physical
// page numbers above 255 and use the largest flash that iapFlashSize() can report: 512k (128 * 4k).
#ifdef MEMMAPPER_LARGE_INDICES
#define FLASH_SIZE  0x80000
#else
#define FLASH_SIZE  0x10000
#endif


#ifdef __cplusplus
}
#endif

#endif /* IAP_EMU_H_ */
