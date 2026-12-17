# PCF8563 RTC test sketch

A menu-driven serial test sketch for the [PCF8563 breakout board](../README.md), running on an Arduino Uno under PlatformIO.

This replaces the earlier `firmware/pcf8563_test` sketch, which was a basic "are you alive" ping that set and read the time. It has moved here so the test firmware lives with the device it tests, and it has grown into a small terminal interface for exercising the whole chip: time, alarm, `/INT`, and CLKOUT.

The sketch talks to the PCF8563 registers directly over `Wire` rather than using an RTC library, because the alarm registers, the AF/AIE bits, and CLKOUT are exactly the parts most libraries do not expose — and exactly the parts worth testing on a new module. Register names and bit positions follow the [PCF8563 data sheet](../doc/PCF8563.pdf) in this repo.

## Why a serial menu, not a test jig

The obvious way to test a module like this is to build test hardware: a socket, an LCD, a rotary encoder, a buzzer, some LEDs. That is its own project — board, parts, firmware, debugging, storage — and the result is still limited by a 16x2 display. In practice the jig never gets built, and testing stays ad-hoc: set the time, read it back, hope.

This sketch inverts that. The display, keyboard, and storage are borrowed from the computer already on the bench, so the test fixture is an Arduino Uno and a few wires, and the sophistication lives in firmware that is free to copy and versioned in git next to the board it tests. Adding a feature is a menu item, not a board spin — which is how this grew a decoded register dump, drift calibration, and a guided battery test instead of stopping at "are you alive".

It also means the test procedure is reproducible by anyone who builds the board: same sketch, same steps, same PASS/FAIL verdicts. Plug the module in, run the acceptance sequence below, set it up, then pull it and put it in its real circuit. No stand-alone test bench to build or keep.

## Wiring

![Wiring diagram](wiring.svg)

For the module itself — top view, pin 1 marker, and board dimensions — see the [module pinout diagram](../module-pinout.svg).

```text
Arduino Uno            PCF8563 module
-----------            --------------
5V  ------------------ 6  VDD
GND ------------------ 3  GND
A4  ------------------ 1  SDA    (I2C data)
A5  ------------------ 2  SCL    (I2C clock)
D2  ------------------ 4  /INT   (alarm interrupt, active low)
                       5  V_BATT - - optional 3 V coin cell +
                                     (coin cell - to GND)
```

| Arduino Uno | Module pin | Function | Notes |
|------------:|-----------:|----------|-------|
| 5V | 6 | VDD | Module runs from the Uno's 5 V rail for this test |
| GND | 3 | GND | 0 V digital ground |
| A4 | 1 | SDA | I2C data. The 4.7k pull-up is on the module |
| A5 | 2 | SCL | I2C clock. The 4.7k pull-up is on the module |
| D2 | 4 | /INT | Active-low, open-drain. The 10k pull-up is on the module |
| — | 5 | V_BATT | Optional battery input, see below |

Notes:

