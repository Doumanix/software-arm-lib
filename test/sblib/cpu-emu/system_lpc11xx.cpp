#include "LPC11xx.h"
#include <string.h>
#include "iap_emu.h"
#include "sblib/platform.h"
#include "wait_hook.h"
#include <flush_pause.h>

SCB_Type           _SCB;
SysTick_Type       _SysTick;
NVIC_Type          _NVIC;

LPC_I2C_TypeDef    _LPC_I2C;
LPC_WDT_TypeDef    _LPC_WDT;
LPC_UART_TypeDef   _LPC_UART;
LPC_TMR_TypeDef    _LPC_TMR16B0;
LPC_TMR_TypeDef    _LPC_TMR16B1;
LPC_TMR_TypeDef    _LPC_TMR32B0;
LPC_TMR_TypeDef    _LPC_TMR32B1;
LPC_ADC_TypeDef    _LPC_ADC;
LPC_PMU_TypeDef    _LPC_PMU;
LPC_FLASHCTRL_Type _LPC_FLASHCTRL;
LPC_SSP_TypeDef    _LPC_SSP0;
LPC_SSP_TypeDef    _LPC_SSP1;
LPC_IOCON_TypeDef  _LPC_IOCON;
LPC_SYSCON_TypeDef _LPC_SYSCON;
LPC_GPIO_TypeDef   _LPC_GPIO0;
LPC_GPIO_TypeDef   _LPC_GPIO1;
LPC_GPIO_TypeDef   _LPC_GPIO2;
LPC_GPIO_TypeDef   _LPC_GPIO3;

namespace
{
    /** DONE in the data registers AD0DR0 to AD0DR7 of the ADC (UM10398 Table 367) */
    constexpr uint32_t ADC_DR_DONE_Msk = uint32_t{1} << 31;

    /**
     * @brief Sets the start values of the registers that the sblib divides by or waits for.
     *
     * SYSAHBCLKDIV gets its reset value 1 (UM10398 Table 20). Every data register of the ADC holds a finished
     * conversion with the result 0, so analogRead() ends and returns 0 until a test writes a result.
     */
    bool setRegisterStartValues()
    {
        _LPC_SYSCON.SYSAHBCLKDIV = 1;
        for (volatile uint32_t& dataRegister: _LPC_ADC.DR)
        {
            dataRegister = ADC_DR_DONE_Msk;
        }
        return true;
    }

    const bool REGISTER_START_VALUES_SET = setRegisterStartValues();
} // namespace


// Flash emulation array
unsigned char FLASH[FLASH_SIZE];

// System core clock
uint32_t SystemCoreClock = 48000000;
unsigned int wfiSystemTimeInc = 0;

// The clock registers are not emulated, SystemCoreClock keeps its value
void SystemCoreClockUpdate(void)
{
}


typedef enum
{
    IAP_PREPARE = 50,   /** Prepare sector(s) for write */
    IAP_COPY_RAM2FLASH, /** Copy RAM to Flash */
    IAP_ERASE,          /** Erase sector(s) */
    IAP_BLANK_CHECK,    /** Blank check sector(s) */
    IAP_READ_PART_ID,   /** Read chip part ID */
    IAP_READ_BOOT_VER,  /** Read chip boot code version */
    IAP_COMPARE,        /** Compare memory areas */
    IAP_REINVOKE_ISP,   /** Reinvoke ISP */
    IAP_READ_UID,       /** Read unique ID */
    IAP_ERASE_PAGE      /** Erase page(s) */
} IAP_Commands;

typedef enum
{
    CMD_SUCCESS,
    INVALID_COMMAND,
    SRC_ADDR_ERROR,
    DST_ADDR_ERROR,
    SRC_ADDR_NOT_MAPPED,
    DST_ADDR_NOT_MAPPED,
    COUNT_ERROR,
    INVALID_SECTOR,
    SECTOR_NOT_BLANK,
    SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION,
    COMPARE_ERROR,
    BUSY
} IAP_Status;

