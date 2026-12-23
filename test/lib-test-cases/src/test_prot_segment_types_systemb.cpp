/*
 * Protocol tests of the Additional Load Controls with the segment types 01h (stack segment), 03h (task pointer) and
 * 0Ah (relative allocation) at SYSTEM B (mask version 07B0h). KNX 03_05_03 3.5.1.2 Table 4 defines only the data
 * relative allocation (0Bh) as Additional Load Control of System B, so each of them is an undefined load command: in
 * Loading the load state goes to Error with PID_ERROR_CODE 14 "undefined load command received" (KNX 03_07_02
 * 20.011), like the segment control record (test_prot_segment_control_systemb.cpp).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"
#include "fatal_error_throws.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int PID_LOAD_STATE_CONTROL_TEST = 0x05; //!< KNX 03_05_01 4.2.5
    constexpr int PID_ERROR_CODE_TEST = 0x1C;         //!< KNX 03_05_01 4.2.28
    constexpr int LOAD_EVENT_ADDITIONAL = 0x03;       //!< Additional Load Controls (03_05_01 4.23.2.3.2 Table 93)
    constexpr int LOAD_EVENT_UNLOAD = 0x04;
    constexpr int LOAD_STATE_UNLOADED = 0x00; //!< KNX 03_05_01 4.23.2.3.1 Table 92
    constexpr int LOAD_STATE_ERROR = 0x03;
    constexpr int ERROR_CODE_NO_FAULT = 0x00;
    constexpr int ERROR_CODE_UNDEFINED_LOAD_COMMAND = 0x0E;
    constexpr int APPLICATION_PROGRAM_1 = 4; //!< interface object of the application program 1

    // segment types of the Additional Load Controls (03_05_02 3.31.3) that System B doesn't define
    constexpr int SEGMENT_STACK = 0x01;
    constexpr int SEGMENT_TASK_POINTER = 0x03;
    constexpr int SEGMENT_RELATIVE_ALLOCATION = 0x0A;
    constexpr int REJECTED_SEGMENT_TYPES = 3;

    /** Additional Load Controls of the segment type @p type, the other octets 0, answered with Error */
    Telegrams telRejectedSegment(const int seq, const int type)
    {
        return telegrams(
            telValueWrite10(seq, APPLICATION_PROGRAM_1, PID_LOAD_STATE_CONTROL_TEST, LOAD_EVENT_ADDITIONAL, type, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00),
            telValueResponse1(seq, APPLICATION_PROGRAM_1, PID_LOAD_STATE_CONTROL_TEST, LOAD_STATE_ERROR));
    }

    Telegrams telErrorCode(const int seq, const int code)
    {
        return telegrams(
            telValueRead(seq, APPLICATION_PROGRAM_1, PID_ERROR_CODE_TEST),
            telValueResponse1(seq, APPLICATION_PROGRAM_1, PID_ERROR_CODE_TEST, code));
    }

    /** Start Loading, the rejected segment type @p type with Error and the code 14, Unload resets the code */
    Telegrams telRejected(const int seq, const int type)
    {
        return telegrams(
            telStartLoading(seq, APPLICATION_PROGRAM_1),
            telRejectedSegment(seq + 1, type),
            telLoadState(seq + 2, APPLICATION_PROGRAM_1, LOAD_STATE_ERROR),
            telErrorCode(seq + 3, ERROR_CODE_UNDEFINED_LOAD_COMMAND),
            telLoadEvent(seq + 4, APPLICATION_PROGRAM_1, LOAD_EVENT_UNLOAD, LOAD_STATE_UNLOADED),
            telErrorCode(seq + 5, ERROR_CODE_NO_FAULT));
    }

    constexpr int TELEGRAMS_PER_TYPE = 6; //!< sequence numbers of telRejected()
} // namespace

static Telegrams rejectedTelegrams = telegrams(
    telConnect(),
    telRejected(0, SEGMENT_STACK),
    telRejected(TELEGRAMS_PER_TYPE, SEGMENT_TASK_POINTER),
    telRejected(2 * TELEGRAMS_PER_TYPE, SEGMENT_RELATIVE_ALLOCATION),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseRejected = makeSystemBTestCase("SYSTEM B segment types 01h, 03h and 0Ah rejected",
                                                        rejectedTelegrams.data(), systemBSetup, nullptr);

// KNX 03_05_03 3.5.1.2 Table 4; each rejected type ends in fatalError() of a debug build like an unknown segment type
TEST_CASE("SYSTEM B segment types 01h, 03h and 0Ah", "[protocol][segment-control][systemB]")
{
    FAILS_HARD_IN_DEBUG_TIMES(REJECTED_SEGMENT_TYPES, executeTest(BCU_07B0, &testCaseRejected));
}
