set(SBLIB_CORE_SRC
        inc/sblib/hardware/gpio_lpc11xx.h
        inc/sblib/hardware/gpio_rp2350_pico2_testboard.h
#        inc/sblib/hardware/gpio_lpc11xx_fused_io.h
#        inc/sblib/hardware/gpio_lpc11xx_gnax.h
        inc/sblib/internal/bootloader_commands.h
        inc/sblib/internal/iap.h
        inc/sblib/internal/pin_interrupt_pause.h
        inc/sblib/always_inline.h
        inc/sblib/analog_pin.h
        inc/sblib/arrays.h
        inc/sblib/bits.h
        inc/sblib/buffered_stream.h
        inc/sblib/core.h
        inc/sblib/debounce.h
        inc/sblib/digital_pin.h
        inc/sblib/hardware_descriptor.h
        inc/sblib/i2c_master.h
        inc/sblib/interrupt.h
        inc/sblib/io_pin_names.h
        inc/sblib/ioports.h
        inc/sblib/libconfig.h
        inc/sblib/main.h
        inc/sblib/math.h
        inc/sblib/mem_mapper.h
        inc/sblib/murmur_hash_3.h
        inc/sblib/onewire.h
        inc/sblib/platform.h
        inc/sblib/platform_detect.h
        inc/sblib/print.h
        inc/sblib/ring_buffer.h
        inc/sblib/serial_registers.h
        inc/sblib/serial.h
        inc/sblib/soft_uart.h
        inc/sblib/spi.h
        inc/sblib/spi_eeprom.h
        inc/sblib/stream.h
        inc/sblib/timeout.h
        inc/sblib/timer.h
        inc/sblib/types.h
        inc/sblib/usr_callback.h
        inc/sblib/utils.h
        inc/sblib/version.h
#        src/lpc11uxx/digital_pin.cpp
#        src/lpc11uxx/digital_pin_port.cpp
#        src/lpc11uxx/digital_pin_pulse.cpp
#        src/lpc11uxx/platform.cpp
        src/internal/bootloader_commands.cpp
        src/lpc11xx/digital_pin.cpp
        src/lpc11xx/digital_pin_port.cpp
        src/lpc11xx/digital_pin_pulse.cpp
        src/lpc11xx/i2c_master.cpp
        src/lpc11xx/platform.cpp
        src/analog_pin.cpp
        src/arrays.cpp
        src/buffered_stream.cpp
        src/debounce.cpp
        src/digital_pin_shift.cpp
        src/i2c_master.cpp
        src/iap.cpp
        src/ioports.cpp
        src/main.cpp
        src/mem_mapper.cpp
        src/murmur_hash_3.cpp
        src/new.cpp
        src/onewire.cpp
        src/print.cpp
        src/reverse_copy.cpp
        src/ring_buffer.cpp
        src/serial.cpp
        src/serial0.cpp
        src/soft_uart.cpp
        src/spi.cpp
        src/spi_eeprom.cpp
        src/stream.cpp
        src/timer.cpp
        src/utils.cpp
        src/version.cpp
)

