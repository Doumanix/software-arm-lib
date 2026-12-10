/*
 *  test_bus.h - Test class of the bus (sblib/eib/bus.h) for the KNX bus host tests (test_bus*.cpp)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_TEST_RP2350_TEST_BUS_H_
#define SBLIB_TEST_RP2350_TEST_BUS_H_

#include <sblib/eib/bus.h>

class TestBus final : public Bus
{
public:
    using Bus::Bus;

    using Bus::rx_error;
};

#endif /* SBLIB_TEST_RP2350_TEST_BUS_H_ */
