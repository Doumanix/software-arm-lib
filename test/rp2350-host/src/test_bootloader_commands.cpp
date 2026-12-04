/*
 * Host tests of the bootloader commands on the RP2350 (sblib/src/internal/bootloader_commands.cpp): there is no
 * Selfbus bootloader for the RP2350.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "sblib/internal/bootloader_commands.h"

#include <cstdint>

#include <catch.hpp>

namespace
{

    // A_Restart of the Selfbus bootloader: Master Reset with the Erase Code 07h "Factory Reset without IA"
    // (KNX 03_05_02 v02.01.02 3.7.1.2.3.1, Table 4, page 82) and the Channel Number FFh
    constexpr uint8_t BootloaderEraseCode = 0x07;
    constexpr uint8_t BootloaderChannelNumber = 0xff;

} // namespace

TEST_CASE("RP2350 bootloader commands: the A_Restart of the Selfbus bootloader is a Master Reset like any other",
          "[rp2350][bootloader]")
{
    // BcuDefault::processApciMasterResetPDU() answers it by the mask (Error Code 02h or 03h, 03_05_02 3.7.1.2.3.1
    // Table 5, page 83) and does not restart
    CHECK_FALSE(checkApciForMagicWord(BootloaderEraseCode, BootloaderChannelNumber));
}