set(SBLIB_KNX_SRC
        inc/sblib/eib/addr_tablesBCU1.h
        inc/sblib/eib/addr_tablesBCU2.h
        inc/sblib/eib/addr_tablesMASK0701.h
        inc/sblib/eib/addr_tablesMASK0705.h
        inc/sblib/eib/addr_tablesSYSTEMB.h
        inc/sblib/eib/apci.h
        inc/sblib/eib/bcu_base.h
        inc/sblib/eib/bcu_const.h
        inc/sblib/eib/bcu_default.h
        inc/sblib/eib/bcu1.h
        inc/sblib/eib/bcu2.h
        inc/sblib/eib/bus.h
        inc/sblib/eib/bus_const.h
        inc/sblib/eib/bus_debug.h
        inc/sblib/eib/callback_bcu.h
        inc/sblib/eib/callback_bus.h
        inc/sblib/eib/com_objects.h
        inc/sblib/eib/com_objectsBCU1.h
        inc/sblib/eib/com_objectsBCU2.h
        inc/sblib/eib/com_objectsMASK0701.h
        inc/sblib/eib/com_objectsMASK0705.h
        inc/sblib/eib/com_objectsSYSTEMB.h
        inc/sblib/eib/com_objects_debug.h
        inc/sblib/eib/datapoint_types.h
        inc/sblib/eib/eepromPageStore.h
        inc/sblib/eib/eepromStoreRegion.h
        inc/sblib/eib/knx_lpdu.h
        inc/sblib/eib/link_acknowledge.h
        inc/sblib/eib/knx_npdu.h
        inc/sblib/eib/knx_tlayer4.h
        inc/sblib/eib/knx_tpdu.h
        inc/sblib/eib/mask0701.h
        inc/sblib/eib/mask0705.h
        inc/sblib/eib/memory.h
        inc/sblib/eib/propertiesBCU2.h
        inc/sblib/eib/propertiesMASK0701.h
        inc/sblib/eib/propertiesMASK0705.h
        inc/sblib/eib/propertiesSYSTEMB.h
        inc/sblib/eib/property_types.h
        inc/sblib/eib/serial_number.h
        inc/sblib/eib/systemb.h
        inc/sblib/eib/systemb/access.h
        inc/sblib/eib/systemb/host.h
        inc/sblib/eib/systemb/layout.h
        inc/sblib/eib/systemb/management_link.h
        inc/sblib/eib/systemb/persist.h
        inc/sblib/eib/systemb/properties.h
        inc/sblib/eib/systemb/property_object_list.h
        inc/sblib/eib/systemb/services.h
        inc/sblib/eib/systemb/store.h
        inc/sblib/eib/systemb/transport.h
        inc/sblib/eib/types.h
        inc/sblib/eib/typesBCU1.h
        inc/sblib/eib/typesBCU2.h
        inc/sblib/eib/typesMASK0701.h
        inc/sblib/eib/typesMASK0705.h
        inc/sblib/eib/typesSYSTEMB.h
        inc/sblib/eib/userEeprom.h
        inc/sblib/eib/userEepromBackend.h
        inc/sblib/eib/userEepromFlash.h
        inc/sblib/eib/userEepromSpi.h
        inc/sblib/eib/userEepromStore.h
        inc/sblib/eib/userMemoryExtension.h
        inc/sblib/eib/writeDelay.h
        inc/sblib/eib/userEepromBCU1.h
        inc/sblib/eib/userEepromBCU2.h
        inc/sblib/eib/userEepromMASK0701.h
        inc/sblib/eib/userEepromMASK0705.h
        inc/sblib/eib/userEepromSYSTEMB.h
        inc/sblib/eib/userRam.h
        inc/sblib/eib/userRamBCU1.h
        inc/sblib/eib/userRamBCU2.h
        inc/sblib/eib/userRamMASK0701.h
        inc/sblib/eib/userRamMASK0705.h
        inc/sblib/eib/userRamSYSTEMB.h
        inc/sblib/eibBCU1.h
        inc/sblib/eibBCU2.h
        inc/sblib/eibMASK0701.h
        inc/sblib/eibMASK0705.h
        inc/sblib/eibSYSTEMB.h
        src/eib/addr_tables.cpp
        src/eib/addr_tablesBCU1.cpp
        src/eib/addr_tablesBCU2.cpp
        src/eib/addr_tablesSYSTEMB.cpp
        src/eib/apci.cpp
        src/eib/bcu_base.cpp
        src/eib/bcu_default.cpp
        src/eib/bcu1.cpp
        src/eib/bcu2.cpp
        src/eib/bus.cpp
        src/eib/bus_debug.cpp
        src/eib/callback_bcu.cpp
        src/eib/com_objects.cpp
        src/eib/com_objectsBCU1.cpp
        src/eib/com_objectsBCU2.cpp
        src/eib/com_objectsSYSTEMB.cpp
        src/eib/com_objects_debug.cpp
        src/eib/datapoint_types.cpp
        src/eib/eepromPageStore.cpp
        src/eib/knx_lpdu.cpp
        src/eib/hardware_descriptor.cpp
        src/eib/knx_tlayer4.cpp
        src/eib/mask0701.cpp
        src/eib/mask0705.cpp
        src/eib/memory.cpp
        src/eib/propertiesBCU2.cpp
        src/eib/propertiesMASK0701.cpp
        src/eib/propertiesSYSTEMB.cpp
        src/eib/property_types.cpp
        src/eib/serial_number.cpp
        src/eib/systemb.cpp
        src/eib/systemb/systemb_properties.cpp
        src/eib/systemb/systemb_property_object_list.cpp
        src/eib/systemb/systemb_property_object_list_extended.cpp
        src/eib/systemb/systemb_services.cpp
        src/eib/systemb/systemb_services_extended.cpp
        src/eib/systemb/systemb_services_extended_memory.cpp
        src/eib/systemb/systemb_services_broadcast.cpp
        src/eib/systemb/systemb_services_coupler.cpp
        src/eib/systemb/systemb_store.cpp
        src/eib/systemb/systemb_transport.cpp
        src/eib/userEeprom.cpp
        src/eib/userEepromBCU2.cpp
        src/eib/userEepromFlash.cpp
        src/eib/userEepromSpi.cpp
        src/eib/userEepromStore.cpp
        src/eib/userMemoryExtension.cpp
        src/eib/userRam.cpp
)

