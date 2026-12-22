# RP2350 port: host unit tests

Unit tests of the RP2350 sources of the sblib that run on the development host (Windows/MinGW
or Linux GCC), without a Pico. The library code of the RP2350 is compiled against a small simulation
of the Pico SDK functions it uses (`sim/pico_sim.*`: microsecond time, the alarm registers of
TIMER0, interrupt handlers in the vector table, NVIC priorities (a higher priority interrupts a
running handler) and pending state, GPIO edge interrupts, global interrupt lock, alarm interrupt
latency, busy waiting also in polling loops of the main context and in interrupt handlers, and
a KNX TP1 bus line with own echo and other senders).
Models of other bus devices react to our TX pin (`sim::onPinChange`) with hardware events
(`sim::atHardware`) that also run while the code under test busy waits.

```
cmake --workflow --preset host-test
```

The KNX bus runs on the PIO state machines and DMA channels of the timer emulation; the simulation
models them (`sim/pico_sim.h`), including fault injection for the TX state machine (halted, wrong
confirmation).

## Tests

Files and test programs (the test programs are a fixed list of the CI):

| File | Test program | Unit |
|---|---|---|
| `src/test_timer.cpp` | `rp2350_host_tests` | timer emulation `rp2350/timer.cpp` |
| `src/test_timer_pio.cpp` | `rp2350_host_tests` | KNX bus by PIO: `rp2350/timer_pio_tx.cpp`, `rp2350/timer_pio_rx.cpp`, the two PIO programs |
| `src/timer_test_support.h/.cpp` | `rp2350_host_tests` | helpers of the two timer tests |
| `src/pio_cycle_model.h` | `rp2350_host_tests` | cycle model of a PIO state machine for the program tests |
| `src/test_iap.cpp` | `rp2350_iap_tests` | `rp2350/iap.cpp` |
| `src/test_flash_sim.cpp` | `rp2350_iap_tests` | the flash simulation `sim/flash_sim.cpp` |
| `src/test_pin.cpp` | `rp2350_pin_tests` | `rp2350/digital_pin.cpp` |
| `src/test_i2c_master.cpp` | `rp2350_i2c_tests` | I2C master: `i2c_master.cpp` with `rp2350/i2c_master.cpp`, on the model `sim/i2c_sim.cpp` |
| `src/test_page_store.cpp` | `rp2350_store_tests` | `EepromPageStore` on `rp2350/iap.cpp` |
| `src/test_bus.cpp`, `src/test_bus_collision.cpp`, `src/test_bus_receive.cpp`, `src/test_bus_repetition.cpp`, `src/test_bus_lf.cpp` | `rp2350_bus_tests`, `_lf254`, `_lf56` | `eib/bus.cpp` on the timer emulation |
| `src/bus_test_support.h/.cpp` | `rp2350_bus_tests`, `_lf254`, `_lf56` | helpers of the bus tests, model `Peer` of a second device |
| `src/test_bus_sendresult.cpp` | `rp2350_bus_tests_sendresult15`, `_sendresult56` | `Bus::sendStatus()` and `Bus::idle()` (option `SBLIB_BUS_SEND_RESULT`): the bus tests above built with the option, plus these cases |
| `src/test_bus_keepsource.cpp` | `rp2350_bus_tests_keepsource15`, `_keepsource56`, `_keepsourceonly` | `Bus::sendTelegramKeepSource()` (option `SBLIB_BUS_SEND_KEEP_SOURCE`): the sender address of the frame stays, checksum, repetitions, result and counter as with `sendTelegram()`; the bus tests above built with the option |
| `src/test_bus_extraaddr.cpp` | `rp2350_bus_tests_extraaddr15`, `_extraaddr56` | Additional physical addresses of the bus (option `SBLIB_BUS_EXTRA_ADDRESSES`, 3 places): a frame to a set address is taken and acknowledged like one to the own address; the bus tests above built with the option |
| `src/test_bus_monitor.cpp` | `rp2350_bus_tests_monitor15`, `_monitor56`, `_monitoronly` | Bus monitor (option `SBLIB_BUS_MONITOR`, ring of 16): every frame with status and start time, acknowledges as entries, ring full, switching, normal receive path unchanged; the bus tests above built with the option (15 and 56 with 3 additional addresses) |
| `src/test_bus.h` | `rp2350_bus_tests`, `_lf254`, `_lf56` | test class `TestBus`, lifts `rx_error` |
| `ram-check/test-sblib-ram-check.cmake`, `ram-check/fixtures/` | `rp2350_ram_check_tests` (CMake script) | `cmake/rp2350/sblib_ram_check.cmake` on shortened `objdump -d` outputs |

