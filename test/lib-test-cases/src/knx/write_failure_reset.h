/*
 * Host tests: ends the write failures of the emulated flash and SPI chip at the end of a test case
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_WRITE_FAILURE_RESET_H_
#define TEST_SBLIB_KNX_WRITE_FAILURE_RESET_H_

#include "mask0701_fixture.h"
#include <iap_emu.h>

/** Ends the write failures also when a REQUIRE ends the test early, the next tests need a working memory */
struct WriteFailureReset
{
    ~WriteFailureReset()
    {
        iap_fail_all = false;
        iap_fail_countdown = 0;
        Mask0701Fixture::spiChip().ignoreWriteEnable = false;
        Mask0701Fixture::spiChip().stuckInWriteCycle = false;
    }
};

#endif /* TEST_SBLIB_KNX_WRITE_FAILURE_RESET_H_ */