set(SBLIB_PERIPHERIE_SRC
        inc/sblib/i2c/bh1750.h
        inc/sblib/i2c/CCS811.h
        inc/sblib/i2c/ds2482.h
        inc/sblib/i2c/ds3231.h
        inc/sblib/i2c/iaq-core.h
        inc/sblib/i2c/sensirion_gas_index_algorithm.h
        inc/sblib/i2c/SGP4x.h
        inc/sblib/i2c/SHT1x.h
        inc/sblib/i2c/SHT2x.h
        inc/sblib/i2c/SHT4x.h
        inc/sblib/lcd/font.h
        inc/sblib/lcd/font_5x7.h
        inc/sblib/lcd/graphical.h
        inc/sblib/lcd/graphical_eadogs.h
        inc/sblib/lcd/graphical_sed1520.h
        inc/sblib/sensors/dht.h
        inc/sblib/sensors/ds18x20.h
        inc/sblib/sensors/units.h
        src/i2c/bh1750.cpp
        src/i2c/CCS811.cpp
        src/i2c/ds2482.cpp
        src/i2c/ds3231.cpp
        src/i2c/iaq-core.cpp
        src/i2c/sensirion_gas_index_algorithm.cpp
        src/i2c/SGP4x.cpp
        src/i2c/SHT1x.cpp
        src/i2c/SHT2x.cpp
        src/i2c/SHT4x.cpp
        src/lcd/font.cpp
        src/lcd/font_5x7.cpp
        src/lcd/graphical.cpp
        src/lcd/graphical_eadogs.cpp
        src/lcd/graphical_sed1520.cpp
        src/sensors/dht.cpp
        src/sensors/ds18x20.cpp
#        inc/sblib/i2c/tof/VL53L1_i2c.h
#        inc/sblib/i2c/tof/VL53L1X_api.h
#        inc/sblib/i2c/tof/VL53L1X_calibration.h
#        inc/sblib/i2c/tof/VL53L4CD_api.h
#        inc/sblib/i2c/tof/VL53L4CD_calibration.h
#        inc/sblib/i2c/tof/VL53L4CD_i2c.h
#        inc/sblib/i2c/tof/VL53Lx_i2c.h
#        src/i2c/tof/VL53L1_i2c.cpp
#        src/i2c/tof/VL53L1X_api.cpp
#        src/i2c/tof/VL53L1X_calibration.cpp
#        src/i2c/tof/VL53L4CD_api.cpp
#        src/i2c/tof/VL53L4CD_calibration.cpp
#        src/i2c/tof/VL53L4CD_i2c.cpp
#        src/i2c/tof/VL53Lx_i2c.cpp
)

set(SBLIB_SRC
        ${SBLIB_CORE_SRC}
        ${SBLIB_KNX_SRC}
        ${SBLIB_PERIPHERIE_SRC}
)

# LPC11xx (sblib_arm): the page store is offered on the RP2350 only, the LPC11xx keeps the user EEPROM in
# UserEepromFlash, and eepromPageStore.h stops the compilation with an #error. The host builds (x86, x64) keep the
# store, their tests check it with the region of the RP2350 on the emulated flash.
set(SBLIB_LPC11XX_EXCLUDED_SRC
        src/eib/eepromPageStore.cpp
        src/eib/userEepromStore.cpp
)

# RP2350 (SBLIB_MCU=RP2350): all sblib sources, with the platform specific LPC11xx files
# exchanged for the RP2350 files and the drivers that are not ported yet left out.
set(SBLIB_RP2350_PLATFORM_SRC
        inc/sblib/hardware/gpio_rp2350_pico2_testboard.h
        inc/sblib/platform_detect.h
        linker/rp2350/memmap_default.ld
        linker/rp2350_storage.ld
        src/rp2350/digital_pin.cpp
        src/rp2350/eepromStoreRegion.cpp
        src/rp2350/i2c_master.cpp
        src/rp2350/iap.cpp
        src/rp2350/platform.cpp
        src/rp2350/time.cpp
        src/rp2350/timer.cpp
        src/rp2350/timer_emulation.h
        src/rp2350/timer_pio_rx.cpp
        src/rp2350/timer_pio_tx.cpp
)
set(SBLIB_RP2350_EXCLUDED_SRC
        # LPC11xx platform, replaced by src/rp2350
        inc/sblib/hardware/gpio_lpc11xx.h
        src/lpc11xx/digital_pin.cpp
        src/lpc11xx/digital_pin_port.cpp
        src/lpc11xx/digital_pin_pulse.cpp
        src/lpc11xx/i2c_master.cpp
        src/lpc11xx/platform.cpp
        src/iap.cpp
        src/timer.cpp
        # Drivers not ported to the RP2350 yet (porting phase W2: ADC, SPI, serial)
        src/analog_pin.cpp
        src/lcd/graphical_eadogs.cpp
        src/serial.cpp
        src/serial0.cpp
        src/soft_uart.cpp
        src/spi.cpp
        # SPI memory chips of the 25xx family: the driver uses the SSP port of the LPC11xx, no RP2350 SPI driver yet
        src/spi_eeprom.cpp
        src/eib/userEepromSpi.cpp
        # User EEPROM in the flash: iapErasePage() in rp2350/iap.cpp erases the whole sector and programs the other
        # pages back with interrupts enabled in between. Left out, and userEepromFlash.h stops the compilation with
        # an #error, so an application choosing it fails to build.
        src/eib/userEepromFlash.cpp
)
set(SBLIB_RP2350_SRC ${SBLIB_SRC} ${SBLIB_RP2350_PLATFORM_SRC})
list(REMOVE_DUPLICATES SBLIB_RP2350_SRC)
list(REMOVE_ITEM SBLIB_RP2350_SRC ${SBLIB_RP2350_EXCLUDED_SRC})