The sources under test are linked as they are. The timer tests reach the state of the emulation through its
internal header `rp2350/timer_emulation.h`.

Limits: the tests show the behaviour of the code against the simulation and the cycle model, not against the chip.
The simulation (`sim/`) is a model of the Pico SDK functions the code uses, written for these tests; apart from the
flash simulation it is tested only where the library tests build on it (cases "pico_sim: ..."). Its limits (head of
`sim/pico_sim.h`):

- The PIO programs are not executed: the simulation recognises them by their words and reproduces their behaviour.
- The TX model takes a pair of edge times always in the next microsecond; the program on the chip does not check its
  TX FIFO in a microsecond with an edge, so an edge with the minimum lead has more reserve than on the chip.
- A lost synchronisation and a full TX FIFO only come from the fault injection (`sim::pioSmHalt()`,
  `sim::pioSmWrongConfirmation()`).
- `mov pins, ~pins` of the TX program inverts the output value of PIO0 here; on the chip it inverts the level read at
  the pad, which differs if the pad does not follow PIO0 (other function, input direction, a driven line).
- Interrupt latency only for the alarm interrupts, not for the DMA interrupt of the capture.
- Code takes no time, so the `StartBitProcessingTime` (`timer.h`) that `bus.cpp` adds for its processing at a start
  bit shifts its view of the following edges by this time (0 us with the value of the RP2350; `TimerLeadUs` in
  `src/bus_test_support.h`).
- The time has whole microseconds: a phase within a microsecond (e.g. of a state machine against TIMERAWL) is not
  simulated, so the last microsecond of `PioSyncLeadUs` can only be shown on the chip.
- A wait of the CPU (WFI) without wake interrupt ends after 10 ms with an exception, so `pause()` is not called during
  the 150 bit times after a BUSY.
- A polling loop without a time read and without WFI does not advance the time: after 100000 calls of `gpio_get()` or
  `interrupts()` at the same time without an interrupt the simulation throws, so such a loop fails instead of hanging.

The cycle model (`src/pio_cycle_model.h`) executes the PIO programs cycle by cycle without the 2 cycles of input
synchronisation of the chip. The timing on the device is shown by logic analyser measurements on the test board,
not by these tests.

`src/test_iap.cpp` (`rp2350_iap_tests`): the RP2350 IAP source with a 36 KiB XIP array,
whose final 32 KiB (sectors 1 ... 8) are storage; the storage ends with the array like in the product.
`IAP_EMULATION` redirects the platform flash base to that array;
linker symbols retain the production storage-boundary checks. The flash SDK model uses 4 KiB
sectors, 256 byte pages, erased bytes 0xFF and bitwise AND programming (only 1 to 0).
It rejects unaligned/out-of-range SDK operations and flash operations with IRQs enabled.
Tests cover storage boundaries, alignment/count/source rejection, multi-sector page RMW,
injected erase/program verify failures, IRQ preservation and UserEeprom's erase/1024-byte
program sequence. Identity stubs are deterministic. The model omits timing,
multicore access and real flash/XIP controller behaviour.

