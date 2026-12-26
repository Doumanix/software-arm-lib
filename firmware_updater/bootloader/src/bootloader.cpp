/**************************************************************************//**
 * @addtogroup SBLIB_BOOTLOADER Selfbus Bootloader
 * @addtogroup SBLIB_BOOTLOADER_MAIN Bootloader
 * @ingroup SBLIB_BOOTLOADER
 * @brief   Bootloader main program
 * @details
 *
 * @{
 *
 * @file   bootloader.cpp
 * @author Martin Glueck <martin@mangari.org> Copyright (c) 2015
 * @author Stefan Haller Copyright (c) 2021
 * @author Darthyson <darth@maptrack.de> Copyright (c) 2021
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 -----------------------------------------------------------------------------*/

#include "boot_descriptor_block.h"
#include "bcu_updater.h"
#include "dump.h"
#include "version.h"
#include <sblib/main.h>
#include <sblib/interrupt.h>
#include <sblib/io_pin_names.h>
#include <sblib/digital_pin.h>
#include <sblib/hardware_descriptor.h>
#include <sblib/eib/knx_lpdu.h>
#include <sblib/internal/bootloader_commands.h>
#include <cstddef>
#include <cstring>

#ifdef DEBUG
#   include <sblib/serial.h>
#   include <sblib/version.h>
#   include <sblib/bits.h>
#endif
//#define TS_ARM ///\todo delete on release

// bootloader specific settings
constexpr uint16_t RUN_MODE_BLINK_CONNECTED_MS = 250; //!< while connected, programming and run led blinking time in milliseconds
constexpr uint16_t RUN_MODE_BLINK_IDLE_MS = 1000;     //!< while idle/disconnected, programming and run led blinking time in milliseconds
constexpr uint32_t BL_RESERVED_RAM_START = 0x10000000UL;       //!< RAM start address for bootloader
constexpr uint8_t BL_DEFAULT_VECTOR_TABLE_SIZE_IN_BYTES = 192; //!< vector table size in bytes
constexpr uint8_t BL_DEFAULT_VECTOR_TABLE_COUNT = BL_DEFAULT_VECTOR_TABLE_SIZE_IN_BYTES / sizeof(uintptr_t); //!< vector count to copy prior application start

constexpr uint16_t APP_START_DELAY_MS = 250; //!< Time in milliseconds the programming LED will light before the app is started

BcuUpdate bcu; //!< @ref BcuUpdate instance used for bus communication of the bootloader

Timeout runModeTimeout; //!< running mode LED blinking timeout
bool blinky = false;

[[nodiscard]] BootState startup();
void dumpBootState(BootState bootState);

/**
 * \brief Boot descriptor set by the application
 *
 * \note The boot descriptor is stored in RAM at 0x100000C0.
 *       The application RAM must start behind the boot descriptor to avoid overwriting it.
 *       The first 100 RAM bytes are reserved in MCUxpresso .cproject and in the link script bootloader_combined.ld
 *       for the cmake build
 */
const BootloaderDescriptor* blDescriptor = nullptr;

uint32_t getProgrammingButton()
{
#ifdef GNAX_IO16FM_PROGRAMMING_BUTTON
    return PIO2_11;
#elif defined ALTERNATIVE_PROGRAMMING_BUTTON
    return PIO2_8;
#else
    return hwPinProgButton();
#endif
}

/**
 * @brief Bootloader setup function.
 *        Initializes the bcu and configures the programming button and physical address.
 *        If a valid BootloaderDescriptor is found in RAM, its parameters are used.
 *        Otherwise, default values are used.
 * @note  In debug build also initializes the serial port for debugging output and
 *        sets the @ref PIN_INFO and @ref PIN_RUN LEDs to output.
 * @return Pointer to initialized BcuBase instance
 */
