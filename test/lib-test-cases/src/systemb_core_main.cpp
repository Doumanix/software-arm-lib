/*
 * Main of the host target systemb-core-test_x64 (the System B core without the BCU, see CMakeLists.txt). Unlike
 * main.cpp it needs no setup() of an application and no serial port, and like main.cpp it includes no header of the
 * sblib next to the main of Catch.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#define CATCH_CONFIG_MAIN

#include <catch.hpp>
