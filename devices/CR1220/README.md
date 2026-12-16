# CR1220 coin cell breakout

A CR1220 (3 V lithium coin cell) in a surface-mount holder (Adam Tech BH-122A-5 footprint), brought out on a 2-pin header so the SMD battery holder can be conveniently attached to a breadboard:

| Pin | Signal |
| --- | --- |
| 1 | V_BATT (cell +) |
| 2 | GND (cell −) |

For powering the V_BATT / VBAT pin of the RTC modules in this repo — [PCF8563](../PCF8563/README.md) and [DS1307](../DS1307/README.md) — while their main supply is off, so they keep time (and, on the DS1307, NVRAM contents) through a power loss. Never connect 5 V to a module's battery pin; this board is the 3 V source for it.