BcuBase* setup()
{
// setup LED's for debug
#if defined(DEBUG) && (!(defined(TS_ARM)))
    pinMode(PIN_INFO, OUTPUT);
    digitalWrite(PIN_INFO, false);  // Turn off info LED
    pinMode(PIN_RUN, OUTPUT);
#endif

// if sblib didn't configure the serial port -> set it up for debugging
#if !defined(INCLUDE_SERIAL) && defined(DEBUG)
#   ifdef TS_ARM
        serial.setRxPin(PIO3_1);
        serial.setTxPin(PIO3_0);
#   else
        serial.setRxPin(PIO1_6); // on swd connector
        serial.setTxPin(PIO1_7); // on swd connector
//        serial.setRxPin(PIO2_7);
//        serial.setTxPin(PIO2_8);
#   endif
    if (!serial.enabled())
    {
        serial.begin(SERIAL_BAUD_RATE_115200);
    }
#endif
    dump(
        serial.print("Selfbus KNX Bootloader v", BOOTLOADER_MAJOR_VERSION);
        serial.print(".", BOOTLOADER_MINOR_VERSION, DEC);
        serial.println(" DEBUG MODE :-)");
        serial.print("Build                       : ");
        serial.print(__DATE__);
        serial.print(" ");
        serial.println(__TIME__);
        serial.print("Library                     : v", highByte(static_cast<uint16_t>(SBLIB_VERSION)), HEX); // lib version is in hexadecimal
        serial.println(".", lowByte(SBLIB_VERSION), HEX);
        serial.println("Features                    : 0x", BL_FEATURES, HEX);
        serial.println("bootLoaderDescriptor addr.  : 0x", reinterpret_cast<uintptr_t>(debugOnlyBootloaderDescriptor()), HEX);
        serial.println("bootLoaderDescriptor size   : ", sizeof(BootloaderDescriptor));
        serial.print("Flash      (start,end,size) : 0x", flashFirstAddress());
        serial.print(" 0x", flashLastAddress());
        serial.println(" 0x", flashSize(), HEX);
        serial.print("Bootloader (start,end,size) : 0x", bootLoaderFirstAddress());
        serial.print(" 0x", bootLoaderLastAddress());
        serial.println(" 0x", bootLoaderSize(), HEX);
        serial.println("Firmware (start)            : 0x", applicationFirstAddress());
        serial.println("Boot descriptor (start)     : 0x", bootDescriptorBlockAddress());
        serial.println("Boot descriptor page        : 0x", bootDescriptorBlockPage(), HEX);
        serial.println("Boot descriptor size        : 0x", BOOT_BLOCK_DESC_SIZE, HEX);
    )

    BootState requestedBootstate = startup();
    dump(serial.print("requestedBootstate->"))
    dumpBootState(requestedBootstate);
    setBootloaderNewBootState(requestedBootstate);

    // Configure BCU
    if (blDescriptor->physicalAddress != 0)
    {
        bcu.setOwnAddress(blDescriptor->physicalAddress);
    }
    else
    {
        bcu.setOwnAddress(DEFAULT_BL_KNX_ADDRESS);
    }

    if (blDescriptor->programmingButton != 0)
    {
        bcu.setProgPin(static_cast<int32_t>(blDescriptor->programmingButton));
    }
    else
    {
        bcu.setProgPin(static_cast<int32_t>(getProgrammingButton()));
    }

    dump(
        uint16_t physicalAddress = bcu.ownAddress();
        serial.print("physical address            : ");
        serial.print(physAddressToArea(physicalAddress));
        serial.print(".", physAddressToLine(physicalAddress));
        serial.println(".", physAddressToDevice(physicalAddress));
        serial.println();
    )

    // LED timer
    runModeTimeout.start(1);
    // finally start the bcu
    bcu.begin();

    return &bcu;
}

/**
 * Handles LED status.
 */
