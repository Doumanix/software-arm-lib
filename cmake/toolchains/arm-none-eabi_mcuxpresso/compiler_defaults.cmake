# Version, default language standard and extension mode of the forced compilers, shared by both toolchain files
#
# The toolchain files skip the compiler detection (CMAKE_<LANG>_COMPILER_FORCED). Without the compiler version and its
# default standard CMake never turns C_STANDARD/CXX_STANDARD and C_EXTENSIONS/CXX_EXTENSIONS into -std=..., every target
# then builds with the default standard of the compiler. This file asks the compilers the same way the detection does
# (CMakeCCompilerId.c.in, CMakeCXXCompilerId.cpp.in): version from __GNUC__, __GNUC_MINOR__ and __GNUC_PATCHLEVEL__,
# default standard from __STDC_VERSION__ or __cplusplus, extensions on unless __STRICT_ANSI__ is defined.
# It sets CMAKE_<LANG>_COMPILER_VERSION, CMAKE_<LANG>_STANDARD_COMPUTED_DEFAULT and CMAKE_<LANG>_EXTENSIONS_COMPUTED_DEFAULT
# for C and CXX. If a compiler gives no answer, the variables stay unset and CMake adds no -std (as before) with a warning.

if(CMAKE_HOST_WIN32)
    set(_sb_null_device "NUL")
else()
    set(_sb_null_device "/dev/null")
endif()

function(_sb_set_compiler_defaults lang source_language)
    execute_process(COMMAND "${CMAKE_${lang}_COMPILER}" -x ${source_language} -dM -E "${_sb_null_device}"
                    OUTPUT_VARIABLE macros
                    RESULT_VARIABLE result
                    ERROR_QUIET)
    if(NOT result EQUAL 0 OR NOT macros MATCHES "#define __GNUC__ ([0-9]+)")
        message(WARNING "Could not read the predefined macros of ${CMAKE_${lang}_COMPILER}. "
                        "CMake does not know its default standard and ignores ${lang}_STANDARD and ${lang}_EXTENSIONS.")
        return()
    endif()
    set(version "${CMAKE_MATCH_1}")
    foreach(macro __GNUC_MINOR__ __GNUC_PATCHLEVEL__)
        if(macros MATCHES "#define ${macro} ([0-9]+)")
            string(APPEND version ".${CMAKE_MATCH_1}")
        endif()
    endforeach()

    set(standard "")
    if(lang STREQUAL "C" AND macros MATCHES "#define __STDC_VERSION__ ([0-9]+)L")
        set(level "${CMAKE_MATCH_1}")
        if(level GREATER 201710)
            set(standard 23)
        elseif(level GREATER 201112)
            set(standard 17)
        elseif(level GREATER 199901)
            set(standard 11)
        elseif(level EQUAL 199901)
            set(standard 99)
        else()
            set(standard 90)
        endif()
    elseif(lang STREQUAL "C")
        set(standard 90)
    elseif(macros MATCHES "#define __cplusplus ([0-9]+)L")
        set(level "${CMAKE_MATCH_1}")
        if(level GREATER 202302)
            set(standard 26)
        elseif(level GREATER 202002)
            set(standard 23)
        elseif(level GREATER 201703)
            set(standard 20)
        elseif(level GREATER 201402)
            set(standard 17)
        elseif(level GREATER 201103)
            set(standard 14)
        elseif(level EQUAL 201103)
            set(standard 11)
        else()
            set(standard 98)
        endif()
    endif()

    if(macros MATCHES "#define __STRICT_ANSI__ ")
        set(extensions OFF)
    else()
        set(extensions ON)
    endif()

    set(CMAKE_${lang}_COMPILER_VERSION "${version}" PARENT_SCOPE)
    set(CMAKE_${lang}_STANDARD_COMPUTED_DEFAULT "${standard}" PARENT_SCOPE)
    set(CMAKE_${lang}_EXTENSIONS_COMPUTED_DEFAULT "${extensions}" PARENT_SCOPE)
endfunction()

_sb_set_compiler_defaults(C c)
_sb_set_compiler_defaults(CXX c++)
