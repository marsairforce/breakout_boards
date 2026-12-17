# A PCF8563 Realtime Clock Breakout Board

![built](./doc/20261103_001303.png)

![all three built modules, top and underside](./doc/20261103_001244.png)

I had first made a breakout board for the PCF85063.

- This is the newer part.

But then I discovered I have a bunch of PCF8563 RTC in stock.

- This is the older part.

So circling back to make a breakout board for this now too. I have the IC.
I might as well make use of them.

## Features

Data sheet: [PCF8563.pdf](doc/PCF8563.pdf) in this repo ([NXP original](https://www.nxp.com/docs/en/data-sheet/PCF8563.pdf)).

This is an I2C bus device. The module provides 4.7k pull up resistors.

> If there are several devices on the I2C bus, then we do not need pull up resistors on those devices, or the breadboard where we are playing with this.

I chose to add the pull up resistors because usually in my microcontroller designs all my things are on a SPI bus. The only thing on the I2C bus is the RTC. And I would need to add pull-up resistors for this somewhere, so I just put them on this module.

The 4.7k pull up resistors are in a corner on the top of the module so they can be quickly removed if this was ever desired.

The PCF8563 requires a single crystal oscillator. We do not need loading capacitors, but we can provide one to fine tune the oscillating frequency. We did this here.

There is an /INT output pin that is pulled down (active low) when the RTC fires an alarm. This can be used to trigger or wake up something else. This module places a 10K pull up resistor on this signal.

The PCF8563 does not have a separate pin for battery power. Thus we need to provide our own circuit to isolate the main circuit power from the battery power to prevent the battery from back-powering the circuit and from the circuit putting power into the battery. Oddly this was most of the effort of this breakout board.

My previous RTC design had the battery holder not on the module, requiring you to place your own battery. I kept that here again. I did create a separate [CR1220 breakout board](../CR1220/README.md) too. so the SMD battery holder bracket could be conveniently attached to a breadboard. See that breakout in its folder.

## Module

This is a 6 pin DIP-like module

![PCF8563 module pinout](./module-pinout.svg)

| Pin | Function | Notes                       |
|----:|----------|-----------------------------|
|   1 |      SDA | I2C bus data                |
|   2 |      SCL | I2C bus clock               |
|   3 |      GND | 0V digital ground           |
|   4 |     /INT | Active low interrupt output |
|   5 |   V_BATT | Battey input                |
|   6 |      Vdd | +V input; 3.3v to 5v        |

## Registers

The PCF8563 is an I2C device at 7-bit address `0x51` (write `0xA2`, read `0xA3`), with sixteen 8-bit registers and an auto-incrementing register address, so a burst read or write walks through consecutive registers. The time and alarm values are BCD (binary coded decimal), not plain binary: 37 minutes is stored as `0x37`, not 37 decimal. The `rtc_test` sketch's `r` command dumps all sixteen registers in this order, which is handy alongside this table.

| Address | Register | Bits | Description |
|--------:|----------|------|-------------|
| `0x00` | Control_status_1 | `TEST1`, `STOP`, `TESTC` | `STOP` (bit 5) freezes the divider chain and stops the clock; the first tick lands about 0.5 s after it is released, which is how you set the time accurately. `TEST1` (bit 7) is an external-clock test mode and `TESTC` (bit 3) enables the power-on-reset override; both must be 0 in normal use (`TESTC` is 1 after reset) |
| `0x01` | Control_status_2 | `TI_TP`, `AF`, `TF`, `AIE`, `TIE` | `AF` (bit 3) is the alarm flag and `TF` (bit 2) the timer flag; each stays set until software clears it by writing 0 (writing 1 leaves it unchanged). `AIE` (bit 1) and `TIE` (bit 0) gate whether `AF`/`TF` drive the `/INT` pin. `TI_TP` (bit 4) selects the timer interrupt shape: 1 makes `/INT` pulse at each countdown expiry (width depends on the timer source clock and count; 1/64 s for the 1 Hz and 1/60 Hz sources), 0 makes `/INT` follow `TF` |
| `0x02` | VL_seconds | `VL`, seconds 00–59 | Bit 7 is `VL`, the voltage-low flag: set at power-on and whenever VDD sagged too low for the clock contents to be trusted. Writing the seconds register clears it. The low 7 bits are BCD seconds |
| `0x03` | Minutes | minutes 00–59 | BCD minutes |
| `0x04` | Hours | hours 00–23 | BCD hours, 24-hour clock only; there is no AM/PM mode |
| `0x05` | Days | day 01–31 | BCD day of month. Leap years are handled by adding 29 February when the year counter is exactly divisible by 4, including year 00 |
| `0x06` | Weekdays | weekday 0–6 | 0 = Sunday through 6 = Saturday, although the assignment is really up to the user. It simply increments at midnight; the chip does not work it out from the date, so it must be set correctly along with the date |
| `0x07` | Century_months | `C`, month 01–12 | Bit 7 is the century flag `C`, toggled when the years register wraps 99 to 00; what century it means is up to the user (the test sketch takes `C = 0` as the 2000s). The low bits are the BCD month |
| `0x08` | Years | year 00–99 | BCD year within the century |
| `0x09` | Minute_alarm | `AE_M`, minute 00–59 | Alarm minute. `AE_M` (bit 7) is inverted: 0 means this field takes part in the alarm match, 1 means it is ignored. It defaults to 1 (disabled) |
| `0x0A` | Hour_alarm | `AE_H`, hour 00–23 | Alarm hour, with the same inverted `AE_H` enable bit |
| `0x0B` | Day_alarm | `AE_D`, day 01–31 | Alarm day of month, with the same inverted `AE_D` enable bit |
| `0x0C` | Weekday_alarm | `AE_W`, weekday 0–6 | Alarm weekday, with the same inverted `AE_W` enable bit |
| `0x0D` | CLKOUT_control | `FE`, `FD[1:0]` | `FE` (bit 7) enables the CLKOUT pin (chip pin 7, not brought out on this module). `FD` selects 32768 Hz (`00`), 1024 Hz (`01`), 32 Hz (`10`), or 1 Hz (`11`). It defaults to enabled at 32768 Hz at power-on. CLKOUT is open-drain, so it needs a pull-up resistor to measure |
| `0x0E` | Timer_control | `TE`, `TD[1:0]` | `TE` (bit 7) enables the countdown timer. `TD` selects its source clock: 4096 Hz (`00`), 64 Hz (`01`), 1 Hz (`10`), or 1/60 Hz (`11`). Leave `TD` at 1/60 Hz when the timer is unused, to save power |
| `0x0F` | Timer | countdown 0–255 | 8-bit binary (not BCD) countdown value. The countdown period is the value divided by the source clock frequency; `TF` is set at the end of each countdown and the timer reloads and repeats until disabled (a loaded value of 0 stops it). Read it twice and check for a consistent value, since it cannot be frozen during a read |

A few things that catch people out:

- The alarm fires when the time *increments into* the match, and only when every enabled alarm field matches at once. Setting an alarm for the current minute does not fire it immediately. Once fired, `AF` holds `/INT` low (if `AIE` is on) until software clears `AF`.
- Read or write the time registers `0x02`–`0x08` in a single burst access, as the data sheet requires. Separate accesses can straddle a rollover and give a torn date/time, and the counters are frozen during the access, so keep it well under a second.
- Bits marked unused in the data sheet should be written as 0 — and do not read back as 0. On real silicon they return undefined values that change between reads (observed on the bench: `CLKOUT_control` reading `0xC0`, then `0xD4`, then `0xA0` with nothing written in between; same for `Timer_control` and the top bits of `Control_status_2`). Always mask to the implemented bits. The trap: compare a raw register byte against a previous read to detect change and the undefined bits will report changes that never happened; read-modify-write without masking and you write the garbage back, against the data sheet's write-as-0 rule. (Yes, this amounts to an accidental random number generator — roughly a dozen undefined bits per read across the three registers. It is almost certainly internal divider/bus state leaking onto the unimplemented positions rather than true entropy, so the bits are likely correlated with the 32.768 kHz chain and with when you read: fine as a dice-roller seed stirrer, never for anything cryptographic.)
- Full details are in the [PCF8563 data sheet](doc/PCF8563.pdf) in this repo ([NXP original](https://www.nxp.com/docs/en/data-sheet/PCF8563.pdf)), section 8.

## Test sketch

There is a PlatformIO test sketch for an Arduino Uno in [`rtc_test/`](./rtc_test/README.md): a serial menu to show and set the time, show, set, enable and disable the alarm, clear the alarm flag, and configure CLKOUT, with a wiring diagram and a suggested test run. It replaces the earlier basic sketch that lived in `firmware/pcf8563_test`.

## Schematic

![schematic](./doc/20261031_204557.png)