void loop()
{
    if (runModeTimeout.expired())
    {
        if (bcu.directConnection())
        {
            runModeTimeout.start(RUN_MODE_BLINK_CONNECTED_MS);
        }
        else
        {
#if defined(DEBUG) && (!(defined(TS_ARM)))
            digitalWrite(PIN_INFO, false);  // Turn Off info LED
#endif
            runModeTimeout.start(RUN_MODE_BLINK_IDLE_MS);
        }
        blinky = !blinky;
    }

    digitalWrite(getProgrammingButton(), blinky);

#if defined(DEBUG) && (!(defined(TS_ARM)))
    digitalWrite(PIN_RUN, blinky);
#endif
}

/**
 * The processing loop while no KNX-application is loaded.
 * @note This function is required by the sblib but not used in the bootloader.
 */
void loop_noapp()
{
}

/**
 * Replaces the operator delete of the C++ library, the memory is not returned.
 * @note The bootloader allocates heap memory at startup and for the buffers of serial. It frees memory only right
 *       before it jumps to the application (serial.end()), so it does not need to return it. Without this
 *       replacement, the virtual destructors and serial.end() link free() of the C library.
 */
void operator delete([[maybe_unused]] void* object) noexcept
{
}

/**
 * Replaces the sized operator delete of the C++ library, see operator delete(void*).
 */
void operator delete([[maybe_unused]] void* object, [[maybe_unused]] std::size_t size) noexcept
{
}

/**
 * Restores MCU and register changes made by the bootloader (e.g. sysTick).
 */
static void finalize()
{
    Timeout ledTimeout; // don't use delay(), it needs nearly 100% more flash
    pinMode(getProgrammingButton(), OUTPUT);
    digitalWrite(getProgrammingButton(), false);
    ledTimeout.start(APP_START_DELAY_MS);
    while (!ledTimeout.expired())
    {
        waitForInterrupt();
    }
    SysTick->CTRL = 0; // disable sysTick, otherwise other apps may fail to start (e.g. bootloaderupdater)
}

/**
 * Transfers control from bootloader to the application.
 * @details This function performs the critical operation of starting the user application
 *          by setting up the vector table and jumping to the application's reset handler.
 *          The process involves:
 *          1. Finalizing bootloader state (LEDs, timers)
 *          2. Copying the application's vector table from flash to RAM
 *          3. Remapping memory so RAM vectors are used instead of flash
 *          4. Loading the application's stack pointer
 *          5. Jumping to the application's reset vector
 * 
 * @param applicationStartAddress Pointer to the start address of the application in flash. 
 * @note This function does not return. Control is transferred to the application.
 */
[[noreturn]] static void jumpToApplication(const uint8_t * applicationStartAddress)
{
    finalize(); // restore changes made and turn the programming led on
    const auto* rom = reinterpret_cast<const uint32_t*>(applicationStartAddress);
    auto* ram = reinterpret_cast<uint32_t*>(BL_RESERVED_RAM_START);
    uint32_t StackTop = rom[0];
    uint32_t ResetVector = rom[1];

    dump(
        serial.print("Vectortable size: ", BL_DEFAULT_VECTOR_TABLE_SIZE_IN_BYTES);
        serial.println(" bytes, #Vectors: ", BL_DEFAULT_VECTOR_TABLE_COUNT);
        serial.end();
    );

    // copy the first 192 bytes (vector table) of the application
    // into the RAM and then remap the vector table inside the RAM
    memcpy(ram, rom, BL_DEFAULT_VECTOR_TABLE_SIZE_IN_BYTES);

    LPC_SYSCON->SYSMEMREMAP = 0x01;
    // DO NOT use a __DSB here, even if the user manual UM10398 28.4.2.4 states it, otherwise application won't start.

    // Normally during RESET the stack pointer will be loaded
    // with the value stored at location 0x0. Since the vector
    // table of the application is not located at 0x0 we have to do this
    // manually to ensure a correct stack.
    asm volatile ("mov SP, %0" : : "r" (StackTop));
    /* Once the stack is set up we jump to the application reset vector */
    asm volatile ("bx      %0" : : "r" (ResetVector));
    __builtin_unreachable(); // Tell compiler this point is never reached
}