`src/test_flash_sim.cpp` (`rp2350_iap_tests`): the power failure and the failing calls of the flash simulation.
Power failure (`sim/flash_sim.*`): `sim::powerCutAfter(n, mode)` cuts the power in the n-th SDK call of
`flash_range_erase` or `flash_range_program` (counted together). Modes as `IAP_Emu_CutMode` of the LPC emulator:
`Drop` (no effect), `Half` (first half of the range erased or programmed), `Pattern` (range reads 0x5A).
Later calls have no effect until `sim::restart()`. `sim::failCalls(mask)` lets selected calls fail their
verification, `sim::badSector` makes every call on one sector fail (a permanently bad sector),
`sim::log` records every call (offset, count, effective), `sim::sectorErases()` counts erases per sector,
`sim::programOnDirty` counts programmed bytes that were not 0xFF.

`src/test_page_store.cpp` (`rp2350_store_tests`): `EepromPageStore` (`eib/eepromPageStore.cpp`) on the library code of
`rp2350/iap.cpp` and `rp2350/eepromStoreRegion.cpp`. The region is the last five sectors of the storage, the last one
is the sector of `UserEeprom` (`flashSectorAddress()`). Tests: region; migration of legacy images written like
`UserEeprom` (BCU2 4 x 1024, each copy as the valid one; MASK0701 and SYSTEMB 1 x 3072) with read, commit, restart and
read; power failure after every SDK call of the migration and of the commit (all three modes); retry paths of the
commit and of the migration with failing erase/program, alone and with a power failure; IRQ state; wear. Every test
checks the SDK calls: each erase is one sector and each program is one sector of the region, a program behind an
erase is that sector, so the read-erase-write path of `iapErasePage` is never reached (E = 4096), and no byte is
programmed that was not erased.

SDK calls (counted by the tests; sector erase typ. 45 ms, max. 400 ms according to the W25Q data sheet, an assumption
(the flash of the board is not checked), measured on the test board 37.9 to 39.4 ms; interrupts are disabled for the
whole call; program of a sector, 16 pages, typ. 0.4 ms per page according to the W25Q data sheet, an assumption, about
6.4 ms typ. and 48 ms max. at 3 ms per page):

| Step | Erase | Program | Blocked, typ. | Blocked, max. |
|---|---|---|---|---|
| commit (4 steps of `loop()`) | 2 | 2 | about 103 ms (45 / 6 / 45 / 6) | about 896 ms (400 / 48 / 400 / 48) |
| migration BCU2 (in `begin()`) | 0 | 2 | about 13 ms | about 96 ms |
| migration BCU2, free units not blank | 2 | 2 | about 103 ms | about 896 ms |
| migration MASK0701/SYSTEMB | 0 | 1 | about 6 ms | about 48 ms |
| migration MASK0701/SYSTEMB, free units not blank | 1 | 1 | about 51 ms | about 448 ms |

Each step of the commit is one `loop()`, so the longest blocked time at once is one erase. The migration runs inside
`begin()`.

`src/test_pin.cpp` (`rp2350_pin_tests`): the RP2350 digital pin source and public inline
IO functions. GPIO configuration records SDK function, direction, pulls, input buffer and
call counts. Tests cover peripheral functions, analog/bus keeper/unsupported modes, invalid
pins, the port masks of port 0 and port 1 (GPIO 32 to 47 of the QFN-80 packages RP2350B and RP2354B; the QFN-60
package RP2350A of the Pico 2 has GPIO 0 to 29 only, the simulation has 48 GPIOs) and interrupt
configuration/registration/dispatch, `pulseIn()` on a valid GPIO with a level over the simulated time (length within
1 us, a running pulse skipped, 0 without a complete pulse within the timeout). IRQ mode
mapping is checked as SDK event masks; the simulation's existing edge model is not extended
to a full pad/electrical or level-interrupt model.

