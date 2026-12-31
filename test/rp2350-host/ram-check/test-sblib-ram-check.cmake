# Tests for cmake/rp2350/sblib_ram_check.cmake, without toolchain and without network.
#
# Usage (CTest test rp2350_ram_check_tests of test/rp2350-host):
#   cmake -P test/rp2350-host/ram-check/test-sblib-ram-check.cmake
#
# Each case runs the script as a process of its own on a shortened objdump -d output in fixtures/ (DISASSEMBLY instead
# of ELF and OBJDUMP) and checks the exit code and the message. The fixtures follow the address map of the RP2350
# (datasheet, section 2.2 "Address map"): ROM from 0x00000000, XIP flash from 0x10000000, SRAM from 0x20000000.
# The functions in .data stand for the interrupt path that the linker script places in RAM: the four fixed entries of
# the script (alarmIrq, pioRxIrq, TIMER16_1_IRQHandler, Bus::timerInterruptHandler) and the bus callbacks, the
# functions of the address table and those behind it, which are entries by a pattern of their names. A program with
# the bus must have a function for every pattern, so each fixture with Bus::timerInterruptHandler() has one (at
# 0x20002b00 and on if the case doesn't need it elsewhere). These fixtures stand for a BCU1: without a function of
# UserEepromBCU2 (or AddrTablesBCU2) the two patterns of UserEepromBCU2, readBlock() and addrTabAddr(), need not match;
# likewise the pattern of UserEepromSYSTEMB::addrTabAddr() without a function of UserEepromSYSTEMB or AddrTablesSYSTEMB.
# Without a function of AddrTables, UserEeprom and BcuDefault (own BCU on BcuBase, the bcubase fixtures) the patterns
# of these three classes need not match either.
#   ram-path-clean.dis              the path calls a ROM function; main() calls iapProgram() in flash, not reached
#   ram-path-to-flash.dis           Bus::handleTelegram() calls iapProgram() in flash through a linker veneer in RAM
#   ram-path-callback-to-flash.dis  the bus callback calls iapProgram() in flash through the veneer
#   ram-path-entry-missing.dis      as clean, but without pioRxIrq
#   ram-path-addr-table-to-flash.dis    as clean, with the address table: indexOfAddr(), tableLength() and
#                                       readAddrTable() are entries by a pattern, readAddrTable() calls the flash
#   memmap-lists-differ.ld              memory map whose EXCLUDE_FILE list of .rodata lacks bus.cpp
#   ram-path-layer-status-to-flash.dis  as clean, the callback CallbackBcu::getLayerStatus() calls the flash
#   ram-path-tail-call-to-flash.dis     Bus::handleTelegram() ends with a tail call b.w into the flash
#   ram-path-mid-function-to-flash.dis  Bus::handleTelegram() calls into the middle (+0x4) of Bus::idleState(),
#                                       which calls the flash
#   ram-path-conditional-to-flash.dis   Bus::handleTelegram() jumps with bne.n to Bus::idleState()
#   ram-path-pattern-unmatched.dis      as clean, but indexOfAddr() with another signature (unsigned short)
#   ram-path-no-bus.dis                 only alarmIrq and pioRxIrq, no bus and no function of a pattern
#   ram-path-read-block-to-flash.dis    as clean, UserEeprom::readBlock() calls iapProgram() through the veneer
#   ram-path-send-to-flash.dis          as clean, BcuBase::send() calls iapProgram() through the veneer
#   ram-path-tp-port-to-flash.dis       as clean, with the acknowledge filter of the TP port of a coupler, whose
#                                       CouplerNetworkLayer::decide() calls iapProgram() through the veneer
#   ram-path-extra-bus-to-flash.dis     as clean, with a further bus (ExtraBusTimer, TIMER_BUS1_IRQHandler): the RX
#                                       interrupt extraBusRxIrq() calls captureEventAt(), which calls the flash
#   ram-path-extra-bus-handler-missing.dis  as extra-bus-to-flash, but without TIMER_BUS1_IRQHandler and the flash
#   ram-path-bcu2-clean.dis             as clean, with UserEepromBCU2::readBlock() and addrTabAddr() (a BCU2)
#   ram-path-bcu2-addr-tab-missing.dis  as bcu2-clean, but without UserEepromBCU2::addrTabAddr()
#   ram-path-systemb-clean.dis          as bcu2-clean, plus UserEepromSYSTEMB::addrTabAddr() and AddrTablesSYSTEMB
#   ram-path-class-renamed-user-eeprom.dis  as bcu2-clean, UserEeprom renamed
#   ram-path-class-renamed-bcu2.dis     as bcu2-clean, UserEepromBCU2 renamed (UserEepromBCU3)
#   ram-path-class-renamed-systemb.dis  as systemb-clean, UserEepromSYSTEMB renamed (UserEepromSYSTEMC)
#   ram-path-bcubase-clean.dis          own BCU on BcuBase: as clean, but without a function of AddrTables, UserEeprom
#                                       and BcuDefault; AddrTables only as a parameter (Bus::setAddressTable())
#   ram-path-bcubase-addr-table.dis     as bcubase-clean, plus AddrTablesBCU1::readAddrTable()
#   ram-path-class-renamed-bcu-default.dis  as clean, BcuDefault renamed (BcuStandard)
#   ram-path-bcubase-status-offset-in-flash.dis  as bcubase-clean, UserRamBCU1::statusOffset() in flash (inline
#                                       function of a header, emitted in an object of the application)
# All other cases use the real memory map sblib/linker/rp2350/memmap_default.ld, so the clean case also checks that
# its two EXCLUDE_FILE lists are equal.
# The last line has the form of the Catch result, so that the CTest evaluation of the CI and of the port regression
# counts the cases.
#
# Not checked: the disassembly of a real program, the hook in cmake/rp2350/pico_sdk_setup.cmake, addr2line and c++filt
# (the RP2350 builds run them).

