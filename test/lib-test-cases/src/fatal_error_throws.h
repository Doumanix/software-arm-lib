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
#include <type_traits>

/** @return @p times in a debug build, 0 without DEBUG: there failHardInDebug() (sblib/utils.h) does nothing */
constexpr int failHardCallsInDebug(const int times)
{
#ifdef DEBUG
    return times;
#else
    static_cast<void>(times);
    return 0;
#endif
}

/**
 * While an object of this class exists, fatalError() counts its calls and returns instead of throwing. A test case
 * checks so that the handling of an error ends in failHardInDebug() (sblib/utils.h) and still checks the whole
 * handling, e.g. the response to a failed write.
 */
class ExpectFailHardInDebug
{
public:
    /** @param times - calls of failHardInDebug() expected in a debug build */
    explicit ExpectFailHardInDebug(int times = 1);
    ~ExpectFailHardInDebug();
    ExpectFailHardInDebug(const ExpectFailHardInDebug&) = delete;
    ExpectFailHardInDebug& operator=(const ExpectFailHardInDebug&) = delete;

    /** @return the calls of fatalError() expected: @p times of the constructor with DEBUG, 0 without */
    [[nodiscard]] int expected() const { return failHardCallsInDebug(expectedCalls); }

    int calls = 0; //!< calls of fatalError() since the construction

private:
    ExpectFailHardInDebug* const outer;
    const int expectedCalls;
};

/**
 * Evaluates @p expression, checks that it calls failHardInDebug() @p times (in a debug build, else never) and returns
 * the value of the expression.
 */
template<class Expression>
auto failsHardInDebug(const Expression& expression, const int times = 1)
{
    ExpectFailHardInDebug expectation(times); // not const: fatalError() counts in it
    if constexpr (std::is_void_v<decltype(expression())>)
    {
        expression();
        CHECK(expectation.calls == expectation.expected());
    }
    else
    {
        auto result = expression();
        CHECK(expectation.calls == expectation.expected());
        return result;
    }
}

/** failsHardInDebug() for an expression, e.g. CHECK(FAILS_HARD_IN_DEBUG(write(...)) == 0) */
#define FAILS_HARD_IN_DEBUG(...) failsHardInDebug([&]() { return __VA_ARGS__; })

/** failsHardInDebug() for an expression that calls failHardInDebug() @p times, e.g. a loop over failing flushes */
#define FAILS_HARD_IN_DEBUG_TIMES(times, ...) failsHardInDebug([&]() { return __VA_ARGS__; }, times)

#endif /* FATAL_ERROR_THROWS_H_ */
