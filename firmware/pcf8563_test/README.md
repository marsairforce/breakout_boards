# A test sketch for the PCF8563 module

This sets up a simple sketch in an Arduino UNO to initialize and read the RTC.

> This was created to test the PCF8563 device breakout in this project.

## Circuit Setup

| Arduino UNO | Pin | Function | Notes                       |
|------------:|----:|----------|-----------------------------|
|          A4 |   1 |      SDA | I2C bus data                |
|          A5 |   2 |      SCL | I2C bus clock               |
|         GND |   3 |      GND | 0V digital ground           |
|             |   4 |     /INT | Active low interrupt output |
|             |   5 |   V_BATT | Battey input                |
|         VCC |   6 |      Vdd | +V input; 3.3v to 5v        |

## Test Cases

- Connect and power up. See if the test sketch completes.

  If the module is working we should see something like this

  ```text
  --- PCF8563 RTC Test ---
  PCF8563 Initialized successfully.
  2026/11/2 23:42:25
  2026/11/2 23:42:26
  2026/11/2 23:42:27
  2026/11/2 23:42:28
  2026/11/2 23:42:29
  2026/11/2 23:42:30
  ```

### TODO

- connect oscilloscope to measure crystal frequency
- A test sketch to test the alarm
- connect a battery. test the ability to keep time for one week
