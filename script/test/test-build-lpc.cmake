# Tests for script/build-lpc.cmake, on Windows and Linux, without network, toolchain or real build.
#
# Usage, from the root of the checkout:
#   cmake [-DNINJA=<file>] [-DT_WORK_DIR=<dir>] [-DT_KEEP=ON] -P script/test/test-build-lpc.cmake
# Options:
#   -DNINJA=<file>       Ninja for the preset cases, default ninja in PATH; without one these cases are skipped
#   -DT_WORK_DIR=<dir>   parent of the temporary test folder, default TMPDIR, TEMP or /tmp
#   -DT_KEEP=ON          keep the temporary test folder
#
# Each case copies build-lpc.cmake into a test tree in a temporary folder with its own tool-pins.txt and small
# projects with their own CMakePresets.json, runs it as a process of its own and checks the exit code, the
# message and the files below .toolchain/ and the build directory. Downloads use file:// URLs to archives made
# by the test (-DSB_ARM_TOOLCHAIN_URL, -DSB_NINJA_URL), with their SHA-256 in the test tool-pins.txt. The
# compiler and Ninja of the download and search cases are copies of the running cmake executable: the script
# only runs them with --version. The preset cases build projects without a language with the Ninja given above;
# a custom target writes a small .bin instead of compiling. PATH of the script holds no compiler and no Ninja,
# the environment variable ARM_TOOLCHAIN_PATH is cleared. Each case prints PASS, FAIL or SKIP, the last line
# the sum; the exit code is not 0 if a case fails.
#
# Not checked: downloads over the network and the pinned hashes of tool-pins.txt, macOS and other hosts without a
# pin, the text/data/bss columns of the summary (they need arm-none-eabi-size and an ELF), -DSB_JOBS, the real
# presets of the repository.

cmake_minimum_required(VERSION 3.28)

