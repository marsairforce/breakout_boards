# A PCF85063 Realtime Clock Breakout Board

> This was originally its own project but then I started storing 'devices' in this breakout boards project.

This is a popular and low cost real time clock.

Data sheet: [PCF85063A.pdf](doc/PCF85063A.pdf) in this repo ([NXP original](https://www.nxp.com/docs/en/data-sheet/PCF85063A.pdf)). Note the A variant is the I2C-bus part used on this board; the B variant (PCF85063B) is the SPI-bus twin with different pinning.

## Enhancements from the last module

I created a DS1307 breakout board years ago. But it did not have a battery clip. And that module only works with 5V.

- PCF85063ATL operates on wide voltage range, will support 3.3V microcontrollers as well as 5V microcontrollers.
- Breakout board now contains a battery clip.
- Uses a low leakage current diode and power switch to help the battery to last longer.
- Single 6 pin header. Not the dual row headers thing I had before.

![schematic](./doc/20260909_193053.png)
