/*
 * Host test preset x64_nomirror: the user EEPROM hands out no pointers
 *
 * The preset links the tests with --wrap for UserEeprom::operator[] and BcuDefault::userMemoryPtr(), see
 * CMakeLists.txt. Every call of them on the user EEPROM fails the running test case, so the suites of the
 * pointer free path (MASK0701 and BCU2) show each remaining pointer into the user EEPROM.
 * The message names the caller as offset in the executable, addr2line finds its source line.
 * The firmware is not affected, the wrappers exist only in this test build.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/eib/bcu_default.h>
#include <sblib/eib/userEeprom.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>

// Start of the executable image, provided by the MinGW linker
extern "C" const char __ImageBase;

namespace
{
/** @return Offset of @p address in the executable image. */
unsigned long long imageOffset(const void* address)
{
    return reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(&__ImageBase);
}

[[noreturn]] void failPointer(const char* function, const uint32_t address, const void* caller)
{
    char message[128];
    snprintf(message, sizeof(message), "%s: pointer into the user EEPROM at 0x%04x, caller +0x%llx", function,
             static_cast<unsigned>(address), imageOffset(caller));
    throw std::logic_error(message);
}
} // namespace

#define FAIL_POINTER(function, address) failPointer(function, address, __builtin_return_address(0))

extern "C"
{
// The original, provided by the linker for --wrap
uint8_t* __real__ZNK10BcuDefault13userMemoryPtrEj(const BcuDefault* bcu, unsigned int address);

/** @brief UserEeprom::operator[](uint32_t) const, never available in this preset. */
uint8_t& __wrap__ZNK10UserEepromixEj([[maybe_unused]] const UserEeprom* eeprom, const uint32_t address)
{
    FAIL_POINTER("UserEeprom::operator[] const", address);
}

/** @brief UserEeprom::operator[](uint32_t), never available in this preset. */
uint8_t& __wrap__ZN10UserEepromixEj([[maybe_unused]] UserEeprom* eeprom, const uint32_t address)
{
    FAIL_POINTER("UserEeprom::operator[]", address);
}

/** @brief BcuDefault::userMemoryPtr(), available only for the user RAM in this preset. */
uint8_t* __wrap__ZNK10BcuDefault13userMemoryPtrEj(const BcuDefault* bcu, const unsigned int address)
{
    if (bcu->userEeprom->inRange(address))
    {
        FAIL_POINTER("BcuDefault::userMemoryPtr", address);
    }
    return __real__ZNK10BcuDefault13userMemoryPtrEj(bcu, address);
}
}
