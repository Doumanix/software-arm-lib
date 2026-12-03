/*
 * Host tests (x64): fatalError() throws instead of looping forever, see fatal_error_throws.cpp
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef FATAL_ERROR_THROWS_H_
#define FATAL_ERROR_THROWS_H_

#include <catch.hpp>

/**
 * Checks that @p expression ends the handling of an error in failHardInDebug() (sblib/utils.h): a debug build
 * reaches fatalError(), which throws in the tests. Without DEBUG the function does nothing. The test case goes on and
 * checks what the handling left before.
 */
#ifdef DEBUG
#   define REQUIRE_FAILS_HARD_IN_DEBUG(expression) REQUIRE_THROWS_WITH(expression, "fatalError()")
#else
#   define REQUIRE_FAILS_HARD_IN_DEBUG(expression) REQUIRE_NOTHROW(expression)
#endif

#endif /* FATAL_ERROR_THROWS_H_ */
