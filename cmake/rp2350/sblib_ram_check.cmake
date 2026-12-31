# sblib_ram_check.cmake - check after linking that the interrupt path of the RP2350 runs from RAM.
#
# Usage (cmake/rp2350/pico_sdk_setup.cmake runs it for every executable target linked with the sblib memory map):
#   cmake -DELF=<elf> -DOBJDUMP=<objdump> [-DADDR2LINE=<addr2line>] [-DCXXFILT=<c++filt>]
#         [-DREPORT=<file>] -P sblib_ram_check.cmake
#   cmake -DDISASSEMBLY=<output of objdump -d> [-DREPORT=<file>] -P sblib_ram_check.cmake   (test, no toolchain)
#   [-DLINKER_SCRIPT=<file>] another memory map instead of sblib/linker/rp2350/memmap_default.ld (test)
#
# The functions of the bus, timer and PIO interrupts come into RAM by a list of object files in the EXCLUDE_FILE
# lists of sblib/linker/rp2350/memmap_default.ld. A new or renamed file in the interrupt path would run from the
# flash (XIP, cache miss in the interrupt). This script reads the disassembly of the linked program, follows the
# direct calls and jumps (bl, b, b<cond>, cbz, cbnz, linker veneers) from the interrupt entries below and fails if
# a function reached this way lies in the XIP area 0x10000000-0x1fffffff (RP2350 datasheet, section 2.2 "Address
# map"). ROM and RAM are allowed. Indirect calls (virtual functions, function pointers) are not followed; the
# implementations of the bus callbacks, of the address table and of the calls behind it are entries of their own
# (RAM_CHECK_ENTRY_PATTERNS). Not checked (no entries, they lie in flash): behind readAddrTable() of the BCU2 and the
# masks derived from it, BCU2::readUserMemory() calls the memory extension (UserMemoryExtension), and the user EEPROM
# calls its backend (UserEepromStore, EepromPageStore etc.), if one is set, and the MemMapper, if the table address
# lies outside of the user EEPROM and the user RAM; the MemMapper then also reads from the XIP. See
# doc/rp2350/porting-guide.md.
# The message names the function, its caller and its source file; the object file of that source file belongs into
# both EXCLUDE_FILE lists. The script sees only functions: it fails as well if the two lists differ, otherwise the
# constants of an object could stay in flash while its code runs from RAM.
# An inline function of a sblib header lies where the linker takes its copy from, often an object of the application
# in flash (e.g. UserRamBCU1::statusOffset() with an own BCU on BcuBase): SBLIB_RAM_FUNCTION (sblib/ram_function.h)
# places every copy in RAM. Its vtable stays with the object that emits it.
# REPORT=<file>: also lists every direct call from any RAM function into the flash (measurement, never an error).

cmake_minimum_required(VERSION 3.23)
string(TIMESTAMP _start "%s%f")

