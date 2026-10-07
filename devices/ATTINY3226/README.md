# A simple breakout board for ATTINY3226

The ATTINY3226 is part of Microchip's modern tinyAVR® 2 family (2-series).

It comes in a VQFN-20 3x3mm package with up to 18 IO pins.

## An Arduino UNO Replacement?

If all I do is use this on a breadboard I would argue it makes a compelling "Arduino UNO replacement"

The **ATmega328P** is a legacy AVR microchip.

While both feature **32 KB of Flash memory**, the **ATtiny3226 significantly outperforms the ATmega328P** in processing efficiency, clock flexibility, and advanced analog capabilities, all while using a smaller pin count and pulling less power.

### Feature Comparison Matrix

| Feature | ATtiny3226 (Modern tinyAVR 2) | ATmega328P (Legacy megaAVR) |
| :--- | :--- | :--- |
| **Flash Memory** | 32 KB | 32 KB |
| **SRAM** | **3 KB** | **2 KB** |
| **EEPROM** | 256 Bytes | **1024 Bytes (1 KB)** |
| **Max Clock Speed** | **20 MHz (Internal, highly accurate)** | 20 MHz (Requires external crystal for max speed) |
| **Internal Oscillator** | **16/20 MHz (Factory calibrated, ±1% to ±2%)** | 8 MHz (Less accurate, ±10% uncalibrated) |
| **Operating Voltage** | 1.8V to 5.5V | 1.8V to 5.5V |
| **Pin Count / Packages** | 20 pins (SOIC, SSOP, VQFN) | **28 pins (DIP, SOIC) / 32 pins (TQFP, QFN)** |
| **Max GPIO Pins** | Up to 18 | **Up to 23** |
| **ADC Resolution** | **12-bit (Differential with PGA up to 16x)** | 10-bit (Single-ended only) |
| **Hardware Serial (UART)** | **2x USART** | 1x UART |
| **Hardware I2C / SPI** | 1x I2C (TWI), 1x SPI | 1x I2C (TWI), 1x SPI |
| **Event System** | **Yes (Peripherals communicate without CPU)** | No (CPU must handle all peripheral interactions) |
| **Configurable Custom Logic (CCL)** | **Yes (Internal programmable logic gates)** | No |
| **Programming Interface** | **UPDI (1 dedicated pin)** | SPI / ICSP (3 pins + Reset) |

### Key Takeaways

*   **Architecture & Efficiency:** The ATtiny3226 includes a hardware **Event System** and **Configurable Custom Logic (CCL)**. These allow peripherals to trigger one another (e.g., a timer starting an ADC read) directly in hardware. On the ATmega328P, the CPU must wake up to handle these tasks via interrupts, which uses more power and processing cycles.
*   **Analog Superiority:** The ATtiny3226 features a highly sensitive **12-bit differential ADC** with an integrated programmable gain amplifier (PGA). The ATmega328P only has a basic 10-bit single-ended ADC, requiring external operational amplifiers for low-voltage sensor signals.
*   **Clock Accuracy:** The ATtiny3226 runs at its maximum 20 MHz using a precise internal oscillator. The ATmega328P's internal oscillator is limited to 8 MHz and is prone to drifting with temperature; it requires an external crystal oscillator to hit 16 MHz or 20 MHz reliably.