cmake_minimum_required(VERSION 3.28)

get_filename_component(T_REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(T_SCRIPT "${T_REPO}/cmake/rp2350/sblib_ram_check.cmake")
set(T_FIXTURES "${CMAKE_CURRENT_LIST_DIR}/fixtures")

set_property(GLOBAL PROPERTY T_CASES 0)
set_property(GLOBAL PROPERTY T_ASSERTIONS 0)
set_property(GLOBAL PROPERTY T_FAILED "")

# Counts an assertion; adds the case to the failed ones if the condition (arguments of if(), as a list) is false
function(t_check case condition text)
    set(_ok FALSE)
    cmake_language(EVAL CODE "if(${condition})\n    set(_ok TRUE)\nendif()")
    get_property(_n GLOBAL PROPERTY T_ASSERTIONS)
    math(EXPR _n "${_n} + 1")
    set_property(GLOBAL PROPERTY T_ASSERTIONS ${_n})
    if(NOT _ok)
        message("FAIL ${case}: ${text}")
        set_property(GLOBAL APPEND PROPERTY T_FAILED "${case}")
    endif()
endfunction()

# Runs the script on a fixture: out_rc = exit code, out_text = stdout and stderr with single spaces
# ARGN: more -D options of the script
function(t_run fixture out_rc out_text)
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DDISASSEMBLY=${T_FIXTURES}/${fixture}" ${ARGN} -P "${T_SCRIPT}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    set(${out_rc} "${_rc}" PARENT_SCOPE)
    # CMake wraps the lines of an error message: compare with single spaces
    string(REGEX REPLACE "[ \n]+" " " _text "${_out}${_err}")
    set(${out_text} "${_text}" PARENT_SCOPE)
    get_property(_n GLOBAL PROPERTY T_CASES)
    math(EXPR _n "${_n} + 1")
    set_property(GLOBAL PROPERTY T_CASES ${_n})
endfunction()

# Case 1: a path in RAM that calls into ROM passes; the flash function of main() is not part of the path
set(_case "clean path")
t_run(ram-path-clean.dis _rc _text)
t_check("${_case}" "${_rc} EQUAL 0" "exit code ${_rc}, expected 0:\n${_text}")
string(FIND "${_text}" "15 interrupt entries, 17 functions reached, none in flash" _pos)
t_check("${_case}" "${_pos} GREATER -1" "summary missing:\n${_text}")

# Case 2: a call from RAM into the flash (through a veneer) fails and names the function and the caller of the path
set(_case "call into flash")
t_run(ram-path-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "_Z10iapProgramPhPKhj at 0x10000240 (flash)" _pos)
t_check("${_case}" "${_pos} GREATER -1" "flash function missing:\n${_text}")
string(FIND "${_text}" "called by _ZN3Bus11handleTelegramEb at 0x20002ab0" _pos)
t_check("${_case}" "${_pos} GREATER -1" "caller missing:\n${_text}")

# Case 3: the bus callback is an entry by the pattern of its name; its call into the flash fails
set(_case "callback into flash")
t_run(ram-path-callback-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZN11CallbackBcu23finishedSendingTelegramEb at 0x20002ac0" _pos)
t_check("${_case}" "${_pos} GREATER -1" "callback as caller missing:\n${_text}")

# Case 4: a program with Bus::timerInterruptHandler() but without a fixed entry (renamed) fails and names the entry
set(_case "entry missing")
t_run(ram-path-entry-missing.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "interrupt entries _ZN12_GLOBAL__N_18pioRxIrqEv are missing" _pos)
t_check("${_case}" "${_pos} GREATER -1" "missing entry not named:\n${_text}")

# Case 5: the functions of the address table are entries by the pattern of their names
set(_case "address table into flash")
t_run(ram-path-addr-table-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZN14AddrTablesBCU113readAddrTableEmPhm at 0x20002ae8" _pos)
t_check("${_case}" "${_pos} GREATER -1" "readAddrTable() as caller missing:\n${_text}")
foreach(_entry IN ITEMS _ZN10AddrTables11indexOfAddrEi _ZN10AddrTables11tableLengthERt)
    string(FIND "${_text}" "${_entry}" _pos)
    t_check("${_case}" "${_pos} GREATER -1" "entry ${_entry} missing:\n${_text}")
endforeach()

# Case 6: different EXCLUDE_FILE lists of .text and .rodata fail and name the object
set(_case "lists differ")
t_run(ram-path-clean.dis _rc _text "-DLINKER_SCRIPT=${T_FIXTURES}/memmap-lists-differ.ld")
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "differ (only in .text: *libsblib_rp2350.a:bus.cpp.o*; only in .rodata: )" _pos)
t_check("${_case}" "${_pos} GREATER -1" "object missing in .rodata not named:\n${_text}")

# Case 7: the callback getLayerStatus() is an entry by the pattern of its name
set(_case "layer status callback into flash")
t_run(ram-path-layer-status-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZNK11CallbackBcu14getLayerStatusEv at 0x20002ac8" _pos)
t_check("${_case}" "${_pos} GREATER -1" "callback as caller missing:\n${_text}")

# Case 8: a tail call (b.w) is followed like a call
set(_case "tail call into flash")
t_run(ram-path-tail-call-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "_Z10iapProgramPhPKhj at 0x10000240 (flash) called by _ZN3Bus11handleTelegramEb" _pos)
t_check("${_case}" "${_pos} GREATER -1" "flash function or caller missing:\n${_text}")

# Case 9: a call into the middle of a function counts as a call of the function at the start of the label
set(_case "call into the middle of a function")
t_run(ram-path-mid-function-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZN3Bus9idleStateEv at 0x20002ad0" _pos)
t_check("${_case}" "${_pos} GREATER -1" "function of the label as caller missing:\n${_text}")

# Case 10: a conditional jump (bne) is followed like a call
set(_case "conditional jump")
t_run(ram-path-conditional-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZN3Bus9idleStateEv at 0x20002ad0" _pos)
t_check("${_case}" "${_pos} GREATER -1" "target of the jump as caller missing:\n${_text}")

# Case 11: with the bus, a pattern that matches no function (changed signature) fails and names the pattern
set(_case "pattern unmatched")
t_run(ram-path-pattern-unmatched.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "entry patterns \"^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11indexOfAddrEi$\" match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "pattern without a match not named:\n${_text}")

# Case 12: without the bus a pattern need not match (a program without the bus has no callbacks and no address table)
set(_case "no bus")
t_run(ram-path-no-bus.dis _rc _text)
t_check("${_case}" "${_rc} EQUAL 0" "exit code ${_rc}, expected 0:\n${_text}")
string(FIND "${_text}" "2 interrupt entries, 2 functions reached, none in flash" _pos)
t_check("${_case}" "${_pos} GREATER -1" "summary missing:\n${_text}")

# Case 13: readBlock() of the user EEPROM is an entry by the pattern of its name (behind readAddrTable())
set(_case "read block into flash")
t_run(ram-path-read-block-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZNK10UserEeprom9readBlockEmPhm at 0x20002b10" _pos)
t_check("${_case}" "${_pos} GREATER -1" "readBlock() as caller missing:\n${_text}")

# Case 14: BcuBase::send() is an entry by the pattern of its name
set(_case "send into flash")
t_run(ram-path-send-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "called by _ZN7BcuBase4sendEPht at 0x20002b24" _pos)
t_check("${_case}" "${_pos} GREATER -1" "send() as caller missing:\n${_text}")

# Case 14a: the acknowledge filter of the TP port is an entry by the pattern of its name, the functions behind it are
# followed; the fixtures without TpPort pass without it (conditional pattern)
set(_case "tp port filter into flash")
t_run(ram-path-tp-port-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:
${_text}")
string(FIND "${_text}" "called by _ZNK19CouplerNetworkLayer6decideEPKh8PortSide at 0x20002b3c" _pos)
t_check("${_case}" "${_pos} GREATER -1" "decide() as caller missing:
${_text}")

# Case 14b: the RX interrupt of the further buses is an entry by its name, the functions behind it are followed; the
# fixtures without ExtraBusTimer pass without it and without TIMER_BUS1_IRQHandler (conditional patterns)
set(_case "extra bus rx interrupt into flash")
t_run(ram-path-extra-bus-to-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:
${_text}")
string(FIND "${_text}" "called by _ZN12_GLOBAL__N_114captureEventAtEhim at 0x20002b54" _pos)
t_check("${_case}" "${_pos} GREATER -1" "captureEventAt() as caller missing:
${_text}")

# Case 14c: a program with a further bus but without its bus handler fails and names the pattern of the handler
set(_case "extra bus handler missing")
t_run(ram-path-extra-bus-handler-missing.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
set(_pattern "^TIMER_BUS[12]_IRQHandler$")
string(FIND "${_text}" "entry patterns \"${_pattern}\" match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "pattern of the bus handler not named:\n${_text}")

# Case 15: a BCU2 (function of UserEepromBCU2) with addrTabAddr() passes, addrTabAddr() is an entry
set(_case "bcu2 clean")
t_run(ram-path-bcu2-clean.dis _rc _text)
t_check("${_case}" "${_rc} EQUAL 0" "exit code ${_rc}, expected 0:\n${_text}")
string(FIND "${_text}" "17 interrupt entries, 19 functions reached, none in flash" _pos)
t_check("${_case}" "${_pos} GREATER -1" "summary missing:\n${_text}")

# Case 16: a BCU2 without addrTabAddr() fails and names the pattern (the BCU1 of the clean case passes without it)
set(_case "bcu2 addrTabAddr missing")
t_run(ram-path-bcu2-addr-tab-missing.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
set(_pattern "^_ZNK14UserEepromBCU211addrTabAddrEv$")
string(FIND "${_text}" "entry patterns \"${_pattern}\" match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "pattern of addrTabAddr() not named:\n${_text}")

# Case 17: a SYSTEMB (functions of UserEepromBCU2 and of UserEepromSYSTEMB) passes, both addrTabAddr() are entries
set(_case "systemb clean")
t_run(ram-path-systemb-clean.dis _rc _text)
t_check("${_case}" "${_rc} EQUAL 0" "exit code ${_rc}, expected 0:\n${_text}")
string(FIND "${_text}" "19 interrupt entries, 21 functions reached, none in flash" _pos)
t_check("${_case}" "${_pos} GREATER -1" "summary missing:\n${_text}")

# Cases 18 to 20: each class of the patterns renamed in a program that has the other ones (one pattern per class, a
# function of another class must not cover it); the rule names the pattern of the renamed class and no other
set(_user_eeprom "\"^_ZNK10UserEeprom9readBlockE[jm]Ph[jm]$\"")
set(_bcu2_read "\"^_ZNK14UserEepromBCU29readBlockE[jm]Ph[jm]$\"")
set(_bcu2_addr "\"^_ZNK14UserEepromBCU211addrTabAddrEv$\"")
set(_systemb_addr "\"^_ZNK17UserEepromSYSTEMB11addrTabAddrEv$\"")

# Case 18: UserEeprom renamed in a BCU2: UserEepromBCU2::readBlock() does not cover its pattern
set(_case "class UserEeprom renamed")
t_run(ram-path-class-renamed-user-eeprom.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "entry patterns ${_user_eeprom} match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "pattern of UserEeprom::readBlock() not named alone:\n${_text}")

# Case 19: UserEepromBCU2 renamed: the class of the address table still makes both of its patterns required
set(_case "class UserEepromBCU2 renamed")
t_run(ram-path-class-renamed-bcu2.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "entry patterns ${_bcu2_read} ${_bcu2_addr} match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "patterns of UserEepromBCU2 not named alone:\n${_text}")

# Case 20: UserEepromSYSTEMB renamed in a SYSTEMB: addrTabAddr() of UserEepromBCU2 does not cover its pattern
set(_case "class UserEepromSYSTEMB renamed")
t_run(ram-path-class-renamed-systemb.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "entry patterns ${_systemb_addr} match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "pattern of UserEepromSYSTEMB::addrTabAddr() not named alone:\n${_text}")

# Cases 21 to 23: the patterns of AddrTables, UserEeprom::readBlock() and BcuDefault::layerStatus() must match only in a
# program with a function of one of these classes
set(_addr_tables "\"^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11indexOfAddrEi$\"")
string(APPEND _addr_tables " \"^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11tableLengthERt$\"")
set(_layer_status "\"^_ZN10BcuDefault11layerStatusEv$\"")

# Case 21: an own BCU on BcuBase without these classes passes; the parameter type AddrTables does not count
set(_case "bcubase clean")
t_run(ram-path-bcubase-clean.dis _rc _text)
t_check("${_case}" "${_rc} EQUAL 0" "exit code ${_rc}, expected 0:\n${_text}")
string(FIND "${_text}" "10 interrupt entries, 12 functions reached, none in flash" _pos)
t_check("${_case}" "${_pos} GREATER -1" "summary missing:\n${_text}")

# Case 22: one function of the address table makes the patterns of all three classes required
set(_case "bcubase with address table")
t_run(ram-path-bcubase-addr-table.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "entry patterns ${_addr_tables} ${_user_eeprom} ${_layer_status} match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "patterns of the three classes not named:\n${_text}")

# Case 23: BcuDefault renamed: address table and user EEPROM still make its pattern required
set(_case "class BcuDefault renamed")
t_run(ram-path-class-renamed-bcu-default.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "entry patterns ${_layer_status} match no function" _pos)
t_check("${_case}" "${_pos} GREATER -1" "pattern of BcuDefault::layerStatus() not named alone:\n${_text}")

# Case 24: the inline UserRamBCU1::statusOffset() emitted in an object of the application lies in flash and fails
set(_case "bcubase statusOffset in flash")
t_run(ram-path-bcubase-status-offset-in-flash.dis _rc _text)
t_check("${_case}" "NOT ${_rc} EQUAL 0" "exit code 0, expected an error:\n${_text}")
string(FIND "${_text}" "_ZNK11UserRamBCU112statusOffsetEv at 0x10000248 (flash) called by interrupt entry" _pos)
t_check("${_case}" "${_pos} GREATER -1" "statusOffset() in flash not named:\n${_text}")
string(FIND "${_text}" "mark it with SBLIB_RAM_FUNCTION (sblib/ram_function.h)" _pos)
t_check("${_case}" "${_pos} GREATER -1" "hint for inline functions missing:\n${_text}")

get_property(_cases GLOBAL PROPERTY T_CASES)
get_property(_assertions GLOBAL PROPERTY T_ASSERTIONS)
get_property(_failed GLOBAL PROPERTY T_FAILED)
if(_failed)
    list(REMOVE_DUPLICATES _failed)
    message(FATAL_ERROR "test cases failed: ${_failed}")
endif()
message("All tests passed (${_assertions} assertions in ${_cases} test cases)")