# Interrupt entries of the sblib (mangled names), the only list of them. An entry missing in a program is skipped,
# except in a program with Bus::timerInterruptHandler(): there every entry must exist and every pattern of
# RAM_CHECK_ENTRY_PATTERNS must match at least one function, otherwise a function was renamed or its signature changed
# (except RAM_CHECK_CONDITIONAL_PATTERNS in a program without a function of their class, see there).
set(RAM_CHECK_ENTRIES
    # alarmIrq(): alarm interrupt of the timer emulation, sblib/src/rp2350/timer.cpp,
    # registered with irq_set_exclusive_handler() in claimAlarm(), called by Timer::begin()
    _ZN12_GLOBAL__N_18alarmIrqEv
    # pioRxIrq(): DMA interrupt of the RX edges of the PIO bus, sblib/src/rp2350/timer_pio_rx.cpp,
    # registered with irq_set_exclusive_handler() in pioRxBegin()
    _ZN12_GLOBAL__N_18pioRxIrqEv
    # Bus handler of the sblib: TIMER16_1_IRQHandler, defined by BUS_TIMER_INTERRUPT_HANDLER (sblib/inc/sblib/eib/bus.h)
    # in sblib/src/eib/bcu_base.cpp, and Bus::timerInterruptHandler() (sblib/src/eib/bus.cpp) called by it. alarmIrq
    # reaches the handler only through a function pointer (callIrqHandler() in sblib/src/rp2350/timer.cpp).
    TIMER16_1_IRQHandler
    _ZN3Bus21timerInterruptHandlerEv
)
# Entries by a pattern of the mangled name: the functions that the bus interrupt calls virtually (sblib/src/eib/bus.cpp)
# - the implementations of the bus callbacks (CallbackBus in sblib/inc/sblib/eib/callback_bus.h),
#   e.g. CallbackBcu::finishedSendingTelegram(bool) and CallbackBcu::getLayerStatus() const
# - the address table (AddrTables in sblib/inc/sblib/eib/addr_tables.h): Bus::handleTelegram() calls indexOfAddr() and
#   tableLength() for every group telegram, AddrTables::indexOfAddr() and tableLength() call readAddrTable() virtually,
#   e.g. AddrTablesBCU2::indexOfAddr(int) and
#   AddrTablesBCU1::readAddrTable(unsigned long, unsigned char*, unsigned long)
# - behind readAddrTable() (sblib/src/eib/addr_tables*.cpp, BCU2::readUserMemory() and BcuDefault::readUserMemory()):
#   readBlock() of the user EEPROM and of the user RAM (Memory::read() calls it virtually), Memory::inRange(),
#   addrTabAddr() of the user EEPROM of the BCU2 and the SYSTEMB, statusOffset() of the user RAM (UserRam::readBlock())
# - the callbacks of the BCU: BcuDefault::layerStatus() (CallbackBcu::getLayerStatus()) and BcuBase::send()
#   (TLayer4::finishedSendingTelegram() sends the next telegram)
# - the acknowledge filter of a coupler (Bus::setAckFilter(), option SBLIB_BUS_ACK_FILTER): TpPort::acknowledgeFilter()
#   of the TP port (sbfwd/src/tp_port.cpp) and the network layer and queue of sbfwd behind it
# - the further buses of a device (option SBLIB_BUS_COUNT, sblib/src/rp2350/bus_extra.cpp): extraBusRxIrq(), the DMA
#   interrupt of their RX edges (registered with irq_set_exclusive_handler() for all of them), and the bus handlers
#   TIMER_BUS1_IRQHandler and TIMER_BUS2_IRQHandler that the application defines (BUS_TIMER_INTERRUPT_HANDLER)
# The classes are named: only the implementations that the interrupt reaches are entries.
set(RAM_CHECK_ENTRY_PATTERNS
    "^_ZN[0-9]+[A-Za-z_][A-Za-z0-9_]*23finishedSendingTelegramEb$"
    "^_ZNK[0-9]+[A-Za-z_][A-Za-z0-9_]*14getLayerStatusEv$"
    "^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11indexOfAddrEi$"
    "^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11tableLengthERt$"
    "^_ZN[0-9]+AddrTables[A-Za-z0-9_]*13readAddrTableE[jm]Ph[jm]$"
    "^_ZNK10UserEeprom9readBlockE[jm]Ph[jm]$"
    "^_ZNK14UserEepromBCU29readBlockE[jm]Ph[jm]$"
    "^_ZNK7UserRam9readBlockE[jm]Ph[jm]$"
    "^_ZNK6Memory7inRangeE[jm]$"
    "^_ZNK14UserEepromBCU211addrTabAddrEv$"
    "^_ZNK17UserEepromSYSTEMB11addrTabAddrEv$"
    "^_ZNK11UserRamBCU112statusOffsetEv$"
    "^_ZN10BcuDefault11layerStatusEv$"
    "^_ZN7BcuBase4sendEPht$"
    "^_ZN6TpPort17acknowledgeFilterEPvPKht$"
    "^_ZN12_GLOBAL__N_113extraBusRxIrqEv$"
    "^TIMER_BUS[12]_IRQHandler$"
)
# One pattern per class, so that a renamed class is not covered by the function of another one. A pattern of this list
# must match only if the program has a function of the class given in RAM_CHECK_PATTERN_CLASSES at the same position.
# That is the class of the pattern or the class of the address table that always comes with it: with the class of the
# pattern renamed, the second name still makes the pattern required and the rule fails (both renamed at once would not).
# - the BCU1 has no UserEepromBCU2 and no addrTabAddr(), its address table lies at a fixed place
#   (UserEepromBCU1::addrTableOffset()); every BCU2, mask and SYSTEMB has readBlock() and addrTabAddr() of
#   UserEepromBCU2 (and AddrTablesBCU2)
# - only the SYSTEMB has UserEepromSYSTEMB::addrTabAddr() (and AddrTablesSYSTEMB), a BCU2 and a mask have not
# Measured in the RP programs (examples/rp2350-knx-bcu1 and the five of examples/rp2350-bcu-types, Release and Debug):
# UserEeprom::readBlock() in all six, the functions of UserEepromBCU2 and AddrTablesBCU2 in the five bcu-types, those of
# UserEepromSYSTEMB and AddrTablesSYSTEMB only in rp2350-bcu-systemb.
# - a program with its own BCU on BcuBase (no BcuDefault) may have no address table and no user EEPROM: the patterns of
#   AddrTables, UserEeprom::readBlock() and BcuDefault::layerStatus() must match only if the program has a function of a
#   class whose name begins with one of these three (e.g. AddrTablesBCU1, UserEepromBCU2). A program of BcuDefault has
#   all three: with one of them renamed, the other two still make its patterns required (all three renamed at once
#   would not). A class name in a parameter (e.g. Bus::setAddressTable(AddrTables*)) does not count.
# - only a coupler has the TP port: TpPort::acknowledgeFilter() must match only if the program has a function of TpPort
# - only a device with further buses has their RX interrupt and their handlers: extraBusRxIrq() and the pattern of
#   TIMER_BUS1_IRQHandler must match only if the program has the constructor of ExtraBusTimer (sblib/extra_bus.h)
set(RAM_CHECK_CONDITIONAL_PATTERNS
    "^_ZNK14UserEepromBCU29readBlockE[jm]Ph[jm]$"
    "^_ZNK14UserEepromBCU211addrTabAddrEv$"
    "^_ZNK17UserEepromSYSTEMB11addrTabAddrEv$"
    "^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11indexOfAddrEi$"
    "^_ZN[0-9]+AddrTables[A-Za-z0-9_]*11tableLengthERt$"
    "^_ZN[0-9]+AddrTables[A-Za-z0-9_]*13readAddrTableE[jm]Ph[jm]$"
    "^_ZNK10UserEeprom9readBlockE[jm]Ph[jm]$"
    "^_ZN10BcuDefault11layerStatusEv$"
    "^_ZN6TpPort17acknowledgeFilterEPvPKht$"
    "^_ZN12_GLOBAL__N_113extraBusRxIrqEv$"
    "^TIMER_BUS[12]_IRQHandler$"
)
set(RAM_CHECK_PATTERN_CLASSES
    "^_ZNK?(14UserEepromBCU2|14AddrTablesBCU2)"
    "^_ZNK?(14UserEepromBCU2|14AddrTablesBCU2)"
    "^_ZNK?(17UserEepromSYSTEMB|17AddrTablesSYSTEMB)"
    "^_ZNK?[0-9]+(AddrTables|UserEeprom|BcuDefault)"
    "^_ZNK?[0-9]+(AddrTables|UserEeprom|BcuDefault)"
    "^_ZNK?[0-9]+(AddrTables|UserEeprom|BcuDefault)"
    "^_ZNK?[0-9]+(AddrTables|UserEeprom|BcuDefault)"
    "^_ZNK?[0-9]+(AddrTables|UserEeprom|BcuDefault)"
    "^_ZNK?6TpPort"
    "^_ZN13ExtraBusTimer"
    "^_ZN13ExtraBusTimer"
)
# Not checked: timer interrupt handlers of an application (TIMER16_0_IRQHandler etc.). An application that needs one in
# RAM places it there with __not_in_flash_func.

