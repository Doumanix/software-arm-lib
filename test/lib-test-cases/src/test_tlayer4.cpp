/*
 * Tests of TLayer4 that the compiler checks: the transport layer owns its send buffers, its constructor allocates them
 * and its destructor frees them. A copy or an assignment would share the buffers and free them twice, so TLayer4 has
 * neither, and neither have the BCUs that derive from it.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/bcu1.h>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/mask0705.h>
#include <type_traits>

static_assert(!std::is_copy_constructible<BCU1>::value, "a BCU 1 is not copied");
static_assert(!std::is_copy_assignable<BCU1>::value, "a BCU 1 is not assigned");
static_assert(!std::is_copy_constructible<BCU2>::value, "a BCU 2 is not copied");
static_assert(!std::is_copy_constructible<MASK0701>::value, "a MASK0701 is not copied");
static_assert(!std::is_copy_constructible<MASK0705>::value, "a MASK0705 is not copied");
