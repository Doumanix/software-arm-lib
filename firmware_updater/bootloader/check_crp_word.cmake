# Fails if the word at address 0x2FC of a flash image starting at 0x0 is one of the code read protection
# values of the LPC111x boot ROM (UM10398, chapter "Code read protection"). The linker script does not reserve
# this word, so any code change can place such a value there. CRP3 disables SWD and ISP permanently.
#
# Usage: cmake -DIMAGE=<image.bin> -P check_crp_word.cmake

if(NOT EXISTS "${IMAGE}")
    message(FATAL_ERROR "Image not found: ${IMAGE}")
endif()
file(SIZE "${IMAGE}" _imageSize)
if(_imageSize LESS 768)
    return()
endif()

# Bytes at 0x2FC..0x2FF in file order (little endian)
file(READ "${IMAGE}" _crpWord OFFSET 764 LIMIT 4 HEX)
set(_crpValues
    "78563412" # CRP1   0x12345678
    "21436587" # CRP2   0x87654321
    "65872143" # CRP3   0x43218765
    "7073694e" # NO_ISP 0x4E697370
)
if(_crpWord IN_LIST _crpValues)
    message(FATAL_ERROR "${IMAGE}: the word at 0x2FC (bytes ${_crpWord}) is a code read protection value")
endif()