`src/test_i2c_master.cpp` (`rp2350_i2c_tests`): the I2C master (`i2c_master.cpp` with the transport
`rp2350/i2c_master.cpp`) on the model `sim/i2c_sim.cpp`. The shared cases of both transports
(`test/common/i2c_master_cases.h`) check results, transfer attempts, recovery and STOP; the cases of this file check
what the shared cases do not see: pins, bit rate and pulls of `init()`, address and bytes of the messages, the START
after a NAK or a time limit in `writeRead()`, the old STOP_DET after a read, one deadline for both parts of
`writeRead()`, the pins after the recovery and SDA after its STOP. Limits: the model replaces
`i2c_write_blocking_until()` and `i2c_read_blocking_until()` of the SDK completely. The tests check how the transport
maps the results, resets the controller and frees the bus, not how it works together with the SDK code and the
controller. The behaviour with a slave that holds SDA (the STOP does not end, Timeout; master idle with SDA low,
BusError) is an assumption from the SDK code, not shown on the device and not described in RP2350 datasheet 12.2.


`src/test_timer.cpp` (`rp2350_host_tests`): emulation of the LPC11xx timers
(`sblib/src/rp2350/timer.cpp`) as the KNX bus (`src/eib/bus.cpp`) uses it: counter, match with
INTERRUPT/RESET/STOP, an alarm already passed when it is programmed, bus PWM (MAT0 pulse start,
MAT2 pulse end) also with interrupt latency and with long interrupt handlers (the state machine
switches the TX edges), capture CAP0 (every edge, no spike filter, edges before the capture is
switched on), interrupt enable and pending flags, begin()/end() (three timers at the same time, the fourth
finds no alarm), priorities, the calls that stop
with fatalError().
The expected values follow the LPC11xx (UM10398, CT16B), deliberate deviations of the emulation
are marked "deviation" in the test name.

`src/test_timer_pio.cpp` (`rp2350_host_tests`): the TX state machine (edge times, the lead of a
pulse start, also when written after a wait for room in the TX FIFO, no room in the TX FIFO, lost
synchronisation, start in its microsecond), the RX state
machine with DMA (capture time of an edge, edges before a RESET), and the TX and RX programs cycle
by cycle on `src/pio_cycle_model.h`.

Cases "pico_sim: ..." check the properties of the simulation the library tests build on: PIO0 drives the TX pin only
with the function PIO0 and the PIO output direction (`test_timer_pio.cpp`); three of the four alarms of TIMER0 are
free, the default alarm pool holds alarm 3, and `sim::alarmIrqCount()` counts only alarm interrupts
(`test_timer.cpp`); a WFI with interrupts masked returns for an enabled pending interrupt and ends with an exception
after 10 ms without one (`test_bus.cpp`).

The bus tests (`rp2350_bus_tests`; `_lf254` with all of them, `_lf56` without the three files with a second device)
run `src/eib/bus.cpp` on top of the timer emulation and the simulated bus line. Their helpers are in
`src/bus_test_support.h/.cpp`: start of the bus, decoding of the TX pin, sending of another device, and `Peer`, a
second device on the bus that decodes our frames, acknowledges them with ACK, NACK, BUSY or nothing, starts its own
frame together with ours, or sends a series of telegrams with repetitions like a download. The expectations cite
KNX 03_02_02 (TP1) and 03_05_01; values the library sets itself are named as such.

`src/test_bus.cpp`: sending (bytes, parity, checksum, 104 us bit raster, 35 us pulses, 1353 us per character),
acknowledged sending with own echo after 0/2/5 us, 3 repetitions without acknowledge, receiving with acknowledge 15
bit times after the stop bit, address filter (own address, group address table, others), wrong checksum (NAK,
03_02_02 2.4.2), alarm interrupt latency, a slow timer interrupt handler (bus.cpp from flash, up to
40 us per call), a reflection right after our start bit; `pause()` in every phase of receiving and sending, with
interrupts masked until a timer interrupt wakes it.

