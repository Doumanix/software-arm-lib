# Shared LPC11xx start-up code of the examples

Start-up code (`startup_lpc11xx.cpp`), C library hooks (`libc_stubs.cpp`) and linker sections (`lpc11xx_app_sections.ld`)
for the LPC1115 examples, used instead of the NXP start-up code and run-time library.
The files are copies of `common/lpc11xx` of theportapps; keep both in step.
Each MCUXpresso project links this folder as `src/lpc11xx` (`.project`), its fixed linker script
`linkscripts/<project>_mcux_standalone.ld` includes `lpc11xx_app_sections.ld`.