# out = TRUE if the address (8 hex digits, lower case) lies in the XIP area 0x10000000-0x1fffffff
function(ram_check_in_xip address out)
    if(address MATCHES "^1[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]$")
        set(${out} TRUE PARENT_SCOPE)
    else()
        set(${out} FALSE PARENT_SCOPE)
    endif()
endfunction()

# Runs a tool of the toolchain with the arguments ARGN, out = its output lines (empty without the tool)
function(ram_check_tool_lines tool out)
    set(_lines "")
    if(tool)
        execute_process(COMMAND "${tool}" ${ARGN} OUTPUT_VARIABLE _text RESULT_VARIABLE _rc ERROR_QUIET)
        if(_rc EQUAL 0)
            string(REPLACE ";" "," _text "${_text}")
            string(REPLACE "\n" ";" _lines "${_text}")
        endif()
    endif()
    set(${out} "${_lines}" PARENT_SCOPE)
endfunction()

# The EXCLUDE_FILE lists of .text and .rodata in the memory map must name the same objects
if(NOT LINKER_SCRIPT)
    set(LINKER_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../../sblib/linker/rp2350/memmap_default.ld")
endif()
file(READ "${LINKER_SCRIPT}" _ld)
foreach(_section IN ITEMS text rodata)
    if(NOT _ld MATCHES "EXCLUDE_FILE\\(([^)]+)\\) *\\.${_section}\\*\\)")
        message(FATAL_ERROR "RP2350 RAM check: no EXCLUDE_FILE list of .${_section} in ${LINKER_SCRIPT}")
    endif()
    string(REGEX REPLACE "[ \t\r\n]+" ";" _objects "${CMAKE_MATCH_1}")
    list(REMOVE_ITEM _objects "")
    list(SORT _objects)
    set(_objects_${_section} "${_objects}")
endforeach()
if(NOT _objects_text STREQUAL _objects_rodata)
    set(_only_text "")
    foreach(_object IN LISTS _objects_text)
        if(NOT _object IN_LIST _objects_rodata)
            list(APPEND _only_text "${_object}")
        endif()
    endforeach()
    set(_only_rodata "")
    foreach(_object IN LISTS _objects_rodata)
        if(NOT _object IN_LIST _objects_text)
            list(APPEND _only_rodata "${_object}")
        endif()
    endforeach()
    list(JOIN _only_text " " _only_text)
    list(JOIN _only_rodata " " _only_rodata)
    message(FATAL_ERROR "RP2350 RAM check: the EXCLUDE_FILE lists of .text and .rodata in ${LINKER_SCRIPT} differ "
            "(only in .text: ${_only_text}; only in .rodata: ${_only_rodata}). Both lists must name the same objects.")
endif()

if(DISASSEMBLY)
    set(_dis "${DISASSEMBLY}")
    set(_name "${DISASSEMBLY}")
else()
    if(NOT ELF OR NOT OBJDUMP)
        message(FATAL_ERROR "sblib_ram_check.cmake: ELF and OBJDUMP (or DISASSEMBLY) must be set")
    endif()
    set(_dis "${ELF}.ram_check.dis")
    set(_name "${ELF}")
    execute_process(COMMAND "${OBJDUMP}" -d "${ELF}" OUTPUT_FILE "${_dis}" RESULT_VARIABLE _rc ERROR_VARIABLE _err)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "sblib_ram_check.cmake: ${OBJDUMP} -d ${ELF} failed (${_rc}): ${_err}")
    endif()