get_filename_component(T_REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(T_SCRIPT "${T_REPO}/script/build-lpc.cmake")
if(CMAKE_HOST_WIN32)
    set(T_EXE ".exe")
else()
    set(T_EXE "")
endif()

if(T_WORK_DIR)
    set(_parent "${T_WORK_DIR}")
elseif(DEFINED ENV{TMPDIR} AND NOT "$ENV{TMPDIR}" STREQUAL "")
    set(_parent "$ENV{TMPDIR}")
elseif(DEFINED ENV{TEMP} AND NOT "$ENV{TEMP}" STREQUAL "")
    set(_parent "$ENV{TEMP}")
else()
    set(_parent "/tmp")
endif()
file(TO_CMAKE_PATH "${_parent}" _parent)
string(RANDOM LENGTH 8 ALPHABET "0123456789abcdef" _id)
file(MAKE_DIRECTORY "${_parent}")
get_filename_component(_parent "${_parent}" REALPATH)
set(T_WORK "${_parent}/test-build-lpc-${_id}")
file(MAKE_DIRECTORY "${T_WORK}")

if(NOT NINJA)
    find_program(NINJA ninja NO_CACHE)
endif()

# Results
set_property(GLOBAL PROPERTY T_PASS 0)
set_property(GLOBAL PROPERTY T_FAIL 0)
set_property(GLOBAL PROPERTY T_SKIP 0)
set_property(GLOBAL PROPERTY T_FAILED "")

function(t_count kind)
    get_property(_n GLOBAL PROPERTY T_${kind})
    math(EXPR _n "${_n} + 1")
    set_property(GLOBAL PROPERTY T_${kind} ${_n})
endfunction()

# A case: t_begin, any number of t_expect_*, t_end
function(t_begin name)
    set_property(GLOBAL PROPERTY T_CASE "${name}")
    set_property(GLOBAL PROPERTY T_ERRORS "")
endfunction()

function(t_error text)
    set_property(GLOBAL APPEND PROPERTY T_ERRORS "${text}")
endfunction()

function(t_end)
    get_property(_case GLOBAL PROPERTY T_CASE)
    get_property(_errors GLOBAL PROPERTY T_ERRORS)
    if(_errors)
        t_count(FAIL)
        set_property(GLOBAL APPEND PROPERTY T_FAILED "${_case}")
        message("FAIL ${_case}")
        foreach(_e IN LISTS _errors)
            message("       ${_e}")
        endforeach()
        get_property(_out GLOBAL PROPERTY T_OUT)
        message("       output: ${_out}")
    else()
        t_count(PASS)
        message("PASS ${_case}")
    endif()
endfunction()

function(t_skip name why)
    t_count(SKIP)
    message("SKIP ${name} (${why})")
endfunction()

# Runs a copy of build-lpc.cmake in <root> with the -D options in ARGN. The output, with all white space folded to
# one space (CMake wraps long messages), goes to the global property T_OUT, the exit code to T_RC.
function(t_run root)
    set(_path "${T_WORK}/empty-path")
    if(CMAKE_HOST_WIN32)
        file(TO_CMAKE_PATH "$ENV{SystemRoot}/System32" _sys)
        set(_path "${_path};${_sys}")
    endif()
    if(T_RUN_PATH)
        set(_path "${T_RUN_PATH};${_path}")
    endif()
    if(NOT CMAKE_HOST_WIN32)
        string(REPLACE ";" ":" _path "${_path}")
    endif()
    set(_old_path "$ENV{PATH}")
    set(_old_arm "$ENV{ARM_TOOLCHAIN_PATH}")
    set(ENV{PATH} "${_path}")
    set(ENV{ARM_TOOLCHAIN_PATH} "${T_RUN_ARM_ENV}")
    execute_process(COMMAND "${CMAKE_COMMAND}" ${ARGN} -P "${root}/script/build-lpc.cmake"
                    WORKING_DIRECTORY "${root}" RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    set(ENV{PATH} "${_old_path}")
    set(ENV{ARM_TOOLCHAIN_PATH} "${_old_arm}")
    string(REGEX REPLACE "[ \t\r\n]+" " " _out "${_out}")
    set_property(GLOBAL PROPERTY T_OUT "${_out}")
    set_property(GLOBAL PROPERTY T_RC "${_rc}")
endfunction()

function(t_expect_rc what)
    get_property(_rc GLOBAL PROPERTY T_RC)
    if(what STREQUAL "0" AND NOT _rc STREQUAL "0")
        t_error("exit code ${_rc}, expected 0")
    elseif(what STREQUAL "error" AND _rc STREQUAL "0")
        t_error("exit code 0, expected an error")
    endif()
endfunction()

function(t_expect_text text)
    get_property(_out GLOBAL PROPERTY T_OUT)
    string(REGEX REPLACE "[ \t\r\n]+" " " text "${text}")
    string(FIND "${_out}" "${text}" _pos)
    if(_pos EQUAL -1)
        t_error("missing in the output: ${text}")
    endif()
endfunction()

function(t_expect_no_text text)
    get_property(_out GLOBAL PROPERTY T_OUT)
    string(FIND "${_out}" "${text}" _pos)
    if(NOT _pos EQUAL -1)
        t_error("unexpected in the output: ${text}")
    endif()
endfunction()

function(t_expect_exists path)
    if(NOT EXISTS "${path}")
        t_error("missing: ${path}")
    endif()
endfunction()

function(t_expect_missing path)
    if(EXISTS "${path}")
        t_error("should not exist: ${path}")
    endif()
endfunction()

function(t_expect_sha256 path sha)
    if(NOT EXISTS "${path}")
        t_error("missing: ${path}")
        return()
    endif()
    file(SHA256 "${path}" _actual)
    if(NOT _actual STREQUAL sha)
        t_error("SHA-256 of ${path} is ${_actual}, expected ${sha}")
    endif()
endfunction()

# file:// URL of a local file
function(t_url path out)
    if(path MATCHES "^/")
        set(${out} "file://${path}" PARENT_SCOPE)
    else()
        set(${out} "file:///${path}" PARENT_SCOPE)
    endif()
endfunction()

# Fake tools: copies of cmake, which runs with --version, and files that do not run
set(T_FAKE "${T_WORK}/fake")
file(MAKE_DIRECTORY "${T_WORK}/empty-path" "${T_FAKE}/arm/bin" "${T_FAKE}/ninja" "${T_FAKE}/no-gcc"
                    "${T_FAKE}/broken/bin")
function(t_copy_cmake dest)
    get_filename_component(_dir "${dest}" DIRECTORY)
    get_filename_component(_name "${dest}" NAME)
    file(MAKE_DIRECTORY "${_dir}")
    file(COPY_FILE "${CMAKE_COMMAND}" "${dest}")
    file(CHMOD "${dest}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE)
endfunction()
t_copy_cmake("${T_FAKE}/arm/bin/arm-none-eabi-gcc${T_EXE}")
t_copy_cmake("${T_FAKE}/ninja/ninja${T_EXE}")
foreach(_f "${T_FAKE}/broken/bin/arm-none-eabi-gcc${T_EXE}" "${T_FAKE}/broken/ninja${T_EXE}")
    file(WRITE "${_f}" "not a program\n")
    file(CHMOD "${_f}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endforeach()
set(T_FAKE_ARM -DARM_TOOLCHAIN_PATH=${T_FAKE}/arm)
set(T_FAKE_NINJA -DNINJA=${T_FAKE}/ninja/ninja${T_EXE})

# Archives: <name>.zip of the folder <stage>/<name>
set(T_ARCHIVES "${T_WORK}/archives")
function(t_archive name)
    set(_stage "${T_WORK}/stage/${name}")
    foreach(_entry IN LISTS ARGN)
        if(_entry MATCHES "^(.*)=cmake$")
            t_copy_cmake("${_stage}/${CMAKE_MATCH_1}")
        else()
            file(WRITE "${_stage}/${_entry}" "test\n")
        endif()
    endforeach()
    file(MAKE_DIRECTORY "${T_ARCHIVES}")
    file(GLOB _top RELATIVE "${_stage}" "${_stage}/*")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${T_ARCHIVES}/${name}.zip" --format=zip ${_top}
                    WORKING_DIRECTORY "${_stage}" RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "Could not create the test archive ${name}.zip")
    endif()
    file(SHA256 "${T_ARCHIVES}/${name}.zip" _sha)
    set(T_SHA_${name} "${_sha}" PARENT_SCOPE)
    t_url("${T_ARCHIVES}/${name}.zip" _url)
    set(T_URL_${name} "${_url}" PARENT_SCOPE)
endfunction()
set(_gcc "bin/arm-none-eabi-gcc${T_EXE}")
t_archive(arm-top "arm-gnu-toolchain-test/${_gcc}=cmake" "arm-gnu-toolchain-test/share/readme.txt")
t_archive(arm-flat "${_gcc}=cmake" "share/readme.txt")
t_archive(arm-none "bin/readme.txt")
t_archive(arm-two "a/${_gcc}=cmake" "b/${_gcc}=cmake")
t_archive(ninja-flat "ninja${T_EXE}=cmake")
t_archive(ninja-top "ninja-test/ninja${T_EXE}=cmake")
t_archive(ninja-none "readme.txt")
t_url("${T_WORK}/does-not-exist.zip" T_URL_missing)

# Pins: the required keys with test values; ARGN replaces lines (KEY=VALUE), removes them (KEY=<remove>) or
# appends lines (+<line>)
set(T_ARM_VERSION "9.9.rel9")
set(T_NINJA_VERSION "9.9.9")
set(T_ARM_DIR ".toolchain/arm-gnu-toolchain-${T_ARM_VERSION}")
set(T_NINJA_DIR ".toolchain/ninja-${T_NINJA_VERSION}")
function(t_pins out arm_sha ninja_sha)
    set(_lines
        "# test pins"
        ""
        "ARM_GNU_VERSION=${T_ARM_VERSION}"
        "ARM_GNU_BASE_URL=file:///unused/${T_ARM_VERSION}/binrel"
        "ARM_GNU_LINUX_X86_64_FILE=arm-gnu-toolchain-${T_ARM_VERSION}-x86_64.tar.xz"
        "ARM_GNU_LINUX_X86_64_SHA256=${arm_sha}"
        "ARM_GNU_WINDOWS_X86_64_FILE=arm-gnu-toolchain-${T_ARM_VERSION}-mingw.zip"
        "ARM_GNU_WINDOWS_X86_64_SHA256=${arm_sha}"
        "NINJA_VERSION=${T_NINJA_VERSION}"
        "NINJA_BASE_URL=file:///unused/v${T_NINJA_VERSION}"
        "NINJA_LINUX_X86_64_FILE=ninja-linux.zip"
        "NINJA_LINUX_X86_64_SHA256=${ninja_sha}"
        "NINJA_WINDOWS_X86_64_FILE=ninja-win.zip"
        "NINJA_WINDOWS_X86_64_SHA256=${ninja_sha}")
    foreach(_change IN LISTS ARGN)
        if(_change MATCHES "^\\+(.*)$")
            list(APPEND _lines "${CMAKE_MATCH_1}")
        elseif(_change MATCHES "^([A-Z0-9_]+)=(.*)$")
            set(_key "${CMAKE_MATCH_1}")
            set(_value "${CMAKE_MATCH_2}")
            set(_new "")
            foreach(_line IN LISTS _lines)
                if(_line MATCHES "^${_key}=")
                    if(NOT _value STREQUAL "<remove>")
                        list(APPEND _new "${_key}=${_value}")
                    endif()
                else()
                    list(APPEND _new "${_line}")
                endif()
            endforeach()
            set(_lines "${_new}")
        endif()
    endforeach()
    list(JOIN _lines "\n" _text)
    set(${out} "${_text}\n" PARENT_SCOPE)
endfunction()
t_pins(T_PINS_DEFAULT "${T_SHA_arm-top}" "${T_SHA_ninja-flat}")

# Test trees: <root>/script/build-lpc.cmake and tool-pins.txt, the four fixed projects and examples/.
# Kind "stop": sblib has no workflow build-arm-all, so the script stops right after the tools ("no workflowPresets
# entry"). Kind "step": the workflow of sblib starts with a step of type package. Kind "build": all projects build.
set(T_FIXED sblib vendor/CMSIS_CORE_LPC11xx firmware_updater/bootloader firmware_updater/bootloaderupdater)
set(T_TREE_INDEX 0)
function(t_presets dir json)
    file(WRITE "${dir}/CMakePresets.json" "${json}")
endfunction()

# Presets of a buildable project: configure preset cfg (Ninja Multi-Config, Debug and Release), the hidden build
# presets base (Release, target two) and mid (inherits base as a list), and the build step given as JSON
function(t_build_project dir step_json)
    file(MAKE_DIRECTORY "${dir}")
    file(WRITE "${dir}/one.txt" "one\n")
    file(WRITE "${dir}/two.txt" "two two\n")
    file(WRITE "${dir}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.28)
project(test_project NONE)
foreach(_name one two)
    add_custom_target(${_name}
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/$<CONFIG>"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/${_name}.txt"
                "${CMAKE_BINARY_DIR}/$<CONFIG>/${_name}.bin")
endforeach()
]=])
    string(JSON _name GET "${step_json}" name)
    t_presets("${dir}" "{
  \"version\": 6,
  \"configurePresets\": [
    {\"name\": \"cfg\", \"generator\": \"Ninja Multi-Config\",
     \"cacheVariables\": {\"CMAKE_CONFIGURATION_TYPES\": \"Debug;Release\"}}
  ],
  \"buildPresets\": [
    {\"name\": \"base\", \"hidden\": true, \"configurePreset\": \"cfg\", \"configuration\": \"Release\",
     \"targets\": [\"two\"]},
    {\"name\": \"mid\", \"hidden\": true, \"inherits\": [\"base\"]},
    ${step_json}
  ],
  \"workflowPresets\": [
    {\"name\": \"other\", \"steps\": [{\"type\": \"configure\", \"name\": \"cfg\"}]},
    {\"name\": \"build-arm-all\", \"steps\": [{\"type\": \"configure\", \"name\": \"cfg\"},
                                            {\"type\": \"build\", \"name\": \"${_name}\"}]}
  ]
}
")
endfunction()

function(t_tree kind pins out)
    get_property(_index GLOBAL PROPERTY T_TREE_INDEX)
    if(NOT _index)
        set(_index 0)
    endif()
    math(EXPR _index "${_index} + 1")
    set_property(GLOBAL PROPERTY T_TREE_INDEX ${_index})
    set(_root "${T_WORK}/tree-${_index}")
    file(MAKE_DIRECTORY "${_root}/script")
    file(COPY_FILE "${T_SCRIPT}" "${_root}/script/build-lpc.cmake")
    file(WRITE "${_root}/script/tool-pins.txt" "${pins}")
    if(kind STREQUAL "stop")
        file(MAKE_DIRECTORY "${_root}/sblib")
        t_presets("${_root}/sblib" "{\"version\": 6, \"workflowPresets\": []}\n")
    elseif(kind STREQUAL "step")
        file(MAKE_DIRECTORY "${_root}/sblib")
        t_presets("${_root}/sblib" "{\"version\": 6, \"workflowPresets\": [{\"name\": \"build-arm-all\", \"steps\": [
    {\"type\": \"package\", \"name\": \"pkg\"}, {\"type\": \"configure\", \"name\": \"cfg\"}]}]}\n")
    elseif(kind STREQUAL "build")
        # sblib: configuration and targets (as a string) directly; vendor: inherits a string; bootloader: inherits
        # a list; bootloaderupdater: two targets; examples/a: inherits over two levels; examples/b: no build-arm-all
        t_build_project("${_root}/sblib"
                        [=[{"name": "direct", "configurePreset": "cfg", "configuration": "Debug", "targets": "one"}]=])
        t_build_project("${_root}/vendor/CMSIS_CORE_LPC11xx"
                        "{\"name\": \"by-string\", \"inherits\": \"base\"}")
        t_build_project("${_root}/firmware_updater/bootloader"
                        "{\"name\": \"by-list\", \"inherits\": [\"base\"]}")
        t_build_project("${_root}/firmware_updater/bootloaderupdater"
        [=[{"name": "both", "configurePreset": "cfg", "configuration": "Debug", "targets": ["one", "two"]}]=])
        t_build_project("${_root}/examples/a" "{\"name\": \"leaf\", \"inherits\": \"mid\"}")
        t_build_project("${_root}/examples/b" "{\"name\": \"leaf\", \"inherits\": \"mid\"}")
        file(READ "${_root}/examples/b/CMakePresets.json" _json)
        string(REPLACE "build-arm-all" "build-other" _json "${_json}")
        file(WRITE "${_root}/examples/b/CMakePresets.json" "${_json}")
        file(MAKE_DIRECTORY "${_root}/examples/no-presets")
    endif()
    set(${out} "${_root}" PARENT_SCOPE)
endfunction()

set(T_STOP_TEXT "sblib/CMakePresets.json: no workflowPresets entry 'build-arm-all'")

# ---------------------------------------------------------------------------------------------------------------
# Pins parser
t_begin("pins: comments, indented comments and empty lines are ignored")
t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "+   # indented comment" "+" "+  " "+#KEY=no")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("Compiler from -DARM_TOOLCHAIN_PATH")
t_expect_text("${T_STOP_TEXT}")
t_end()

t_begin("pins: CRLF line endings are accepted, the CR is not part of the value")
string(REPLACE "\n" "\r\n" _pins "${T_PINS_DEFAULT}")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("Ninja from -DNINJA")
t_expect_text("${T_STOP_TEXT}")
t_end()

# Square brackets and semicolons would disturb CMake lists, so the line is appended as text
function(t_case_character what line)
    t_begin("pins: ${what} in a value is rejected")
    set(_pins "${T_PINS_DEFAULT}")
    string(APPEND _pins "${line}\n")
    t_tree(stop "${_pins}" _root)
    t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
    t_expect_rc(error)
    t_expect_text("tool-pins.txt:15: unsupported character")
    t_end()
endfunction()
t_case_character("an opening square bracket" "EXTRA_URL=file:///unused/x[1")
t_case_character("a closing square bracket" "EXTRA_URL=file:///unused/x]1")
t_case_character("a semicolon" "EXTRA_FILE=a\;b")

t_begin("pins: a line without = is rejected")
t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "+NINJA_VERSION")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("tool-pins.txt:15: expected KEY=VALUE, found 'NINJA_VERSION'")
t_end()

t_begin("pins: a key with lower-case letters is rejected")
t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "+Ninja_Extra=1")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("tool-pins.txt:15: expected KEY=VALUE")
t_end()

t_begin("pins: a duplicate key is rejected")
t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "+NINJA_VERSION=${T_NINJA_VERSION}")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("tool-pins.txt:15: duplicate key NINJA_VERSION")
t_end()

foreach(_key ARM_GNU_VERSION ARM_GNU_BASE_URL ARM_GNU_LINUX_X86_64_FILE ARM_GNU_LINUX_X86_64_SHA256
             ARM_GNU_WINDOWS_X86_64_FILE ARM_GNU_WINDOWS_X86_64_SHA256 NINJA_VERSION NINJA_BASE_URL
             NINJA_LINUX_X86_64_FILE NINJA_LINUX_X86_64_SHA256 NINJA_WINDOWS_X86_64_FILE NINJA_WINDOWS_X86_64_SHA256)
    t_begin("pins: missing ${_key} is rejected")
    t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "${_key}=<remove>")
    t_tree(stop "${_pins}" _root)
    t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
    t_expect_rc(error)
    t_expect_text("tool-pins.txt: missing value for ${_key}")
    t_end()
