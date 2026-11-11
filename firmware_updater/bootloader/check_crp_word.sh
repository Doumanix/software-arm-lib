#!/bin/sh
# MCUXpresso post-build check, same as check_crp_word.cmake in the CMake build: fails if the word at
# address 0x2FC of an image starting at 0x0 is one of the code read protection values of the LPC111x
# boot ROM (UM10398, chapter "Code read protection"). CRP3 disables SWD and ISP permanently.
# MCUXpresso ignores the exit code of post-build steps. Therefore the error line has the GCC format,
# which marks the build as failed, and the .axf is removed, so it can not be flashed and the next build
# links again. Needs only arm-none-eabi-objcopy and od (busybox of MCUXpresso on Windows).
#
# Usage: sh check_crp_word.sh <image.axf>

axf="$1"
bin="${axf}.crp.bin"
if ! arm-none-eabi-objcopy -O binary "${axf}" "${bin}"; then
    echo "${axf}:1: error: CRP check: objcopy failed"
    rm -f "${axf}" "${bin}"
    exit 1
fi
# Bytes at 0x2FC..0x2FF in file order (little endian), nothing to check for images below 768 bytes
word=""
size=$(wc -c < "${bin}" | tr -d ' \r\n')
if [ "${size}" -ge 768 ]; then
    word=$(od -An -tx1 -j764 -N4 "${bin}" | tr -d ' \r\n')
fi
rm -f "${bin}"
case "${word}" in
    78563412 | 21436587 | 65872143 | 7073694e) # CRP1, CRP2, CRP3, NO_ISP
        echo "${axf}:1: error: the word at 0x2FC (bytes ${word}) is a code read protection value"
        rm -f "${axf}"
        exit 1
        ;;
esac
echo "CRP check: ${axf} ok (bytes at 0x2FC: ${word})"