int iap_calls [7] = {0, 0, 0, 0, 0, 0, 0};

static unsigned int programOnDirty = 0;
static unsigned int cutRemaining = 0;
static IAP_Emu_CutMode cutMode = IAP_EMU_CUT_DROP;
static bool cutOccurred = false;
static unsigned int eraseCount[FLASH_SIZE / FLASH_PAGE_SIZE];
static uint32_t partId = IAP_EMU_PART_ID_LPC1115_303;
static bool pageEraseSupported = true;
static bool prepared = false;
static uintptr_t preparedFirst = 0;
static uintptr_t preparedLast = 0;

void IAP_Init_Flash(unsigned char value)
{
    memset(FLASH, value, FLASH_SIZE);
    programOnDirty = 0;
    cutRemaining = 0;
    cutOccurred = false;
    IAP_Emu_ResetEraseCounts();
    partId = IAP_EMU_PART_ID_LPC1115_303;
    pageEraseSupported = true;
    prepared = false;
}

void IAP_Emu_SetPartId(uint32_t id)
{
    partId = id;
}

void IAP_Emu_SetPageEraseSupported(bool supported)
{
    pageEraseSupported = supported;
}

unsigned int IAP_Emu_GetEraseCount(unsigned int page)
{
    if (page >= FLASH_SIZE / FLASH_PAGE_SIZE)
    {
        return 0;
    }
    return eraseCount [page];
}

void IAP_Emu_ResetEraseCounts(void)
{
    memset(eraseCount, 0, sizeof(eraseCount));
}

void IAP_Emu_PowerCutAfter(unsigned int n, IAP_Emu_CutMode mode)
{
    cutRemaining = n;
    cutMode = mode;
    cutOccurred = false;
}

void IAP_Emu_PowerOn(void)
{
    cutOccurred = false;
    cutRemaining = 0;
}

bool IAP_Emu_PowerCutOccurred(void)
{
    return cutOccurred;
}

typedef enum
{
    POWER_ON,  // the operation runs completely
    POWER_CUT, // the power is cut during this operation
    POWER_OFF  // the power was cut before, nothing happens
} PowerState;

// Called once per writing operation
static PowerState powerState(void)
{
    if (cutOccurred)
    {
        return POWER_OFF;
    }
    if (cutRemaining > 0)
    {
        cutRemaining--;
        if (cutRemaining == 0)
        {
            cutOccurred = true;
            return POWER_CUT;
        }
    }
    return POWER_ON;
}

// The hardware needs a PREPARE of the sectors before each erase or program, and the PREPARE is used up by that
// operation.
static bool sectorsPrepared(uintptr_t firstSector, uintptr_t lastSector)
{
    bool ok = prepared && firstSector >= preparedFirst && lastSector <= preparedLast;

    prepared = false;
    return ok;
}

// Every page that has an erased or disturbed byte wears out once
static void countErase(unsigned int from, unsigned int to)
{
    unsigned int page;

    for (page = from / FLASH_PAGE_SIZE; page <= (to - 1) / FLASH_PAGE_SIZE; page++)
    {
        eraseCount [page]++;
    }
}

// Erase the bytes from..to-1 (set to 0xFF)
static void eraseBytes(unsigned int from, unsigned int to)
{
    PowerState power = powerState();

    if (to > FLASH_SIZE)
    {
        to = FLASH_SIZE;
    }
    if (power == POWER_OFF || from >= to)
    {
        return;
    }
    if (power == POWER_CUT)
    {
        if (cutMode == IAP_EMU_CUT_DROP)
        {
            return;
        }
        if (cutMode == IAP_EMU_CUT_PATTERN)
        {
            countErase(from, to);
            memset(FLASH + from, IAP_EMU_CUT_PATTERN_BYTE, to - from);
            return;
        }
        to = from + (to - from) / 2;
        if (from >= to)
        {
            return;
        }
    }
    countErase(from, to);
    memset(FLASH + from, 0xFF, to - from);
}