endif()

# Function labels "20000c40 <name>:" and direct branches "20000c6a:\tf2c0 8087 \tblt.w\t20000d7c <name+0x13c>"
set(_branch "\t(b|bl|cbz|cbnz|beq|bne|bcs|bcc|bhs|blo|bmi|bpl|bvs|bvc|bhi|bls|bge|blt|bgt|ble|bal)(\\.[nw])?\t")
file(STRINGS "${_dis}" _lines REGEX "^[0-9a-f]+ <[^>]+>:$|${_branch}(r[0-9]+, )?[0-9a-f]+ <[^>]+>$")
if(NOT DISASSEMBLY)
    file(REMOVE "${_dis}")
endif()

set(_functions "")
set(_current "")
foreach(_line IN LISTS _lines)
    if(_line MATCHES "^([0-9a-f]+) <([^>]+)>:$")
        set(_current "${CMAKE_MATCH_1}")
        set(_label "${CMAKE_MATCH_2}")
        list(APPEND _functions ${_current})
        set(_name_${_current} "${_label}")
        if(NOT DEFINED "_addr_${_label}")
            set("_addr_${_label}" ${_current})
        endif()
    elseif(_current AND _line MATCHES "${_branch}(r[0-9]+, )?([0-9a-f]+) <([^>+]+)(\\+0x([0-9a-f]+))?>$")
        set(_target "${CMAKE_MATCH_4}")
        set(_label "${CMAKE_MATCH_5}")
        if(CMAKE_MATCH_7)
            # Jump into the middle of a function: the callee is the function at the start of the label
            if(_label STREQUAL "${_name_${_current}}")
                continue()
            endif()
            math(EXPR _target "0x${_target} - 0x${CMAKE_MATCH_7}" OUTPUT_FORMAT HEXADECIMAL)
            string(SUBSTRING "${_target}" 2 -1 _target)
            string(TOLOWER "${_target}" _target)
            string(LENGTH "${_target}" _length)
            while(_length LESS 8)
                string(PREPEND _target "0")
                math(EXPR _length "${_length} + 1")
            endwhile()
        endif()
        if(NOT _target STREQUAL _current)
            list(APPEND _calls_${_current} ${_target})
            if(NOT DEFINED _name_${_target})
                set(_name_${_target} "${_label}")
            endif()
        endif()
    endif()
