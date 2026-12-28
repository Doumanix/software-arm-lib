This directory contains the tests for the library.
The tests are executed on the PC, not on the ARM.

Building and running with CMake (Linux)
---------------------------------------
Requirements (Debian/Ubuntu): cmake (>= 3.28), ninja-build, g++.
For the x86 (32 bit) presets additionally: g++-multilib.

    cd test/lib-test-cases
    cmake --preset x64
    cmake --build --preset debug-x64
    ./cmake-build/x64/Debug/lib-test-cases_x64

Run only a group of tests by tag, e.g. all user EEPROM tests:

    ./cmake-build/x64/Debug/lib-test-cases_x64 "[userEeprom]"

build-all.sh builds all presets (x86, x64, with and without logging).
On Windows use build-all.ps1.

With GCC the x64 presets build the tests and the sblib with -fsanitize=alignment (and
float-cast-overflow) and -fsanitize-undefined-trap-on-error: an unaligned access, which the
Cortex-M0 does not allow, ends the test program at once with the exception 0xC000001D (illegal
instruction), without a file and line. Run the test program in the debugger to find the access.

Building and running with MCUXpresso
------------------------------------
The tests can also be started from within MCUXpresso/Eclipse.

For a developer introduction to the test framework Catch, please see
https://github.com/philsquared/Catch/blob/master/docs/tutorial.md

To get colored output in the Eclipse console, install the Eclipse
plugin "Local Terminal". Linux only. For details see
http://stackoverflow.com/questions/6286701/an-eclipse-console-view-that-respects-ansi-color-codes

Memory access profile (x64, GCC only):

    cmake --preset x64_profile
    cmake --build --preset debug-x64-profile
    ./cmake-build/x64_profile/Debug/lib-test-cases_x64 "[profile]"

This preset compiles the sblib with compiler generated calls for every load and store and counts
them in test/sblib/src/access_profile.cpp. The sources of the sblib stay unchanged. The test
src/knx/test_mask0701_profile.cpp prints the accesses of typical operations with a MultiSensorAktor
like configuration. All other test cases run in this build as well, except the DHT tests
(src/test_dht.cpp): they implement the same compiler generated calls for dht.cpp themselves.