endforeach()

t_begin("pins: an empty value of a required key is rejected")
t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "NINJA_WINDOWS_X86_64_SHA256=")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("tool-pins.txt: missing value for NINJA_WINDOWS_X86_64_SHA256")
t_end()

foreach(_case "ARM_GNU_BASE_URL;file:///unused/9.9.rel8/binrel;does not contain the version ${T_ARM_VERSION}"
              "ARM_GNU_LINUX_X86_64_FILE;arm-gnu-toolchain-x86_64.tar.xz;does not contain the version"
              "ARM_GNU_WINDOWS_X86_64_FILE;arm-gnu-toolchain-mingw.zip;does not contain the version"
              "NINJA_BASE_URL;file:///unused/v9.9.8;does not contain NINJA_VERSION ${T_NINJA_VERSION}")
    list(GET _case 0 _key)
    list(GET _case 1 _value)
    list(GET _case 2 _text)
    t_begin("pins: ${_key} without the version is rejected")
    t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-flat}" "${_key}=${_value}")
    t_tree(stop "${_pins}" _root)
    t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
    t_expect_rc(error)
    t_expect_text("${_key} ${_text}")
    t_end()
endforeach()

# ---------------------------------------------------------------------------------------------------------------
# Download
foreach(_archive arm-top arm-flat)
    t_begin("download: Arm GNU with the right hash (${_archive}) is extracted to .toolchain/")
    t_pins(_pins "${T_SHA_${_archive}}" "${T_SHA_ninja-flat}")
    t_tree(stop "${_pins}" _root)
    t_run("${_root}" ${T_FAKE_NINJA} "-DSB_ARM_TOOLCHAIN_URL=${T_URL_${_archive}}")
    t_expect_rc(error)
    t_expect_text("Downloading Arm GNU Toolchain ${T_ARM_VERSION}")
    t_expect_text("Compiler from .toolchain:")
    t_expect_text("${T_STOP_TEXT}")
    t_expect_exists("${_root}/${T_ARM_DIR}/${_gcc}")
    t_expect_exists("${_root}/${T_ARM_DIR}/share/readme.txt")
    t_expect_sha256("${_root}/.toolchain/downloads/${_archive}.zip" "${T_SHA_${_archive}}")
    t_expect_missing("${_root}/.toolchain/downloads/${_archive}.zip.part")
    t_expect_missing("${_root}/${T_ARM_DIR}.extract")
    t_end()