endforeach()

# Linker veneer __<name>_veneer: a long branch to <name>
foreach(_function IN LISTS _functions)
    if(_name_${_function} MATCHES "^__(.+)_veneer$")
        if(DEFINED "_addr_${CMAKE_MATCH_1}")
            list(APPEND _calls_${_function} ${_addr_${CMAKE_MATCH_1}})
        endif()
    endif()
endforeach()

# Breadth-first search from the entries, _via_<address> = caller (address) or ENTRY
set(_queue "")
set(_found "")
foreach(_entry IN LISTS RAM_CHECK_ENTRIES)
    if(DEFINED "_addr_${_entry}")
        set(_address ${_addr_${_entry}})
        list(APPEND _queue ${_address})
        list(APPEND _found ${_entry})
        set(_via_${_address} ENTRY)
    endif()
endforeach()
foreach(_function IN LISTS _functions)
    set(_index 0)
    foreach(_pattern IN LISTS RAM_CHECK_ENTRY_PATTERNS)
        if(_name_${_function} MATCHES "${_pattern}")
            set(_pattern_hit_${_index} TRUE)
            if(NOT DEFINED _via_${_function})
                list(APPEND _queue ${_function})
                list(APPEND _found ${_name_${_function}})
                set(_via_${_function} ENTRY)
            endif()
        endif()
        math(EXPR _index "${_index} + 1")
    endforeach()
