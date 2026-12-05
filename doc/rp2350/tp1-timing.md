# TP1 timing on the RP2350 test board

Measurements of the KNX TP1 timing of out8-bcu1 on the Pico 2 test board (bus by PIO, release build of
2026-11-01). They show the behaviour of this build, they are not a KNX certification result.

## Setup

Logic analyser Kingst LA1010 with sigrok-cli, 10 MHz sampling (0.1 us). CH0 observes TX (GPIO27, active HIGH),
CH1 the bus echo on RX (GPIO28, active LOW). Load: DeviceInfo and group telegrams 0/0/100 on/off from a KNX IP
gateway, three captures of 20 s.

## Results

Minimum / mean / maximum in us; limits of the sender from KNX 03_02_02 v01.03.03 with a bit time of 1/9600 s.

| Quantity | KNX 03_02_02 | Limits | Measured |
|---|---|---|---|
| Pulse of a 0 bit | 1.2.2.7, Figure 20, p. 16 | 34 to 36 | 35.0 / 35.01 / 35.1 (17,668 pulses) |
| Edge of bit n against the start bit | Figure 20, p. 16 | n bit times +- 2 | 0.0 / 0.11 / 0.2 from the 104 us raster |
| Start bit to start bit of characters (tcp) | 2.3.1, Figure 39, p. 34 | 1352.2 to 1359.2 | 1353.2 / 1353.29 / 1353.3 |
| End of the stop bit to our ACK (tas) | Figure 39, p. 34 | 1557.5 to 1582.5 | 1561.1 / 1561.6 (median) / 1563.1 (198 ACKs) |
| Line idle before our frames (tts), system priority | Figure 39, p. 34 | from 5158.3 (50 bit times - 50 us) | 5212.3 / 5351.9 / 5520.3 (93 frames) |
| Line idle before our frames (tts), low priority, not repeated | Figure 39, p. 34 | from 5470.8 (53 bit times - 50 us) | at least 5525.7 (141 frames) |

## Limits of the measurement

- The library sends on a raster of 104 us (`BIT_TIME`, `bus_const.h`), 0.17 us per bit shorter than 1/9600 s. The
  edge positions are measured against this raster; against 1/9600 s the parity bit lies up to 1.5 us earlier, so
  the largest deviation is 1.7 us. The ACK is measured from the stop bit end at start + 11 x 104 us, 1.8 us before
  the nominal one: against 1/9600 s tas is 1559.3 to 1561.3 us.
- tts is measured from the end of the stop bit of the previous frame on the bus (start + 11 x 104 us) to the start
  bit of the echo of our frame; against 1/9600 s it is 1.8 us shorter. Our frames in the load have system or low
  priority only (none normal or high); one repeated system frame after a NACK came 5328.9 us after the NACK. The low
  priority maximum is the idle bus between the load steps.
- Gaps in the buffer of the analyser cut frames; only complete frames of the three captures are counted. Arbitration,
  collisions and flash writes during reception are not part of this table.
