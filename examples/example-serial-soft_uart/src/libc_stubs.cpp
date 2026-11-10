/**
 * Minimal C and C++ library hooks for newlib-nano on the LPC11xx: heap (_sbrk), abort(), operator new/delete
 * on malloc()/free() and small replacements for __aeabi_atexit and the terminate handler of libstdc++
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/utils.h"
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

extern "C" {
extern uint8_t __HeapBase;   //!< Start of the heap, end of .noinit (linker script)
extern uint8_t __StackLimit; //!< Lower end of the stack reserve, __StackTop - __StackSize (linker script)

void* _sbrk(ptrdiff_t increment);
}

namespace
{
    uint8_t* heapEnd = &__HeapBase; //!< Current end of the heap
}

/**
 * @brief Extends the heap for malloc().
 * @details The heap grows up to the stack reserve below __StackTop (__StackLimit, size in the linker script).
 * @param increment Number of bytes to add.
 * @return Previous end of the heap, or (void*) -1 with errno = ENOMEM if the heap would reach the stack reserve.
 */
void* _sbrk(const ptrdiff_t increment)
{
    uint8_t* const previousEnd = heapEnd;
    if (previousEnd + increment > &__StackLimit)
    {
        errno = ENOMEM;
        return reinterpret_cast<void*>(-1);
    }
    heapEnd = previousEnd + increment;
    return previousEnd;
}

/**
 * @brief Stops with fatalError(): pins in secure modes, the fatal error LED blinks.
 * @details Used by operator new if the heap is exhausted.
 */
[[noreturn]] void abort()
{
    fatalError();
    while (true) // fatalError() does not return, but it is not declared [[noreturn]]
    {
    }
}

/**
 * @brief Allocates memory with malloc(), without exceptions.
 * @param size Number of bytes.
 * @return Allocated memory, nullptr if the heap is exhausted.
 */
void* operator new(const size_t size)
{
    return malloc(size);
}

/**
 * @brief Allocates memory for an array with malloc(), without exceptions.
 * @param size Number of bytes.
 * @return Allocated memory, nullptr if the heap is exhausted.
 */
void* operator new[](const size_t size)
{
    return malloc(size);
}

/**
 * @brief Frees memory allocated by operator new.
 * @param pointer Memory to free.
 */
void operator delete(void* pointer) noexcept
{
    free(pointer);
}

/**
 * @brief Frees memory allocated by operator new[].
 * @param pointer Memory to free.
 */
void operator delete[](void* pointer) noexcept
{
    free(pointer);
}

/**
 * @brief Frees memory allocated by operator new, the size is not needed.
 * @param pointer Memory to free.
 */
void operator delete(void* pointer, size_t /* size */) noexcept
{
    free(pointer);
}

/**
 * @brief Frees memory allocated by operator new[], the size is not needed.
 * @param pointer Memory to free.
 */
void operator delete[](void* pointer, size_t /* size */) noexcept
{
    free(pointer);
}

/**
 * @brief Does not register the destructors of static objects, main() never returns.
 * @return 0 (success).
 */
extern "C" int __aeabi_atexit(void* /* object */, void (* /* destructor */)(void*), void* /* dsoHandle */)
{
    return 0;
}

namespace __gnu_cxx
{
    /**
     * @brief Called for an uncaught C++ exception, stops in an endless loop.
     * @details Replaces the handler of libstdc++, which prints the demangled name of the exception and pulls in a
     *          lot of code.
     */
    void __verbose_terminate_handler()
    {
        while (true)
        {
        }
    }
} // namespace __gnu_cxx