endforeach()

foreach(_archive ninja-flat ninja-top)
    t_begin("download: Ninja with the right hash (${_archive}) is extracted to .toolchain/")
    t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_${_archive}}")
    t_tree(stop "${_pins}" _root)
    t_run("${_root}" ${T_FAKE_ARM} "-DSB_NINJA_URL=${T_URL_${_archive}}")
    t_expect_rc(error)
    t_expect_text("Downloading Ninja ${T_NINJA_VERSION}")
    t_expect_text("Ninja from .toolchain:")
    t_expect_text("${T_STOP_TEXT}")
    t_expect_exists("${_root}/${T_NINJA_DIR}/ninja${T_EXE}")
    t_expect_missing("${_root}/.toolchain/downloads/${_archive}.zip.part")
    t_expect_missing("${_root}/${T_NINJA_DIR}.extract")
    t_end()
endforeach()

t_begin("download: Arm GNU with a wrong hash stops, nothing extracted, no .part")
t_pins(_pins "${T_SHA_arm-flat}" "${T_SHA_ninja-flat}")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_NINJA} "-DSB_ARM_TOOLCHAIN_URL=${T_URL_arm-top}")
t_expect_rc(error)
t_expect_text("SHA-256 of ${T_URL_arm-top} is ${T_SHA_arm-top}, expected ${T_SHA_arm-flat}. Nothing extracted.")
t_expect_no_text("Compiler from")
t_expect_missing("${_root}/.toolchain/downloads/arm-top.zip.part")
t_expect_missing("${_root}/.toolchain/downloads/arm-top.zip")
t_expect_missing("${_root}/${T_ARM_DIR}")
t_expect_missing("${_root}/${T_ARM_DIR}.extract")
t_end()