`src/test_bus_collision.cpp`: the peer wins in the control field, in the source address or in the last data byte;
we stop at the collided bit, receive and acknowledge the peer's telegram and repeat ours with the repeat flag
unchanged after 50 bit times; a peer more than 30 us earlier is no collision (we defer); after 1 + 3 attempts the
library gives the telegram up; our ACK against the NACK of another receiver; our start bit synced to a foreign edge
1..20 us before it ends 35 us after that edge; no NAK after a lost arbitration. Own telegram series like
`example-txstresstest` with foreign traffic: every telegram of the series is sent completely in order.

`src/test_bus_receive.cpp`: bit edges inside and outside the window of Figure 22 (no mark of a late edge at +31 us,
the mark at +34 us), longer pauses between characters, spikes on the idle bus and inside a telegram (3 us ignored,
4 us a 0 bit);
afterwards a clean telegram must be received (no stuck state). Acknowledge depending on the addressing: transport
layer off, address table of length 0 and 1, a table with a count of 2 octets. Faulty frames (03_02_02 2.4.2,
2.5.3): check octet, parity or stop bit error addressed to us -> NAK, not taken; foreign address, 7 and 24
characters, control field 0xB1 -> none; locks and time (15 bit times) as for the ACK.

`src/test_bus_repetition.cpp`: BUSY and NACK acknowledge with repetition after 150 or 50 bit times and the repeat
flag cleared, 3 repetitions each, separate counters; a download-like load (50 MemoryWrite telegrams at the shortest
spacing, a slow application, lost acknowledges), with an interrupt of the application at the default priority;
`pause()`/`resume()` while the peer sends, flash writes (pauses) of 2..50 ms during a download and the limit of about
85 ms (3 repetitions of the sender).

`src/test_bus_lf.cpp`: L_Data_Extended frames (Long Frames). A length field that does not match the received
characters (above, below, 255) is not checked: ACK, passed with the received length (KNX 03_02_02 2.4.2, example 1).

Timer behaviour of the LPC11xx that the bus depends on, and the cases that check it:

| Behaviour | Test cases |
|---|---|
| A RESET cycle lasts MR + 1 microseconds, a TX pulse 35 us | "RP2350 timer: RESET cycle has MR + 1 microseconds", "RP2350 timer: bus PWM pulse lasts MR2 + 1 - MR0 (35 us)" |
| A match without RESET fires once per counter cycle | "RP2350 timer: match without RESET fires once per counter cycle (TC == MR)" |
| Every falling edge is captured, also edges closer than 8 us and an edge one RESET cycle later at a close timer value; a peer that wins in the control field is received and acknowledged | "RP2350 timer: edges closer than 8 us are captured (no spike filter)", "RP2350 timer: an edge one RESET cycle later at a close timer value is captured", "bus collision: the peer wins in the control field, we receive, acknowledge and repeat" |
| A spike shortly before a 0 bit does not hide the 0 bit | "bus spikes: a spike shortly before a 0 bit must not hide the 0 bit" |
| Long interrupt handlers do not change the width of a TX pulse | "RP2350 timer: bus PWM - a long capture interrupt does not delay the pulse end", "RP2350 timer: bus PWM - a long alarm interrupt handler does not delay the pulse end", "bus: a slow timer interrupt handler (bus.cpp from flash) keeps the frame and the pulse width" |

Accepted behaviour (deliberately tolerated, the test case checks it as it is):

| Test case | Behaviour |
|---|---|
| bus jitter: a bit edge later than the KNX window is accepted and marked as a timing error | The window of KNX 03_02_02 Figure 22 is n bit times -7/+33 us; bus.cpp marks a later edge with RX_TIMING_ERROR_SPIKE and still takes and acknowledges the telegram (edges up to +66 us belong to their bit). The LPC11xx build behaves the same. The test reads the protected `rx_error` through the test class `TestBus` (`src/test_bus.h`), before bus.cpp clears it when taking the telegram. |