endforeach()
# With the bus every fixed entry must be there and every pattern must match a function; a missing entry or a pattern
# without a match means a renamed function or a changed signature, its path would stay unchecked
if(DEFINED _addr__ZN3Bus21timerInterruptHandlerEv)
    set(_missing "")
    foreach(_entry IN LISTS RAM_CHECK_ENTRIES)
        if(NOT DEFINED "_addr_${_entry}")
            list(APPEND _missing ${_entry})
        endif()
    endforeach()
    if(_missing)
        message(FATAL_ERROR "RP2350 RAM check of ${_name}: the program has Bus::timerInterruptHandler(), but the "
                "interrupt entries ${_missing} are missing. Renamed? Update RAM_CHECK_ENTRIES in "
                "${CMAKE_CURRENT_LIST_FILE}.")
    endif()
    # A string, not a list: the patterns contain brackets
    set(_unmatched "")
    set(_index 0)
    foreach(_pattern IN LISTS RAM_CHECK_ENTRY_PATTERNS)
        if(NOT _pattern_hit_${_index})
            set(_required TRUE)
            list(FIND RAM_CHECK_CONDITIONAL_PATTERNS "${_pattern}" _conditional)
            if(_conditional GREATER -1)
                # Required only with a function of the class
                list(GET RAM_CHECK_PATTERN_CLASSES ${_conditional} _class)
                set(_required FALSE)
                foreach(_function IN LISTS _functions)
                    if(_name_${_function} MATCHES "${_class}")
                        set(_required TRUE)
                        break()
                    endif()
                endforeach()
            endif()
            if(_required)
                string(APPEND _unmatched " \"${_pattern}\"")
            endif()
        endif()
        math(EXPR _index "${_index} + 1")
    endforeach()
    if(_unmatched)
        message(FATAL_ERROR "RP2350 RAM check of ${_name}: the program has Bus::timerInterruptHandler(), but the "
                "entry patterns${_unmatched} match no function. Renamed or signature changed? Update "
                "RAM_CHECK_ENTRY_PATTERNS in ${CMAKE_CURRENT_LIST_FILE}.")
    endif()
endif()
set(_name_ENTRY "interrupt entry")
set(_reached 0)
set(_flash "")
while(_queue)
    list(POP_FRONT _queue _address)
    math(EXPR _reached "${_reached} + 1")
    ram_check_in_xip(${_address} _in_xip)
    if(_in_xip)
        list(APPEND _flash ${_address})
    endif()
    foreach(_callee IN LISTS _calls_${_address})
        if(NOT DEFINED _via_${_callee})
            set(_via_${_callee} ${_address})
            list(APPEND _queue ${_callee})
        endif()
    endforeach()
endwhile()

# Caller of a function in flash: the function that called it, a veneer in between is skipped
foreach(_address IN LISTS _flash)
    set(_caller ${_via_${_address}})
    while(NOT _caller STREQUAL "ENTRY" AND _name_${_caller} MATCHES "_veneer$")
        set(_caller ${_via_${_caller}})
    endwhile()
    set(_caller_${_address} ${_caller})
endforeach()

# Measurement: every direct call from a RAM function (0x2xxxxxxx) into the flash
if(REPORT)
    set(_pairs "")
    foreach(_function IN LISTS _functions)
        if(_function MATCHES "^2" AND NOT _name_${_function} MATCHES "_veneer$")
            set(_seen "")
            foreach(_callee IN LISTS _calls_${_function})
                # A call through a veneer counts as a call of the veneer target
                if(_name_${_callee} MATCHES "_veneer$" AND _calls_${_callee})
                    list(GET _calls_${_callee} 0 _callee)
                endif()
                ram_check_in_xip(${_callee} _in_xip)
                if(_in_xip AND NOT _callee IN_LIST _seen)
                    list(APPEND _seen ${_callee})
                    list(APPEND _pairs "${_function}>${_callee}")
                endif()
            endforeach()
        endif()
    endforeach()
    set(_addresses "")
    set(_names "")
    foreach(_pair IN LISTS _pairs)
        string(REPLACE ">" ";" _pair "${_pair}")
        list(GET _pair 0 _caller)
        list(GET _pair 1 _callee)
        list(APPEND _addresses ${_caller})
        list(APPEND _names "${_name_${_caller}}" "${_name_${_callee}}")
    endforeach()
    set(_sources "")
    set(_demangled "")
    if(_pairs AND NOT DISASSEMBLY)
        ram_check_tool_lines("${ADDR2LINE}" _sources -e "${ELF}" ${_addresses})
        ram_check_tool_lines("${CXXFILT}" _demangled ${_names})
    endif()
    list(LENGTH _pairs _count)
    string(CONCAT _text "# Direct calls from RAM functions into the flash: ${_count} (${_name})\n"
                        "# caller source\tcaller\tcallee\n")
    set(_index 0)
    foreach(_pair IN LISTS _pairs)
        math(EXPR _n0 "2 * ${_index}")
        math(EXPR _n1 "2 * ${_index} + 1")
        list(GET _names ${_n0} _caller)
        list(GET _names ${_n1} _callee)
        list(LENGTH _demangled _length)
        if(_length GREATER _n1)
            list(GET _demangled ${_n0} _caller)
            list(GET _demangled ${_n1} _callee)
        endif()
        set(_source "?")
        list(LENGTH _sources _length)
        if(_length GREATER _index)
            list(GET _sources ${_index} _source)
        endif()
        string(APPEND _text "${_source}\t${_caller}\t${_callee}\n")
        math(EXPR _index "${_index} + 1")
    endforeach()
    file(WRITE "${REPORT}" "${_text}")