unsigned int IAP_Emu_GetProgramOnDirty(void)
{
    return programOnDirty;
}

// Program size bytes. Real flash can only clear bits (1 -> 0), only an erase sets them again.
// A byte that is not erased (not 0xFF) cannot be programmed reliably, so it is counted.
static void programBytes(uint8_t * rom, const uint8_t * ram, unsigned int size)
{
    unsigned int i;
    PowerState power = powerState();

    if (power == POWER_OFF)
    {
        return;
    }
    if (power == POWER_CUT)
    {
        if (cutMode == IAP_EMU_CUT_DROP)
        {
            return;
        }
        if (cutMode == IAP_EMU_CUT_PATTERN)
        {
            memset(rom, IAP_EMU_CUT_PATTERN_BYTE, size);
            return;
        }
        size /= 2;
    }
    for (i = 0; i < size; i++)
    {
        if (rom [i] != 0xFF)
        {
            programOnDirty++;
        }
        rom [i] &= ram [i];
    }
}

unsigned int iap_program_log[IAP_PROGRAM_LOG_SIZE];
unsigned int iap_program_log_count = 0;
unsigned int iap_fail_countdown = 0;
bool iap_fail_all = false;

// Counts down iap_fail_countdown, true if this erase or RAM to flash call fails
static bool iapFails()
{
    if (iap_fail_all)
    {
        return true;
    }
    if (iap_fail_countdown == 0)
    {
        return false;
    }
    iap_fail_countdown--;
    return iap_fail_countdown == 0;
}

