/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#include "sblib/internal/bootloader_commands.h"
#include "sblib/interrupt.h"
#include "sblib/eib/apci.h"
#include "sblib/platform.h"

static_assert(sizeof(BootloaderDescriptor) % FLASH_RAM_BUFFER_ALIGNMENT == 0,
        "Check 4 byte alignment of BootloaderDescriptor, don't use packed!");


/**
 * Bootloader magic erase = FactoryResetWithoutIndividualAddress in calimero-core
 */
constexpr RestartPDUMasterReset BOOTLOADER_MAGIC_ERASE = T_MASTERRESET_FACTORY_WO_IA;

/**
 * Bootloader magic channel
 */
constexpr uint8_t BOOTLOADER_MAGIC_CHANNEL = 255;

/**
 * "Unique" BootloaderDescriptor identifier in RAM.
 */
constexpr uint32_t UID_BOOTLOADER_DESCRIPTOR = 0x5E1FB055;

#if defined(SBLIB_PLATFORM_RP2350)

// There is no Selfbus bootloader for the RP2350: the application hands nothing over to a bootloader, so there is no
// descriptor and no magic word. These functions change nothing, except disableInterruptsAndSetLegacyMagicWord(), which
// disables the interrupts. BcuBase calls it only for RestartType::MasterIntoBootloader, which needs
// checkApciForMagicWord() to be true, and that is never the case on the RP2350.

void initBootloaderDescriptor(BootState, uint16_t, uint32_t, uint32_t, uint32_t)
{}

const BootloaderDescriptor* getBootloaderDescriptor()
{
    return nullptr;
}

void disableInterruptsAndSetLegacyMagicWord()
{
    noInterrupts();
}

void clearDeprecatedMagicWord()
{}

void setBootloaderNewBootState(BootState)
{}

void setBootloaderNewPhysicalAddress(uint16_t)
{}

void setBootloaderNewProgrammingPin(uint32_t)
{}

BootloaderDescriptor* debugOnlyBootloaderDescriptor()
{
    return nullptr;
}

#else

/**
 * Pointer to BootloaderDescriptor in RAM.
 * @warning The bootLoaderDescriptor is stored in RAM at 0x100000C0.
 *          The application RAM must start behind the bootLoaderDescriptor to avoid overwriting it.
 * @def bootLoaderDescriptor
 */
#ifdef IAP_EMULATION
    uint32_t data;
    uint32_t * magicWord = &data; // I'm here for the unit-tests
    BootloaderDescriptor testBootLoaderDescriptor;
    BootloaderDescriptor* bootLoaderDescriptor = &testBootLoaderDescriptor;
#else
    auto magicWord = reinterpret_cast<uint32_t*>(0x10000000UL);
    auto bootLoaderDescriptor = reinterpret_cast<BootloaderDescriptor*>(0x100000C0UL);
    extern uint8_t __base_RAM; // NOLINT(*-reserved-identifier)
#endif

bool isRAMReserved()
{
#ifndef IAP_EMULATION
    const auto ramBaseAddress = reinterpret_cast<uintptr_t>(&__base_RAM);
    if (ramBaseAddress >= (reinterpret_cast<uintptr_t>(bootLoaderDescriptor) + BOOTLOADER_DESCRIPTOR_SIZE))
    {
        return true;
    }
    else
    {
        return false;
    }
#else
    return true;
#endif
}

void initBootloaderDescriptor(const BootState newBootState, const uint16_t physicalAddressToUse,
    const uint32_t programmingButton, const uint32_t applicationId, const uint32_t applicationVersion)
{
    if (!isRAMReserved())
    {
        return;
    }

    bootLoaderDescriptor->guid = UID_BOOTLOADER_DESCRIPTOR;
    bootLoaderDescriptor->bootState = newBootState;
    bootLoaderDescriptor->physicalAddress = physicalAddressToUse;
    bootLoaderDescriptor->programmingButton = programmingButton;
    bootLoaderDescriptor->applicationId = applicationId;
    bootLoaderDescriptor->applicationVersion = applicationVersion;
}

const BootloaderDescriptor* getBootloaderDescriptor()
{
    if (!isRAMReserved())
    {
        return nullptr;
    }

    if (bootLoaderDescriptor->guid == UID_BOOTLOADER_DESCRIPTOR)
    {
        return bootLoaderDescriptor;
    }

    if (*magicWord == UID_BOOTLOADER_DESCRIPTOR)
    {
        // Stay compatible with old applications which don't have the setting of the BootloaderDescriptor
        // Use old behavior values, e.g. 15.15.192 as bootloader address
        initBootloaderDescriptor(BootState::BootLoader, DEFAULT_BL_KNX_ADDRESS, 0, 0, 0);
        clearDeprecatedMagicWord();
        return bootLoaderDescriptor;
    }

    return nullptr;
}

void disableInterruptsAndSetLegacyMagicWord()
{
    noInterrupts();
    *magicWord = UID_BOOTLOADER_DESCRIPTOR;
}

void clearDeprecatedMagicWord()
{
    *magicWord = 0;
}

void setBootloaderNewBootState(const BootState newBootState)
{
    initBootloaderDescriptor(newBootState, bootLoaderDescriptor->physicalAddress,
        bootLoaderDescriptor->programmingButton, bootLoaderDescriptor->applicationId,
        bootLoaderDescriptor->applicationVersion);
}

void setBootloaderNewPhysicalAddress(const uint16_t newPhysicalAddress)
{
    initBootloaderDescriptor(bootLoaderDescriptor->bootState, newPhysicalAddress,
        bootLoaderDescriptor->programmingButton, bootLoaderDescriptor->applicationId,
        bootLoaderDescriptor->applicationVersion);
}

void setBootloaderNewProgrammingPin(const uint32_t newProgrammingPin)
{
    initBootloaderDescriptor(bootLoaderDescriptor->bootState, bootLoaderDescriptor->physicalAddress,
        newProgrammingPin, bootLoaderDescriptor->applicationId,
        bootLoaderDescriptor->applicationVersion);
}

BootloaderDescriptor* debugOnlyBootloaderDescriptor()
{
    return bootLoaderDescriptor;
}

#endif

bool checkApciForMagicWord([[maybe_unused]] const uint8_t eraseCode, [[maybe_unused]] const uint8_t channelNumber)
{
#if defined(SBLIB_PLATFORM_RP2350)
    // No Selfbus bootloader on the RP2350: this A_Restart is a Master Reset with Erase Code 07h and Channel Number FFh
    // like any other. KNX 03_05_02 v02.01.02 3.7.1.2.3.1 (Table 4, page 82; Table 5, page 83) and the exception
    // handling of 3.7.2 (3) and (4), page 88: Error Code 02h "Unsupported Erase Code" from a mask without Erase Code
    // 07h, else 03h "Invalid Channel Number"; no restart.
    return false;
#else
    // The special version of APCI_MASTER_RESET_PDU used by Selfbus bootloader
    // restart with parameters, special meaning of erase=7 and channel=255 for bootloader mode
    return eraseCode == BOOTLOADER_MAGIC_ERASE && channelNumber == BOOTLOADER_MAGIC_CHANNEL;
#endif
}