t_begin("download: Ninja with a wrong hash stops, nothing extracted, no .part")
t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_ninja-top}")
t_tree(stop "${_pins}" _root)
t_run("${_root}" ${T_FAKE_ARM} "-DSB_NINJA_URL=${T_URL_ninja-flat}")
t_expect_rc(error)
t_expect_text("SHA-256 of ${T_URL_ninja-flat} is ${T_SHA_ninja-flat}, expected ${T_SHA_ninja-top}. Nothing extracted.")
t_expect_no_text("Ninja from")
t_expect_missing("${_root}/.toolchain/downloads/ninja-flat.zip.part")
t_expect_missing("${_root}/.toolchain/downloads/ninja-flat.zip")
t_expect_missing("${_root}/${T_NINJA_DIR}")
t_end()

t_begin("download: an unreachable URL stops, no .part")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_NINJA} "-DSB_ARM_TOOLCHAIN_URL=${T_URL_missing}")
t_expect_rc(error)
t_expect_text("Download of Arm GNU Toolchain ${T_ARM_VERSION} from ${T_URL_missing} failed:")
t_expect_missing("${_root}/.toolchain/downloads/does-not-exist.zip.part")
t_expect_missing("${_root}/.toolchain/downloads/does-not-exist.zip")
t_expect_missing("${_root}/${T_ARM_DIR}")
t_end()

