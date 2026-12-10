/* Shortened sblib/linker/rp2350/memmap_default.ld: bus.cpp is missing in the EXCLUDE_FILE list of .rodata */
SECTIONS
{
    .text : {
        *(EXCLUDE_FILE(*libgcc.a: *libsblib_rp2350.a:bus.cpp.o*
                      *libsblib_rp2350.a:timer.cpp.o*) .text*)
        *(EXCLUDE_FILE(*crtend?.o *crtend.o) .ctors)
    } > FLASH
    .rodata : {
        *(EXCLUDE_FILE(*libgcc.a: *libsblib_rp2350.a:timer.cpp.o*) .rodata*)
    } > FLASH
}
