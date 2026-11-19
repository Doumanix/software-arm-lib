/*
 * Test fixture for characterization tests of MASK0705
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_MASK0705_FIXTURE_H_
#define TEST_SBLIB_KNX_MASK0705_FIXTURE_H_

#include "mask0701_fixture.h"

/**
 * A MASK0705 bcu set up like @ref Mask0701Fixture does it for the MASK0701.
 *
 * @details MASK0705 only differs from MASK0701 in the mask version, its own classes (user EEPROM, user RAM, tables,
 *          properties, com objects) add nothing. All constants and helpers of the base fixture apply unchanged.
 */
class Mask0705Fixture : public Mask0701Fixture
{
public:
    static constexpr uint16_t MASK_VERSION = 0x0705;

    explicit Mask0705Fixture(std::vector<Range> ranges = {{MAPPER_START, MAPPER_END - MAPPER_START + 1}}) :
        Mask0701Fixture(std::move(ranges), true)
    {
    }
};

#endif /* TEST_SBLIB_KNX_MASK0705_FIXTURE_H_ */