foreach(_case "arm-none;Arm GNU archive without the compiler stops;SB_ARM_TOOLCHAIN_URL;${_gcc}"
              "arm-two;Arm GNU archive with two compilers stops;SB_ARM_TOOLCHAIN_URL;${_gcc}"
              "ninja-none;Ninja archive without ninja stops;SB_NINJA_URL;ninja${T_EXE}")
    list(GET _case 0 _archive)
    list(GET _case 1 _title)
    list(GET _case 2 _option)
    list(GET _case 3 _probe)
    t_begin("download: ${_title}")
    if(_archive MATCHES "^arm")
        t_pins(_pins "${T_SHA_${_archive}}" "${T_SHA_ninja-flat}")
        set(_tool ${T_FAKE_NINJA})
    else()
        t_pins(_pins "${T_SHA_arm-top}" "${T_SHA_${_archive}}")
        set(_tool ${T_FAKE_ARM})
    endif()
    t_tree(stop "${_pins}" _root)
    t_run("${_root}" ${_tool} "-D${_option}=${T_URL_${_archive}}")
    t_expect_rc(error)
    t_expect_text("${_archive}.zip does not contain exactly one ${_probe}")
    t_end()
endforeach()

t_begin("download: an archive with a wrong hash in downloads/ is replaced")
t_tree(stop "${T_PINS_DEFAULT}" _root)
file(WRITE "${_root}/.toolchain/downloads/arm-top.zip" "old and broken\n")
t_run("${_root}" ${T_FAKE_NINJA} "-DSB_ARM_TOOLCHAIN_URL=${T_URL_arm-top}")
t_expect_rc(error)
t_expect_text("Downloading Arm GNU Toolchain ${T_ARM_VERSION}")
t_expect_text("Compiler from .toolchain:")
t_expect_sha256("${_root}/.toolchain/downloads/arm-top.zip" "${T_SHA_arm-top}")
t_expect_exists("${_root}/${T_ARM_DIR}/${_gcc}")
t_end()

t_begin("download: an archive with the right hash in downloads/ is used without download")
t_tree(stop "${T_PINS_DEFAULT}" _root)
file(MAKE_DIRECTORY "${_root}/.toolchain/downloads")
file(COPY_FILE "${T_ARCHIVES}/arm-top.zip" "${_root}/.toolchain/downloads/arm-top.zip")
string(REPLACE "does-not-exist" "arm-top" _url "${T_URL_missing}")
t_run("${_root}" ${T_FAKE_NINJA} "-DSB_ARM_TOOLCHAIN_URL=${_url}")
t_expect_rc(error)
t_expect_no_text("Downloading")
t_expect_text("Compiler from .toolchain:")
t_expect_exists("${_root}/${T_ARM_DIR}/${_gcc}")
t_end()

