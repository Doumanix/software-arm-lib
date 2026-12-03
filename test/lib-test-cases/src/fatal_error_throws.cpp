/*
 * Host tests (x64): fatalError() throws instead of looping forever
 *
 * CMakeLists.txt links the tests with --wrap for fatalError(). A test case that reaches it fails with this exception
 * instead of hanging, and REQUIRE_THROWS can check an expected fatalError() (SBLIB_TEST_FATAL_ERROR_THROWS).
 * While an ExpectFailHardInDebug exists, fatalError() counts its calls and returns (fatal_error_throws.h).
 * The firmware is not affected, the wrapper exists only in this test build.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "fatal_error_throws.h"
#include <stdexcept>

namespace
{
    ExpectFailHardInDebug* counting = nullptr; //!< the innermost ExpectFailHardInDebug, nullptr: fatalError() throws
}

ExpectFailHardInDebug::ExpectFailHardInDebug(const int times) : outer(counting), expectedCalls(times)
{
    counting = this;
}

ExpectFailHardInDebug::~ExpectFailHardInDebug()
{
    counting = outer;
}

/** Replaces the calls of fatalError() (mangled name _Z10fatalErrorv), see --wrap in CMakeLists.txt. */
extern "C" void __wrap__Z10fatalErrorv()
{
    if (counting != nullptr)
    {
        counting->calls++;
        return;
    }
    throw std::logic_error("fatalError()");
}
