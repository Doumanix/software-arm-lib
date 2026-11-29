/*
 * Switch of the bus pause in BcuDefault::flushUserMemory() for the host tests
 *
 * Under IAP_EMULATION flushUserMemory() pauses the bus only while testFlushPauseEnabled is true
 * (sblib/src/eib/bcu_default.cpp:729): the emulated bus has no interrupt that ends a pause. false by default.
 * Defined in cpu-emu/system_lpc11xx.cpp.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef SBLIB_TEST_FLUSH_PAUSE_H_
#define SBLIB_TEST_FLUSH_PAUSE_H_

extern bool testFlushPauseEnabled;

#endif /* SBLIB_TEST_FLUSH_PAUSE_H_ */