t_begin("download: -DSB_NO_DOWNLOAD=ON stops without download")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_NINJA} -DSB_NO_DOWNLOAD=ON "-DSB_ARM_TOOLCHAIN_URL=${T_URL_arm-top}")
t_expect_rc(error)
t_expect_text("Arm GNU Toolchain ${T_ARM_VERSION} not found and downloads are switched off (-DSB_NO_DOWNLOAD=ON)")
t_expect_no_text("Downloading")
t_expect_missing("${_root}/.toolchain")
t_end()

t_begin("download: Ninja with -DSB_NO_DOWNLOAD=ON stops without download")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_ARM} -DSB_NO_DOWNLOAD=ON "-DSB_NINJA_URL=${T_URL_ninja-flat}")
t_expect_rc(error)
t_expect_text("Ninja ${T_NINJA_VERSION} not found and downloads are switched off")
t_expect_missing("${_root}/.toolchain")
t_end()

t_begin("download: an earlier download in .toolchain/ is used without download")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_copy_cmake("${_root}/${T_ARM_DIR}/${_gcc}")
t_copy_cmake("${_root}/${T_NINJA_DIR}/ninja${T_EXE}")
t_run("${_root}" -DSB_NO_DOWNLOAD=ON)
t_expect_rc(error)
t_expect_text("Compiler from .toolchain:")
t_expect_text("Ninja from .toolchain:")
t_expect_text("${T_STOP_TEXT}")
t_end()

# ---------------------------------------------------------------------------------------------------------------
# Tool search
t_begin("search: -DARM_TOOLCHAIN_PATH without compiler stops and names the source")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" "-DARM_TOOLCHAIN_PATH=${T_FAKE}/no-gcc" ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("No ${_gcc} in ${T_FAKE}/no-gcc (from -DARM_TOOLCHAIN_PATH)")
t_end()

t_begin("search: ARM_TOOLCHAIN_PATH from the environment without compiler names the source")
t_tree(stop "${T_PINS_DEFAULT}" _root)
set(T_RUN_ARM_ENV "${T_FAKE}/no-gcc")
t_run("${_root}" ${T_FAKE_NINJA})
set(T_RUN_ARM_ENV "")
t_expect_rc(error)
t_expect_text("No ${_gcc} in ${T_FAKE}/no-gcc (from environment ARM_TOOLCHAIN_PATH)")
t_end()

t_begin("search: a compiler in PATH is used")
t_tree(stop "${T_PINS_DEFAULT}" _root)
set(T_RUN_PATH "${T_FAKE}/arm/bin")
t_run("${_root}" ${T_FAKE_NINJA} -DSB_NO_DOWNLOAD=ON)
set(T_RUN_PATH "")
t_expect_rc(error)
t_expect_text("Compiler from PATH: ${T_FAKE}/arm")
t_expect_text("${T_STOP_TEXT}")
t_end()

t_begin("search: a compiler that does not run stops")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" "-DARM_TOOLCHAIN_PATH=${T_FAKE}/broken" ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("${T_FAKE}/broken/${_gcc} does not run")
t_end()

t_begin("search: a Ninja that does not run stops")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_ARM} "-DNINJA=${T_FAKE}/broken/ninja${T_EXE}")
t_expect_rc(error)
t_expect_text("Ninja ${T_FAKE}/broken/ninja${T_EXE} (from -DNINJA) does not run")
t_end()

t_begin("search: -DNINJA=<dir> takes ninja in that folder")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_ARM} "-DNINJA=${T_FAKE}/ninja")
t_expect_rc(error)
t_expect_text("Ninja from -DNINJA: ${T_FAKE}/ninja/ninja${T_EXE}")
t_expect_text("${T_STOP_TEXT}")
t_end()

