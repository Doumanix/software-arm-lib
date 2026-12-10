/*
 * Flash model controls for host tests.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_FLASH_SIM_H_
#define SBLIB_TEST_RP2350_FLASH_SIM_H_
#include <cstdint>
#include <vector>
extern uint8_t FLASH[];
namespace sim
{
    /** What a power failure does to the SDK call that it hits (like IAP_Emu_CutMode of the LPC emulator). */
    enum class Cut
    {
        Drop,   //!< the call has no effect
        Half,   //!< the first half of the range is erased or programmed, see powerCutAfter() for a program
        Pattern //!< the range reads 0x5A afterwards
    };

    /** One SDK call of flash_range_erase() or flash_range_program(). */
    struct FlashCall
    {
        bool erase;
        uint32_t offset;
        uint32_t count;
        bool effective; //!< false after a power failure, until restart()
    };

    void resetFlash();
    extern bool failErase;
    extern bool failProgram;
    extern uint32_t eraseCalls;
    extern uint32_t programCalls;
    extern uint32_t programOnDirty;    //!< programmed bytes that were not 0xFF
    extern std::vector<FlashCall> log; //!< every SDK call since resetFlash()

    /** Erases that took effect (also half or pattern) per 4 KiB sector of the array. */
    uint32_t sectorErases(uint32_t sector);

    /**
     * Every erase or program call that touches this sector of the array fails its verification (-1: none). A failed
     * program leaves the first byte it would change as it is, it never sets a bit to 1.
     */
    extern int badSector;

    /** Bit n-1 of @p mask: the n-th erase or program call from now on fails its verification (like failErase). */
    void failCalls(uint32_t mask);

    /**
     * The n-th erase or program call from now on (n >= 1) hits a power failure. Later calls have no effect.
     * @param bytes  with Cut::Half a program call ends after this many bytes, 0: after half of the range
     */
    void powerCutAfter(uint32_t n, Cut mode, uint32_t bytes = 0);
    bool powerCutOccurred();
    /** The power returns: flash calls take effect again, a pending cut is dropped. The flash keeps its content. */
    void restart();
} // namespace sim
#endif
