/*
 * Test of BCU2 with the user EEPROM in RAM: the load states are read from the RAM mirror after a load event
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "load_state_helpers.h"
#include <iap_emu.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

TEST_CASE("BCU2 reads the load states from the RAM mirror, also after a load event", "[userEeprom][loadStateCopy]")
{
    IAP_Init_Flash(0xff);
    loadStateHelpers::checkLoadStateCopy<loadStateHelpers::Bcu2Test>();
}
