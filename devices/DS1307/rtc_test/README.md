# DS1307 RTC test sketch

A menu-driven serial test sketch for the [DS1307 breakout board](../README.md), running on an Arduino Uno under PlatformIO.

The sketch talks to the DS1307 registers directly over `Wire` rather than using an RTC library, because the control register (SQW/OUT) and the 56 bytes of battery-backed NVRAM are exactly the parts most libraries do not expose — and exactly the parts worth testing on a new module. Register names and bit positions follow the [DS1307 data sheet](../doc/DS1307.pdf) in this repo.

## Why a serial menu, not a test jig

The obvious way to test a module like this is to build test hardware: a socket, an LCD, a rotary encoder, a buzzer, some LEDs. That is its own project — board, parts, firmware, debugging, storage — and the result is still limited by a 16x2 display. In practice the jig never gets built, and testing stays ad-hoc: set the time, read it back, hope.

This sketch inverts that. The display, keyboard, and storage are borrowed from the computer already on the bench, so the test fixture is an Arduino Uno and a few wires, and the sophistication lives in firmware that is free to copy and versioned in git next to the board it tests. Adding a feature is a menu item, not a board spin.

It also means the test procedure is reproducible by anyone who builds the board: same sketch, same steps, same PASS/FAIL verdicts. Plug the module in, run the acceptance sequence below, set it up, then pull it and put it in its real circuit. No stand-alone test bench to build or keep.

## Wiring

![Wiring](wiring.svg)

| Uno | Module pin | Notes |
| --- | --- | --- |
| 5V | 6 VCC | **5 V only** (4.5–5.5 V). The DS1307 will not run at 3.3 V. |
| GND | 3 GND | |
| A4 | 4 SDA | 4.7 kΩ pull-up on module |
| A5 | 5 SCL | 4.7 kΩ pull-up on module |
| D2 | 1 SQW | Optional. Open-drain; the sketch enables D2's internal pull-up and mirrors the pin on the built-in LED. |
| Coin cell + | 2 VBAT | Optional 3 V cell for backup; cell − to GND. **Never 5 V on VBAT.** |

## Build, upload, monitor

```sh
pio run -t upload
pio device monitor
```

115200 baud. `platformio.ini` sets `monitor_raw = yes` so the ANSI clear-screen sequences reach the terminal (needed in the VS Code monitor). No library dependencies.

## The menu

```text
DS1307 RTC test menu  2026-12-16 Wed 15:30:45
  1  Time options
  2  SQW options
  3  NVRAM options
  4  Battery backup test (guided)
  r  Dump all registers
  ?  This menu
```

The header shows the current date/time once the clock is running. Bare Enter redraws the current menu; `?` clears and reprints it; a blank line cancels a prompt. The built-in LED mirrors the SQW pin: solid when the pin is low, blinking with the square wave.

- **Time options** — show time, set date and time (`YYYY-MM-DD HH:MM[:SS]`), set date, set time, watch (`w`, any key stops). If the clock is not set yet (CH=1), **Show time** goes straight to the set-date-and-time prompt instead of just reporting the halt, and shows the new time once set. Setting the time clears the CH halt bit and starts the oscillator; the weekday is computed from the date (1 = Sunday in the day register).
- **SQW options** — show the control register decoded, set SQW to `1`, `4096`, `8192`, `32768`, `off`, `out0`, or `out1`, and measure the actual frequency on D2 with a 2-second edge count (trust the 1 Hz and 4096 Hz readings most; polling an Uno pin cannot follow 32.768 kHz).
- **NVRAM options** — dump the 56 bytes as hex + ASCII, write text, run a pattern test (two complementary patterns, contents saved and restored), or clear to `0x00`. NVRAM is battery-backed: write something, pull VCC, reconnect, dump it again.
- **Battery backup test** — guided, see below.
- **Dump all registers** (`r`) — the eight clock/control registers decoded in a table, BCD values shown as decimal.

Note what is *not* here, because the chip does not have it: no alarm, no countdown timer, no CLKOUT divider beyond the four SQW frequencies, and no voltage-low flag. For alarm/timer work see the PCF8563 module's test sketch in this repo.

### Battery backup test (main menu, 4)

Proves the module keeps time on the coin cell with VCC removed. The sketch records the RTC time, prints a wiring checklist — keep GND and the battery; disconnect VCC (pin 6), SDA (A4), and SCL (A5) so there is no phantom power through the I2C pull-ups — and times your wait with `millis()`. Reconnect, press Enter, and it compares how far the RTC advanced against how long you actually waited, printing a PASS/FAIL verdict (within 2 s). A FAIL with CH set means the oscillator stopped: check the cell and VBAT wiring. `q` cancels.

## Acceptance test: a freshly built module in about 10 minutes

Work top to bottom. Each step says what you should see; if a step fails, stop there — later steps assume the earlier ones passed. You need the module, an Uno, five jumper wires, and a 3 V coin cell (or battery module) for the last steps.

1. **Power and I2C (2 min).** Wire as above, upload, open the monitor. Expect: chip found at `0x68` and the main menu. On a module that has never been powered, CH=1 (oscillator halted) and a nonsense time are correct behaviour, not a fault. *Fail here = wiring, soldering, or a 3.3 V supply (this chip needs 5 V).*
2. **Register dump (1 min).** Main menu `r`. Expect: seconds through year decoded, control register shown, NVRAM noted as 56 bytes.
3. **Clock runs (1 min).** Time options: set date and time, then `w` watch. Expect: time ticking once per second, menu header now showing the time. Any key stops watch.
4. **SQW output (2 min).** SQW options: set `1`. Expect: built-in LED blinking once per second. Measure (option 3) should report approx 1 Hz. Set `4096` and measure approx 4096 Hz if you want the crystal sanity-checked; then set `off`. *This proves pin 1, its pull-up path, and the oscillator.*
5. **NVRAM (1 min).** NVRAM options: pattern test. Expect: PASS, contents restored. Write a line of text and dump it back.
6. **Battery backup (2–3 min).** Connect the coin cell to VBAT. Main menu `4`, follow the checklist, wait a minute or two with VCC/SDA/SCL disconnected, reconnect, press Enter. Expect: **PASS** verdict. Then dump NVRAM again — your text from step 5 should still be there. *This proves the battery switch-over and the NVRAM retention together.*
7. **Optional, longer soak.** Set the time, unplug everything for an hour (a week proves it properly), reconnect, and check the time advanced by the elapsed interval.

A module that passes 1–6 is ready to go into its real circuit. Set the time one last time before you pull it, and it will arrive already correct.

## Troubleshooting

- **No chip at 0x68.** Check VCC is actually 5 V (not 3.3 V), GND, and SDA/SCL are not swapped (module pin 4 = SDA to A4, pin 5 = SCL to A5). The pull-ups are on the module; do not add a second pair to a different rail.
- **Time frozen / CH=1.** The oscillator is halted. Set the date and time; that clears CH. If it halts again after every power cycle, the crystal circuit or VBAT is at fault.
- **Writes seem to do nothing.** VCC may be sagging below the power-fail threshold (about 1.25 × VBAT), where the chip write-protects itself. Measure VCC at the module.
- **SQW never goes high.** It is open-drain and this module has no pull-up on pin 1. Wire it to D2 (internal pull-up enabled by the sketch) or add 10 kΩ to VCC.
- **Weekday wrong.** The day register is not derived from the date. Set the full date and time through the sketch and it computes the weekday for you.
- **Garbage in the terminal / no screen clearing.** Monitor must be 115200 baud with raw mode; `platformio.ini` already sets both for `pio device monitor`.