# ---------------------------------------------------------------------------------------------------------------
# Presets
t_begin("presets: a missing workflow build-arm-all stops and names the file")
t_tree(stop "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("${_root}/${T_STOP_TEXT}")
t_end()

t_begin("presets: an unsupported workflow step type stops")
t_tree(step "${T_PINS_DEFAULT}" _root)
t_run("${_root}" ${T_FAKE_ARM} ${T_FAKE_NINJA})
t_expect_rc(error)
t_expect_text("sblib: workflow step type 'package' is not supported")
t_end()

set(_build_cases
    "build run ends with exit code 0"
    "projects: the fixed ones and only examples with build-arm-all"
    "build preset with configuration and targets (string)"
    "build preset inherits a string"
    "build preset inherits a list"
    "build preset inherits over two levels"
    "build preset with two targets"
    "summary with size and SHA-256 of each .bin")
if(NOT NINJA)
    foreach(_case IN LISTS _build_cases)
        t_skip("presets: ${_case}" "no Ninja, pass -DNINJA=<file>")
    endforeach()
else()
    file(TO_CMAKE_PATH "${NINJA}" NINJA)
    t_tree(build "${T_PINS_DEFAULT}" _root)
    t_run("${_root}" ${T_FAKE_ARM} "-DNINJA=${NINJA}" -DSB_JOBS=1)
    set(_build "${_root}/build-lpc")
    set(_summary "")
    if(EXISTS "${_build}/build-lpc-summary.txt")
        file(STRINGS "${_build}/build-lpc-summary.txt" _summary)
    endif()
    file(SHA256 "${_root}/sblib/one.txt" _sha_one)
    file(SHA256 "${_root}/sblib/two.txt" _sha_two)
    file(SIZE "${_root}/sblib/one.txt" _size_one)
    file(SIZE "${_root}/sblib/two.txt" _size_two)
    # t_expect_row(<project> <config> <one|two>): the summary has this row; t_expect_no_row: it has not
    function(t_expect_row project config name)
        set(_regex "^${project} +${config} +${name}\\.bin +${_size_${name}} +- +- +- +- +${_sha_${name}}$")
        foreach(_line IN LISTS _summary)
            if(_line MATCHES "${_regex}")
                return()
            endif()
        endforeach()
        t_error("no summary row ${project} ${config} ${name}.bin ${_size_${name}} ${_sha_${name}}")
    endfunction()
    function(t_expect_no_row project name)
        foreach(_line IN LISTS _summary)
            if(_line MATCHES "^${project} .* ${name}\\.bin ")
                t_error("unexpected summary row: ${_line}")
            endif()
        endforeach()
    endfunction()

    list(GET _build_cases 0 _case)
    t_begin("presets: ${_case}")
    t_expect_rc(0)
    t_expect_text("Ninja from -DNINJA: ${NINJA}")
    t_end()

    list(GET _build_cases 1 _case)
    t_begin("presets: ${_case}")
    t_expect_text("Projects (5): sblib, vendor/CMSIS_CORE_LPC11xx, firmware_updater/bootloader, "
                  "firmware_updater/bootloaderupdater, examples/a --")
    t_end()

    list(GET _build_cases 2 _case)
    t_begin("presets: ${_case}")
    t_expect_text("sblib: build direct (Debug)")
    t_expect_row(sblib Debug one)
    t_expect_no_row(sblib two)
    t_end()

    list(GET _build_cases 3 _case)
    t_begin("presets: ${_case}")
    t_expect_text("vendor/CMSIS_CORE_LPC11xx: build by-string (Release)")
    t_expect_row(vendor/CMSIS_CORE_LPC11xx Release two)
    t_expect_no_row(vendor/CMSIS_CORE_LPC11xx one)
    t_end()

    list(GET _build_cases 4 _case)
    t_begin("presets: ${_case}")
    t_expect_text("firmware_updater/bootloader: build by-list (Release)")
    t_expect_row(firmware_updater/bootloader Release two)
    t_expect_no_row(firmware_updater/bootloader one)
    t_end()

    list(GET _build_cases 5 _case)
    t_begin("presets: ${_case}")
    t_expect_text("examples/a: build leaf (Release)")
    t_expect_row(examples/a Release two)
    t_expect_no_row(examples/a one)
    t_end()

    list(GET _build_cases 6 _case)
    t_begin("presets: ${_case}")
    t_expect_text("firmware_updater/bootloaderupdater: build both (Debug)")
    t_expect_row(firmware_updater/bootloaderupdater Debug one)
    t_expect_row(firmware_updater/bootloaderupdater Debug two)
    t_end()

    list(GET _build_cases 7 _case)
    t_begin("presets: ${_case}")
    t_expect_exists("${_build}/build-lpc-summary.txt")
    # one row per built .bin: sblib 1, vendor 1, bootloader 1, bootloaderupdater 2, examples/a 1
    set(_rows 0)
    set(_header 0)
    foreach(_line IN LISTS _summary)
        if(_line MATCHES "^[^ ]+ +(Debug|Release) +[^ ]+\\.bin +[0-9]+ ")
            math(EXPR _rows "${_rows} + 1")
        elseif(_line MATCHES "^Project +Config +File +Bytes +text +data +bss +Flash +SHA-256")
            set(_header 1)
        endif()
    endforeach()
    if(NOT _rows EQUAL 6 OR NOT _header EQUAL 1)
        t_error("summary has ${_rows} image rows (expected 6) and header ${_header} (expected 1)")
    endif()
    t_expect_text("Project Config File Bytes text data bss Flash SHA-256")
    t_expect_no_text("examples/b")
    t_end()
endif()

# ---------------------------------------------------------------------------------------------------------------
get_property(_pass GLOBAL PROPERTY T_PASS)
get_property(_fail GLOBAL PROPERTY T_FAIL)
get_property(_skip GLOBAL PROPERTY T_SKIP)
math(EXPR _total "${_pass} + ${_fail} + ${_skip}")
if(T_KEEP)
    message("Test folder kept: ${T_WORK}")
else()
    file(REMOVE_RECURSE "${T_WORK}")
endif()
message("test-build-lpc: ${_total} cases, ${_pass} passed, ${_fail} failed, ${_skip} skipped")
if(_fail GREATER 0)
    get_property(_failed GLOBAL PROPERTY T_FAILED)
    string(REPLACE ";" "\n  " _failed "${_failed}")
    message(FATAL_ERROR "Failed:\n  ${_failed}")
endif()
