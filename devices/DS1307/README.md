# A breakout module for a DS1307 Real Time Clock

![v1 modules](doc/v1_modules.JPG)

## Why

Why would you build a module, that costs you more, than existing breakout modules you can readily buy, that do more things?  Well. to learn of course.
I also had some parts in stock from AliExpress. Felt kind of silly to go order some break out boards when I could just build me some.

I wanted a smaller footprint size than the modules that existed, working at the time to build a tiny clock for the kids. I ended up using the adafruit breakout because i had it already, but for next time I wanted to be smaller.  To do this I just didn't put the battery holder on the board, a pin to hook it up. So we have to provide our own battery. And I used components on both sides of the board.  I don't really like the not-surface mount crystal oscillator, but again just using up some stock I happened to have here.

Schematics done using Kicad.

This design originally lived in its own repository (`ds1307_breakout`, now archived/removed); it moved here because it is a breakout board like the rest of this repo, and so it can carry the same test firmware and documentation as the other device modules.

## Module pinout

![Module pinout](module-pinout.svg)

6-pin DIP-like format, 2.54 mm pitch, pin rows 15.24 mm apart, header pins underneath pointing down into a breadboard. Numbering follows DIP convention (pin 1 top-left in the drawing).

| Pin | Name | Notes |
| --- | --- | --- |
| 1 | SQW | Square-wave / OUT pin. Open-drain: needs a pull-up to VCC to go high. |
| 2 | VBAT | Backup battery input. 3 V coin cell, + to VBAT, − to GND. Battery is not on the module — see the [CR1220 coin cell breakout](../CR1220/README.md) in this repo. **Never connect 5 V to VBAT.** |
| 3 | GND | Ground |
| 4 | SDA | I2C data. 4.7 kΩ pull-up on module. |
| 5 | SCL | I2C clock. 4.7 kΩ pull-up on module. |
| 6 | VCC | **5 V only** (4.5–5.5 V). The DS1307 will not run at 3.3 V. |

On board: DS1307 (SOIC-8, underside), 32.768 kHz crystal (through-hole can, top side), 4.7 kΩ I2C pull-ups, 0.1 µF decoupling. There is no pull-up on SQW; add one externally (or use a microcontroller's internal pull-up) if you use pin 1.

## Schematic

The KiCad project for schematic and PCB layout is in this folder (`ds1307_breakout.sch`, `ds1307_breakout.kicad_pcb`).

![schematic](ds1307_schematic.png)

## Specs

* The DS1307 Real-Time Clock IC (I2C, 5 V) — [data sheet](doc/DS1307.pdf) in this repo ([Analog Devices original](https://www.analog.com/media/en/technical-documentation/data-sheets/DS1307.pdf))
* I2C address `0x68`, up to 100 kHz
* Clock/calendar: seconds through years, leap-year compensation, 12/24-hour mode
* Programmable square-wave output: 1 Hz, 4.096 kHz, 8.192 kHz, 32.768 kHz
* 56 bytes of battery-backed NVRAM
* Automatic power-fail detection and battery switch-over (on-chip; VBAT just needs the cell)
* No alarm and no countdown timer — for those, see the [PCF8563](../PCF8563/README.md) and PCF85063 modules in this repo

## Registers

All time/date registers are BCD. The chip auto-increments the register pointer on multi-byte accesses and wraps from `0x3F` to `0x00`.

| Addr | Register | Bits | Description |
| --- | --- | --- | --- |
| `0x00` | Seconds | CH, 10s, 1s | CH (bit 7) = clock halt: 1 stops the oscillator. Set at first power-on; clear it (by writing the seconds) to start the clock. |
| `0x01` | Minutes | 10s, 1s | 00–59 |
| `0x02` | Hours | 12/24, AM/PM, 10s, 1s | Bit 6 selects 12-hour (1) or 24-hour (0) mode; in 12-hour mode bit 5 is AM/PM. |
| `0x03` | Day | 1–7 | Day of week, user-defined numbering; the chip just increments it at midnight. The test sketch uses 1 = Sunday. |
| `0x04` | Date | 10s, 1s | Day of month, 01–31 |
| `0x05` | Month | 10s, 1s | 01–12 |
| `0x06` | Year | 10s, 1s | 00–99; leap year when divisible by 4 |
| `0x07` | Control | OUT, SQWE, RS1, RS0 | SQWE (bit 4) enables the square wave on pin 1; RS selects 1 Hz / 4.096 kHz / 8.192 kHz / 32.768 kHz. With SQWE = 0, OUT (bit 7) sets the pin level. |
| `0x08`–`0x3F` | NVRAM | 56 bytes | Battery-backed RAM; survives VCC loss as long as VBAT is present. |

Common traps:

- **5 V only.** VCC must be 4.5–5.5 V, and the I2C pull-ups on this module go to VCC, so the bus is a 5 V bus. Do not hang this module on a 3.3 V I2C bus.
- **CH bit.** A fresh or fully discharged chip powers up with CH = 1 and the oscillator stopped; the time reads back frozen. Writing the seconds register with bit 7 = 0 starts it. There is no voltage-low flag like the PCF8563's VL — CH plus a nonsense time is the tell.
- **SQW is open-drain.** Without a pull-up it only ever pulls down. The test sketch uses the Uno's internal pull-up on D2.
- **Power-fail threshold.** The chip switches to battery when VCC falls below about 1.25 × VBAT, and write-protects the registers below that. A sagging 5 V rail can therefore make writes silently fail before the clock stops.
- **Day register is free-running.** It is not derived from the date; if you set the date without setting the day, the weekday will be wrong forever after.

## Test sketch

[`rtc_test/`](rtc_test/README.md) is a menu-driven serial test sketch for an Arduino Uno (PlatformIO), in the same style as the PCF8563 module's: raw register I/O over `Wire`, no RTC library. It covers show/set/watch time, SQW control and frequency measurement, NVRAM dump/write/pattern test, a decoded register dump, and a guided battery-backup test with a PASS/FAIL verdict. Wire it up, run the acceptance sequence in its README, and the module is proven before it goes into a real circuit.

## Software

For application use, one of the existing DS1307 libraries for your platform should work (the Adafruit one for Arduino, for example). The test sketch deliberately uses none of them, so it can exercise the control register and NVRAM directly.