/**
 * Determines the startup mode of the bootloader.
 * @details This function implements the startup logic with the following priority:
 *          1. Checks if a BootloaderDescriptor was set by the application to request updater mode
 *          2. Checks if the programming button is pressed at power-up to enter updater mode
 *          3. Attempts to start the main application if it exists and is valid
 *          4. Falls back to updater mode if no valid application is found
 * 
 * @return The new requested Bootstate
 * 
 * @note If a valid application is found, this function does not return and instead 
 *       transfers control to the application via @ref jumpToApplication().
 */
BootState startup()
{
    dump(serial.print("startup()->blDescriptor->");)
    blDescriptor = getBootloaderDescriptor();
    if (blDescriptor == nullptr)
    {
        dump(serial.println("INVALID->defaults");)
        // We land here after a power outage/reset
        initBootloaderDescriptor(BootState::Application, DEFAULT_BL_KNX_ADDRESS,
            getProgrammingButton(), 0, BOOTLOADER_VERSION); ///\todo set bootloader application id
        blDescriptor = getBootloaderDescriptor(); // Now it's valid
        if (blDescriptor == nullptr)
        {
            // If you land here, no RAM was reserved for the descriptor, check BootloaderDescriptor documentation
            fatalError();
        }
    }
    else
    {
        dump(serial.println("valid");)
    }

    dump(
        serial.println("guid       0x", blDescriptor->guid, HEX);
        serial.println("bootState  0x", blDescriptor->bootState, HEX);
        serial.println("phys.Addr  0x", blDescriptor->physicalAddress, HEX);
        serial.println("prog.Btn   0x", blDescriptor->programmingButton, HEX);
        serial.println("appId      0x", blDescriptor->applicationId, HEX);
        serial.println("appVersion 0x", blDescriptor->applicationVersion, HEX);
    )

    dump(serial.print("BootState::");)
    BootState requestedBootState = blDescriptor->bootState;
    switch (requestedBootState)
    {
        case BootState::BootLoader:
            dump(serial.println("Bootloader");)
            break;

        case BootState::Application:
            dump(serial.println("Application");)
            break;

        default:
            dump(serial.println("unknown");)
#ifdef DEBUG
            fatalError();
#endif
            requestedBootState = BootState::Application;
            break;
    }

    if (blDescriptor->programmingButton == 0)
    {
        // If you land here, no RAM was reserved for the descriptor, check BootloaderDescriptor documentation
        // It could also be that an older application with sblib <=1.20 was flashed onto this device
        dump(serial.println("INVALID programmingButton");)
    }
    else
    {
        // Enter Updater when programming button was pressed at power up
        pinMode(blDescriptor->programmingButton , INPUT | PULL_UP);
        if (!digitalRead(blDescriptor->programmingButton))
        {
            dump(serial.println("Programming Button pressed");)
            requestedBootState = BootState::BootLoader;
        }
    }

    if (requestedBootState == BootState::Application)
    {
        dump(serial.print("Application ");)
        // Start main application at address
        const auto* block = reinterpret_cast<const AppDescriptionBlock*>(bootDescriptorBlockAddress());
        if (checkApplication(block))
        {
            dump(serial.println("valid");)
            setBootloaderNewBootState(BootState::Application);
            jumpToApplication(block->startAddress);
        }
        else
        {

            dump(serial.println("INVALID");)
            requestedBootState = BootState::BootLoader;
        }
    }

    // Start updater in case of error
    return BootState::BootLoader;
}


void dumpBootState([[maybe_unused]] BootState bootState)
{
    dump(
        //serial.print("BootState::");
        switch (bootState)
        {

            case BootState::BootLoader:
                serial.println("Bootloader");
                break;

            case BootState::Application:
                serial.println("Application");
                break;

            default:
                serial.println("unknown");
                break;
        }
    )
}
/** @}*/