void IAP_Call (uintptr_t * cmd, uintptr_t * stat)
{
    unsigned int i;
    unsigned int end;
    uint8_t * rom;
    uint8_t * ram;

    * stat = CMD_SUCCESS;
    switch (* cmd)
    {
    case IAP_PREPARE :
        iap_calls [I_PREPARE]++;
        // like the hardware: a range behind the flash or with start > end prepares nothing
        if (* (cmd + 1) > * (cmd + 2) || * (cmd + 2) >= FLASH_SIZE / SECTOR_SIZE)
        {
            * stat = INVALID_SECTOR;
            prepared = false;
            break;
        }
        prepared = true;
        preparedFirst = * (cmd + 1);
        preparedLast  = * (cmd + 2);
        break;
    case IAP_ERASE :
        iap_calls [I_ERASE]++;
        // checked before the power cut, an invalid call is no writing operation
        if (* (cmd + 1) > * (cmd + 2))
        {
            * stat = INVALID_COMMAND;
            break;
        }
        if (* (cmd + 2) >= FLASH_SIZE / SECTOR_SIZE)
        {
            * stat = INVALID_SECTOR;
            break;
        }
        if (!sectorsPrepared (* (cmd + 1), * (cmd + 2)))
        {
            * stat = SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION;
            break;
        }
        if (iapFails())
        {
            * stat = BUSY;
            break;
        }
        i    =  * (cmd + 1)      * SECTOR_SIZE;
        end  = (* (cmd + 2) + 1) * SECTOR_SIZE;
        eraseBytes (i, end);
        break;
    case IAP_BLANK_CHECK :
        iap_calls [I_BLANK_CHECK]++;
        i    =  * (cmd + 1)      * SECTOR_SIZE;
        end  = (* (cmd + 2) + 1) * SECTOR_SIZE;
        if (i >= end)
        {
            * stat = INVALID_COMMAND;
            break;
        }
        for (; i < end; i++)
        {
            if (i >= FLASH_SIZE)
            {
                * stat = INVALID_SECTOR;
                break;
            }
            if (FLASH [i] != 0xFF)
            {
                * stat = SECTOR_NOT_BLANK;
                break;
            }
        }
        break;
    case IAP_COPY_RAM2FLASH :
        iap_calls [I_RAM2FLASH]++;
        rom = (uint8_t *) (* (cmd + 1));
        ram = (uint8_t *) (* (cmd + 2));
        i   = * (cmd + 3);
        // the same parameter checks as the hardware, destination relative to the start of the flash
        if (((uintptr_t) ram % 4) != 0)
        {
            * stat = SRC_ADDR_ERROR;
            break;
        }
        if ((((uintptr_t) rom - (uintptr_t) FLASH) % FLASH_PAGE_SIZE) != 0)
        {
            * stat = DST_ADDR_ERROR;
            break;
        }
        if (i != 256 && i != 512 && i != 1024 && i != 4096)
        {
            * stat = COUNT_ERROR;
            break;
        }
        if ((uintptr_t) rom < (uintptr_t) FLASH || (uintptr_t) rom - (uintptr_t) FLASH >= FLASH_SIZE
                || i > FLASH_SIZE - ((uintptr_t) rom - (uintptr_t) FLASH))
        {
            * stat = DST_ADDR_NOT_MAPPED;
            break;
        }
        end = (uintptr_t) rom - (uintptr_t) FLASH;
        if (!sectorsPrepared (end / SECTOR_SIZE, (end + i - 1) / SECTOR_SIZE))
        {
            * stat = SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION;
            break;
        }
        if (iapFails())
        {
            * stat = BUSY;
            break;
        }
        programBytes (rom, ram, i);
        if (iap_program_log_count < IAP_PROGRAM_LOG_SIZE)
        {
            iap_program_log[iap_program_log_count++] = static_cast<unsigned int>(rom - FLASH);
        }
        break;
    case IAP_COMPARE :
        iap_calls [I_COMPARE]++;
        rom = (uint8_t *) (* (cmd + 1));
        ram = (uint8_t *) (* (cmd + 2));
        i   = * (cmd + 3);
        if (memcmp (rom, ram, i) != 0)
        {
            * stat = COMPARE_ERROR;
        }
        break;

    case IAP_READ_UID:
    {
        iap_calls [I_READ_UID]++;
        uint8_t guid[16] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16};
        cmd += 6; //points now to p.res
        memcpy(cmd, &guid, 16);
        break;
    }

    case IAP_READ_PART_ID:
        // the result starts behind cmd[5] (stat), like in IAP_Parameter
        *(cmd + 6) = partId;
        break;

    case IAP_ERASE_PAGE:
        iap_calls [I_ERASE_PAGE]++;
        if (!pageEraseSupported)
        {
            * stat = INVALID_COMMAND;
            break;
        }
        i =  *(cmd + 1) * FLASH_PAGE_SIZE;        // start page number
        end = (*(cmd + 2) + 1) * FLASH_PAGE_SIZE; // end page number
        if (*(cmd + 1) > *(cmd + 2))
        {
            * stat = INVALID_COMMAND;
            break;
        }
        if (end > FLASH_SIZE)
        {
            * stat = INVALID_SECTOR;
            break;
        }
        if (!sectorsPrepared(i / SECTOR_SIZE, (end - 1) / SECTOR_SIZE))
        {
            * stat = SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION;
            break;
        }
        if (iapFails())
        {
            * stat = BUSY;
            break;
        }
        eraseBytes(i, end);
        break;

    default:
        * stat = INVALID_COMMAND;
    }
}

extern unsigned int millis();
extern void setMillis(unsigned int newSystemTime);

void _test_wfi(void)
{
    // delay() waits here: the models and the simulated time advance in the waiting thread (wait_hook.h)
    runWaitHooks();
    setMillis(millis() + wfiSystemTimeInc);
}

void _test_delay_microseconds(void)
{
    // delayMicroseconds() waits here: the models act, the simulated time stays (a few microseconds are no millisecond)
    runWaitHooks();
}

// Declared in flush_pause.h. Here and not in a file of its own: the sblib refers to it, and this object is in
// every test program (_test_wfi), also where the linker reads the sblib-test library before the sblib.
bool testFlushPauseEnabled = false;
