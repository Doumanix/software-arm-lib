/**
 * C++ library hooks of the example for newlib-nano on the LPC11xx: operator new/delete on malloc()/free() and
 * small replacements for __aeabi_atexit and the terminate handler of libstdc++.
 * Heap (_sbrk) and abort() are in lpc11xx/libc_stubs.cpp of the library.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <cstddef>
#include <cstdlib>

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