- No external pull-up resistors are needed. The module already has 4.7k on SDA and SCL and 10k on `/INT`.
- `/INT` to D2 is optional if you only want to read and set the time, but wire it up to test the alarm: the sketch polls D2 and announces when `/INT` is asserted.
- V_BATT is optional for a bench test; leave pin 5 unconnected if you have no battery fitted. To test battery backup, connect a 3 V coin cell (for example via the CR1220 breakout) with + to pin 5 and − to GND. **Never connect 5 V to V_BATT.**
- CLKOUT (chip pin 7) is not brought out to a module pin. The menu can still enable and configure it, which is useful if you probe the chip pin directly to calibrate the oscillator — see [CLKOUT and calibration](#clkout-and-calibration).
- Double-check the module pin 1 orientation against the silkscreen before powering up. Pin 6 is VDD and pin 5 is V_BATT; swapping power onto the wrong pin is the easiest way to have a bad day.

## Build, upload, monitor

From this folder:

```sh
pio run              # build
pio run -t upload    # upload to the Uno
pio device monitor   # serial menu, 115200 baud
```

Or open this folder in VS Code with the PlatformIO extension and use its build / upload / monitor buttons. `platformio.ini` sets `monitor_speed = 115200`, `monitor_echo = yes` (what you type is echoed back in the terminal) and `monitor_raw = yes`: without raw mode the monitor filters the output and the ANSI clear-screen sequences used by watch mode, calibrate mode and `?` never reach the VS Code terminal. Running `pio device monitor --raw` by hand is the equivalent if you use your own configuration. If you use a different serial terminal, set it to 115200 baud and turn local echo on.

## The menu

On startup the sketch probes the chip at I2C address `0x51`, prints the current time, alarm setting, and CLKOUT setting, then shows the menu. It deliberately does **not** set the time automatically: silently overwriting the clock on every reset would hide the battery-backup and voltage-low behaviour this sketch exists to observe.

```text
PCF8563 RTC test menu  2026-12-16 Wed 13:05:30  A
  1  Time options
  2  Alarm options
  3  Timer options
  4  Calibrate options
  5  Battery alarm test (guided)
  r  Dump all registers
  ?  This menu
>
```

Once the time has been set (VL clear), the current date and time are shown on the menu title line, on the main menu and every submenu, followed by an `A` when an alarm is armed (at least one alarm field enabled and AIE on, so a match will drive `/INT`). Each submenu is numbered the same way, with `b` for back and `?` to redraw:

- **Time options** — show time; set the date and time; set the date only; set the time only; watch time (`w`)
- **Alarm options** — show, set, enable, disable, clear AF
- **Timer options** — set timer (`t`), show timer (`u`), stop timer (`x`), 1 Hz pulse (`p`)
- **Calibrate options** — calibrate drift (`c`), 1 Hz pulse (`p`), set/show CLKOUT
- **Battery alarm test** — guided test that the alarm asserts /INT while the RTC runs on its backup battery with VDD removed

Type a command and press Enter. A bare Enter at any menu clears the terminal and redraws that menu (refreshing the time in the header). Commands that need a value prompt for it on the next line; a blank line there cancels. Watch mode (`w`) clears the terminal and redraws each second, and pressing any key to stop it (or to stop calibrate mode) clears the terminal and shows the submenu again; `?` does the same from the menu; both use ANSI escape codes, which is why `platformio.ini` sets `monitor_raw = yes` — without raw mode the sequences are filtered out before they reach the terminal. A terminal without ANSI support will show the escape codes as odd characters instead. The Uno's built-in LED (D13) mirrors `/INT`: an interrupt on D2 catches assertions, so the LED is solid while `/INT` is held low (alarm or one-shot timer) and flashes once a second with the 1 Hz calibration pulse, each flash stretched to about 120 ms so the 15.6 ms pulse is visible. While the sketch sits at the menu it also watches `/INT`, so an alarm firing is announced as it happens:

```text
*** /INT asserted (LOW) -- alarm fired. Alarm options clears AF and releases the pin. ***
```

### Time options

**Show time** prints one line, for example `2026-12-16 Wed 10:37:00`. If the voltage-low flag is set it says so: `[VL=1: time not guaranteed, please set it]`. VL is set at power-on and whenever VDD has sagged too low for the clock contents to be trusted, so VL=1 after a battery-backup test means the backup did not hold.

If the clock is not set yet (VL=1), **Show time** goes straight to the set-date-and-time prompt instead of just reporting VL, and shows the new time once set. **Set the date and time** prompts for `YYYY-MM-DD HH:MM[:SS]` (years 2000–2099; the weekday is worked out from the date). The sketch sets the STOP bit, writes seconds through years in one I2C burst as the data sheet requires, then releases STOP. Writing the seconds register also clears VL. One quirk to know: the first 1 Hz tick lands about 0.5 s after STOP is released, so the clock starts roughly half a second behind the value you typed. Type a time about half a second ahead if that matters.

**Set the date** (`YYYY-MM-DD`) and **set the time** (`HH:MM:SS`) change one half and keep the other; if VL was set, the sketch warns that the half you did not set was not guaranteed. **Watch time** (`w`) prints the time once a second until you press a key — the quickest "is it actually ticking" check.

### Alarm options

**Set alarm** sets the alarm. Examples:

```text
07:30        every day at 07:30
07:30 15     on the 15th of the month at 07:30
07:30 * 1    on Mondays at 07:30   (weekday 0=Sun .. 6=Sat)
07:30 15 1   only when the 15th is also a Monday
off          disable every alarm field and the interrupt
```

Setting an alarm also enables it (clears AF, sets AIE) so it will drive `/INT`. Two pieces of PCF8563 behaviour are worth internalising, because they cause most "the alarm doesn't work" confusion:

- **The alarm fires when the time increments into the match.** Setting an alarm for the current minute will not fire immediately; it fires at the start of that minute tomorrow (or the next matching day). For a quick test, set the alarm one or two minutes ahead of the current time.
- **AF stays set until software clears it.** When the alarm matches, the AF flag is set and, if AIE is on, `/INT` is held low indefinitely. It does not release itself after a minute. **Clear alarm flag AF** clears it and releases the pin.

The enable bits are also inverted in the hardware, which the sketch hides but **show alarm** and the register dump will show you: in each alarm register, `AE_x = 0` means that field takes part in the match and `AE_x = 1` means it is ignored. All enabled fields must match at once.

**Enable alarm** and **disable alarm** enable and disable the alarm interrupt without losing the setting:

| Command | What it does |
|---------|--------------|
| Set alarm | Writes the alarm registers, clears AF, sets AIE=1 |
| Enable | Clears AF, sets AIE=1. The stored alarm setting is used |
| Disable | Sets AIE=0 and clears AF, releasing `/INT`. The alarm setting is kept, so **enable alarm** re-enables the same alarm |
| Clear AF | Clears AF only, leaving AIE as it is |
| Set alarm with `off` | Disables every alarm field (all AE_x=1), AIE=0, AF cleared |

Note that with AIE=0 the AF flag is still set internally on a match; it just does not reach the `/INT` pin. **Show alarm** shows AF, AIE, and the actual `/INT` pin level separately so you can see which layer is doing what.

### CLKOUT (Calibrate options)

**Set CLKOUT** (in Calibrate options) sets the CLKOUT output: `off`, `32768`, `1024`, `32`, or `1` (Hz). **Show CLKOUT** shows the current setting. At power-on CLKOUT defaults to enabled at 32.768 kHz.

On this module CLKOUT is not wired to a header pin, so this is for probing chip pin 7 directly — for example with a scope or frequency counter while adjusting the trimmer capacitor C2 on OSCI. Two things to remember:

- **CLKOUT is open-drain.** It can only pull down, so add a pull-up resistor (10k to VDD is fine) between chip pin 7 and VDD or you will measure nothing useful.
- Probe CLKOUT, not OSCI. Touching a probe to the crystal pins loads the oscillator and shifts the very frequency you are trying to measure. CLKOUT is the buffered divider output the data sheet intends for calibration.

At 32768 Hz the maths is friendly: a measured error of +0.33 Hz is about +10 ppm, which is roughly +0.86 seconds per day fast. In general, `ppm = (measured - 32768) / 32768 * 1e6` and `seconds per day = ppm * 0.0864`. Turn C2 a little, re-measure, and iterate; small movements make a difference.

When you are done, **set CLKOUT** with `off` inhibits CLKOUT. Leaving a 32.768 kHz open-drain output toggling on an unconnected pin costs a little current and adds a little noise for no benefit, so off is the sensible resting state for a module in a project. (One related quirk: the STOP bit stops the 1024/32/1 Hz CLKOUT rates but not 32.768 kHz. The sketch only sets STOP briefly while setting the time, so this should not bite in normal use.)

### Calibrate by drift measurement

**Calibrate drift** (Calibrate options) measures the RTC's drift over I2C against the microcontroller's `millis()`. It syncs to the next seconds-register tick, then counts RTC second ticks against elapsed `millis()`, redrawing a status display each tick: elapsed time, tick count, drift in ppm, the equivalent crystal offset in Hz at 32.768 kHz, rate error in seconds per day, and the measurement resolution at the current run length. Any key stops it and prints a summary.

The maths: `drift_ppm = (rtc_ms - real_ms) / real_ms * 1e6`, positive meaning the RTC runs fast. One second of drift over 1000 seconds (16.7 minutes) is 1000 ppm, about 32.8 Hz at the crystal. Tick detection is good to a few milliseconds, so resolution improves with run length — roughly 50 ppm after 100 s, near 1 ppm after 1000 s, finer over an hour. If the RTC runs fast, increase the trimmer capacitance (C2) to slow it; if slow, decrease it. Adjust a little, then run `c` again.

**The reference is the limit, not the method.** `millis()` on an Arduino Uno or Nano runs from a ceramic resonator accurate to about ±0.5% (±5000 ppm, up to ~7 minutes a day). Calibrating against that dials the RTC to match the resonator, not true time — the display will happily converge to 0.0 ppm of the wrong answer. The same measurement against an ESP32's crystal (±10 ppm class) or an NTP-synced clock is what lets C2 be set to within a few ppm. On the Uno, drift calibration is still useful for seeing relative changes as you turn the trimmer, and for checking the RTC ticks at a sane rate, but treat the absolute ppm number as "relative to this Uno".

### Trimming C2 with an oscilloscope

The **1 Hz pulse** item (Timer or Calibrate options) gives a 1 Hz, 15.6 ms low pulse on /INT (module pin 4) for trimming the oscillator capacitor C2 with a scope. Never probe OSCI/OSCO to do this: a scope probe's capacitance (10–25 pF) is comparable to the whole crystal load capacitance, so touching the crystal pins shifts the frequency you are trying to measure — you would trim C2 to compensate for your probe, and the calibration would walk away when you removed it.

Setup:

1. Let the scope warm up. On a Tektronix MSO2024B, run Signal Path Compensation (Utility menu) and check probe compensation on the calibrator output.
2. Probe module pin 4 (/INT) with a 10x probe; ground to module pin 3 or Uno GND.
3. Edge trigger, falling edge, level about half supply (about 2.5 V at 5 V).
4. Read the trigger-frequency readout and/or an automated **Period** measurement. The MSO2024B's trigger frequency counter is 6-digit, but its timebase accuracy is specified at ±25 ppm, so that — not display resolution — is the absolute limit (about ±2.2 s/day). Other scopes differ; check the timebase specification, since it becomes your calibration ceiling.

At 1 Hz the arithmetic is direct: **1 microsecond of period error = 1 ppm**.

| Period reading | RTC rate | Error |
|---:|---|---:|
| 0.999900 s | 100 ppm fast | +8.64 s/day |
| 0.999950 s | 50 ppm fast | +4.32 s/day |
| 0.999975 s | 25 ppm fast | +2.16 s/day |
| 1.000000 s | on frequency (within scope timebase) | 0 |
| 1.000025 s | 25 ppm slow | -2.16 s/day |
| 1.000050 s | 50 ppm slow | -4.32 s/day |
| 1.000100 s | 100 ppm slow | -8.64 s/day |

- Period **short** (RTC fast): increase C2 trimmer capacitance.
- Period **long** (RTC slow): decrease C2 trimmer capacitance.
- Use a plastic trim tool if you have one, make small movements, then take your hand and tool away and let several pulses pass before reading — hand and tool capacitance near OSCI is part of the circuit while they are there.
- Do not chase the last few ppm against the scope: below its timebase accuracy (about ±25 ppm for the MSO2024B) you are trimming to the scope, not to true time. Few-ppm absolute setting still wants the drift method above against an ESP32 crystal or NTP reference.

Cross-check with CLKOUT: **set CLKOUT** → `32768`, a 10k pull-up from chip pin 7 to VDD, probe pin 7 (never OSCI/OSCO). Target 32768 Hz; 0.33 Hz is about 10 ppm and 0.82 Hz is about 25 ppm. CLKOUT updates instantly while turning C2, which makes it nicer for coarse adjustment; the 1 Hz /INT pulse needs no pull-up and is nicer for the final reading. **Set CLKOUT** → `off` when done.

### Countdown timer (Timer options)

The PCF8563 has an 8-bit countdown timer (registers `0x0E`/`0x0F`) clocked from 4096 Hz, 64 Hz, 1 Hz, or 1/60 Hz. At the end of every countdown it sets TF and reloads, so repeating is native to the chip. **Set timer** sets it, **show timer** shows its state (enabled, source clock, count remaining, TF/TIE, /INT mode and pin level), and **stop timer** stops it and releases /INT (`off` at the timer prompt does the same).

At the timer prompt you can enter:

- A duration with an optional mode: `500ms`, `0.5`, `90`, `1.5m`, `2h`, each optionally followed by `repeat` (the default) or `once`. Bare numbers are seconds. The sketch picks the finest source clock whose 8-bit count can hold the duration and reports the actual period it programmed, which may differ slightly from what you typed (for example `90` becomes source 1 Hz, count 90; `1.5m` the same; `2h` becomes source 1/60 Hz, count 120). The longest possible period is 255 minutes (4.25 h) and the shortest is one 4096 Hz tick, about 0.24 ms.
- `raw <td> <n> [repeat|once]` to program the registers directly: `td` 0–3 selects 4096 Hz, 64 Hz, 1 Hz, 1/60 Hz, and `n` is the 1–255 countdown value. Period is `n` divided by the source frequency.
- `1hz` for the calibration pulse (same as the **1 Hz pulse** item, below).
- `off` to stop the timer and release /INT.

In **repeat** mode the sketch sets TI_TP=1, so /INT pulses low at each expiry (pulse width depends on the source clock: 1/64 s for the 1 Hz and 1/60 Hz sources, 1/64 s or 1/128 s at 64 Hz, about 0.12–0.24 ms at 4096 Hz). Expiries of a second or longer are also announced in the terminal. In **once** mode TI_TP=0, so /INT follows TF; when the timer expires the sketch disables the countdown (stopping the reload) but leaves /INT held low until you turn the timer off — handy for catching the event on a scope or LED. Note the first countdown can be up to one source-clock tick short, since the source divider is free-running and not synchronised to when you enable the timer; steady-state repeat periods are exact.

The **1 Hz pulse** item toggles the **1 Hz calibration pulse**: the timer at source 1 Hz, count 1, repeating, giving a 15.6 ms low pulse on /INT (module pin 4, already pulled up on board) every second. Clip the scope onto pin 4 and measure the period to trim C2 — no probing the crystal pins (which loads the oscillator and shifts the frequency you are trying to measure) and no external pull-up needed, unlike CLKOUT. The measurement is then limited by the scope's timebase accuracy, not the module.

### Register dump

Menu `r` (main menu) dumps all 16 registers (`0x00`–`0x0F`) as a table: register address, description, value, and the value decoded into plain terms. The value is formatted by what the register stores: BCD registers (seconds through years, alarm minute/hour/day) and plain-decimal ones (weekday, timer count) show decimal digits with no prefix, while bit-field registers (control, CLKOUT, timer control) show hex — so `41` seconds and `0x20` timer count cannot be confused (BCD fields as decimal, flag bits named, alarm fields marked enabled/ignored, CLKOUT and timer source clocks spelled out):

```text
Register  Description           Value  Decoded
--------  -----------           -----  -------
0x00      Control_status_1       0x00  STOP=0 (running), TESTC=0
0x01      Control_status_2       0x02  TI_TP=0 (follow TF), AF=clear, TF=clear, AIE=1, TIE=0
0x02      VL_seconds (BCD)         30  30 s, VL=0
...
0x09      Minute_alarm (BCD)       30  30 (enabled, AE=0)
0x0D      CLKOUT_control         0x83  enabled at 1 Hz
```

This is the fastest way to confirm what the menu commands actually wrote, and to spot a chip that is answering I2C but holding nonsense — for example after a power-on with no battery, when the time registers are undefined and VL=1.

## Acceptance test: a freshly built module in about 10 minutes

Work top to bottom. Each step says what you should see; if a step fails, stop there — later steps assume the earlier ones passed. You need the module, an Uno, five jumper wires, and a 3 V coin cell (or battery module) for the last step. A scope is optional.

1. **Power and I2C (2 min).** Wire as above (5V, GND, A4, A5, D2), upload, open the monitor. Expect: chip found at `0x51` and the main menu. On a module that has never been powered, VL=1 and a nonsense time are correct behaviour, not a fault. *Fail here = wiring, soldering, or I2C pull-ups.*
2. **Register dump (1 min).** Main menu `r`. Expect: all 16 registers decoded, CLKOUT enabled at 32.768 kHz (its power-on state). The raw hex of the bit-field registers may change between dumps — unused bits read back undefined on this chip; the Decoded column is what matters.
3. **Clock runs (1 min).** Time options: set date and time, then `w` watch. Expect: time ticking once per second, menu header now showing the time, VL clear. Any key stops watch.
4. **Alarm and /INT (2 min).** Alarm options: set an alarm two minutes ahead (the header gains an `A`). Expect: at the alarm minute, the sketch announces `/INT` asserted, the Uno built-in LED lights solid, and show alarm reports AF SET and `/INT` LOW. Clear AF; LED goes out. *This proves the alarm match, the /INT pin, and its pull-up.*
5. **Timer pulse (1 min).** Timer options `4` (1 Hz pulse). Expect: built-in LED blinking once per second. Toggle it off with `4` again. *This proves the countdown timer and gives you a scope-friendly 1 Hz on module pin 4.* If you have a scope, this is also where you would trim C2 (see "Trimming C2 with an oscilloscope").
6. **Battery backup and switch-over (2-3 min).** Connect the coin cell to V_BATT (pin 5, + to V_BATT, - to GND; never 5 V on V_BATT). Main menu `5`, enter `2` minutes, and follow the checklist: keep GND, /INT->D2, and battery; disconnect VDD (pin 6), SDA, and SCL. Expect: countdown in the terminal, LED solid when the alarm asserts on battery power, then reconnect as prompted and press Enter for a **PASS** verdict (AF latched, VL stayed clear). *This proves the battery switch-over circuitry, not just the chip.*
7. **Optional, longer soak.** Set the time, unplug everything for an hour (a week proves it properly), reconnect, and check the time advanced by the elapsed interval with VL still 0.

A module that passes 1-6 is ready to go into its real circuit. Set the time one last time before you pull it, and it will arrive already correct.

### Battery alarm test (main menu, 5)

Proves the RTC, running on its backup battery with VDD removed, still asserts /INT when the alarm matches. The sketch sets an alarm 1–10 minutes out (your choice), prints a wiring checklist — keep GND, /INT->D2 and the battery; disconnect VDD (module pin 6), SDA (A4) and SCL (A5) so there is no phantom power through the I2C pull-ups — then watches /INT with a countdown. D2's internal pull-up to the Uno's 5 V is what /INT pulls against: a separate supply from the coin cell, so the pull-up current never touches the battery. When /INT asserts (built-in LED solid), reconnect VDD/SDA/SCL and press Enter; the sketch verifies AF latched and VL stayed clear, clears AF, and prints a PASS/FAIL verdict. `q` cancels.

## Troubleshooting

- **"I2C error: no answer from PCF8563 at 0x51"** — check SDA/SCL are not swapped (module pin 1 is SDA to A4, pin 2 is SCL to A5), GND is common, and VDD (pin 6) actually has 5 V. The menu stays available so you can fix the wiring and retry without resetting.
- **Time is nonsense and VL=1 every power-up** — the module has no battery backup holding it up, or the battery is flat or not reaching V_BATT. Set the date and time in Time options; if VL returns after removing VDD, the backup path is the problem, not the sketch.
- **Alarm never fires** — check show alarm in Alarm options: at least one field must be enabled, AIE must be on for `/INT` to move, and remember the alarm fires when the time increments *into* the match, so an alarm set for the current minute is a tomorrow alarm. Also confirm the clock itself is running (watch time in Time options); a frozen clock never reaches the alarm.
- **`/INT` is stuck low** — AF is almost certainly still set. Clear AF in Alarm options. If it immediately re-asserts, check whether a timer interrupt is also driving the pin (TF/TIE in the register dump); **stop timer** in Timer options stops the countdown timer and releases its hold on the pin.
- **Nothing on CLKOUT** — it is open-drain and not on a module pin. Probe chip pin 7 with a pull-up to VDD, and confirm show CLKOUT in Calibrate options says CLKOUT is enabled at the rate you expect.
- **Watch mode scrolls instead of clearing, or `?` does not clear** — the ANSI clear-screen sequences are being filtered. Check `monitor_raw = yes` is in `platformio.ini` (or pass `--raw` to `pio device monitor`), especially in the VS Code terminal.
- **Typed input is invisible** — your terminal is not echoing. The PlatformIO monitor is configured with `monitor_echo = yes`; other terminals need local echo turned on.
