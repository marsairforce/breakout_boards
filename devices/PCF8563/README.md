# A PCF8563 Realtime Clock Breakout Board

![built](./doc/20261103_001303.png)

I had first made a breakout board for the PCF85063.

- This is the newer part.

But then I discovered I have a bunch of PCF8563 RTC in stock.

- This is the older part.

So circling back to make a breakout board for this now too. I have the IC.
I might as well make use of them.

## Features

This is an I2C bus device. The module provides 4.7k pull up resistors.

> If there are several devices on the I2C bus, then we do not need pull up resistors on those devices, or the breadboard where we are playing with this.

I chose to add the pull up resistors because usually in my microcontroller designs all my things are on a SPI bus. The only thing on the I2C bus is the RTC. And I would need to add pull-up resistors for this somewhere, so I just put them on this module.

The 4.7k pull up resistors are in a corner on the top of the module so they can be quickly removed if this was ever desired.

The PCF8563 requires a single crystal oscillator. We do not need loading capacitors, but we can provide one to fine tune the oscillating frequency. We did this here.

There is an /INT output pin that is pulled down (active low) when the RTC fires an alarm. This can be used to trigger or wake up something else. This module places a 10K pull up resistor on this signal.

The PCF8563 does not have a separate pin for battery power. Thus we need to provide our own circuit to isolate the main circuit power from the battery power to prevent the battery from back-powering the circuit and from the circuit putting power into the battery. Oddly this was most of the effort of this breakout board.

My previous RTC design had the battery holder not on the module, requiring you to place your own battery. I kept that here again. I did create a separate CR1220 breakout board too. so the SMD battery holder bracket could be conveniently attached to a breadboard. See that breakout in its folder.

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

## Test sketch

There is a PlatformIO test sketch for an Arduino Uno in [`rtc_test/`](./rtc_test/README.md): a serial menu to show and set the time, show, set, enable and disable the alarm, clear the alarm flag, and configure CLKOUT, with a wiring diagram and a suggested test run. It replaces the earlier basic sketch that lived in `firmware/pcf8563_test`.

## Schematic

![schematic](./doc/20261031_204557.png)