endif()

list(LENGTH _found _entries)
if(_flash)
    set(_addresses "")
    set(_names "")
    foreach(_address IN LISTS _flash)
        set(_caller ${_caller_${_address}})
        list(APPEND _addresses ${_address})
        list(APPEND _names "${_name_${_address}}" "${_name_${_caller}}")
    endforeach()
    set(_sources "")
    set(_demangled "")
    if(NOT DISASSEMBLY)
        ram_check_tool_lines("${ADDR2LINE}" _sources -e "${ELF}" ${_addresses})
        ram_check_tool_lines("${CXXFILT}" _demangled ${_names})
    endif()
    set(_text "")
    set(_index 0)
    foreach(_address IN LISTS _flash)
        set(_caller ${_caller_${_address}})
        math(EXPR _n0 "2 * ${_index}")
        math(EXPR _n1 "2 * ${_index} + 1")
        set(_function "${_name_${_address}}")
        set(_caller_name "${_name_${_caller}}")
        list(LENGTH _demangled _length)
        if(_length GREATER _n1)
            list(GET _demangled ${_n0} _function)
            list(GET _demangled ${_n1} _caller_name)
        endif()
        set(_source "unknown")
        list(LENGTH _sources _length)
        if(_length GREATER _index)
            list(GET _sources ${_index} _source)
        endif()
        if(_name_${_address} MATCHES "_veneer$")
            set(_source "linker veneer in flash")
        endif()
        set(_caller_at " at 0x${_caller}")
        if(_caller STREQUAL "ENTRY")
            set(_caller_at "")
        endif()
        string(APPEND _text "  ${_function} at 0x${_address} (flash)\n"
                            "    called by ${_caller_name}${_caller_at}\n"
                            "    source ${_source}\n")
        math(EXPR _index "${_index} + 1")
    endforeach()
    list(LENGTH _flash _count)
    message(FATAL_ERROR "RP2350 RAM check of ${_name}: ${_count} function(s) of the interrupt path in flash "
            "(entries ${_found}):\n${_text}"
            "Add the object file of the source to both EXCLUDE_FILE lists in sblib/linker/rp2350/memmap_default.ld, "
            "e.g. *libsblib_rp2350.a:<file>.cpp.o* for sblib/src/.../<file>.cpp. An inline function of a sblib header "
            "(source .../sblib/inc/...) may be emitted in an object of the application: mark it with "
            "SBLIB_RAM_FUNCTION (sblib/ram_function.h).")
endif()

string(TIMESTAMP _end "%s%f")
math(EXPR _ms "(${_end} - ${_start}) / 1000")
message("RP2350 RAM check of ${_name}: ${_entries} interrupt entries, ${_reached} functions reached, none in flash "
        "(${_ms} ms)")
