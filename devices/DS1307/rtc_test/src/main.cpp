// DS1307 RTC test sketch for the DS1307 breakout module.
//
// Menu-driven serial interface on an Arduino Uno. Talks to the DS1307
// registers directly over Wire (no RTC library), because the control
// register (SQW/OUT) and the battery-backed NVRAM are exactly the parts
// worth testing on a new module and exactly the parts libraries hide.
//
// Wiring (module pinout, DIP numbering):
//   Uno 5V  -> module pin 6 VCC   (DS1307 is a 5 V part: 4.5-5.5 V)
//   Uno GND -> module pin 3 GND
//   Uno A4  -> module pin 4 SDA   (4.7k pull-up on module)
//   Uno A5  -> module pin 5 SCL   (4.7k pull-up on module)
//   Uno D2  -> module pin 1 SQW   (optional; open-drain, needs a pull-up:
//                                  the sketch enables D2's internal pull-up,
//                                  and the built-in LED mirrors the pin)
//   3 V coin cell + -> module pin 2 VBAT, - -> GND (optional, for backup)
//
// Serial: 115200 baud. Type ? for the menu, blank line cancels a prompt,
// bare Enter redraws the current menu.

#include <Arduino.h>
#include <Wire.h>
#include <string.h>
#include <stdlib.h>

static const uint8_t RTC_ADDR = 0x68;
static const uint8_t SQW_PIN = 2;
static const uint8_t LED_PIN = LED_BUILTIN;

// Register addresses
enum
{
    REG_SECONDS = 0x00, // bit 7: CH (clock halt)
    REG_MINUTES = 0x01,
    REG_HOURS = 0x02,   // bit 6: 12/24h, bit 5: AM/PM in 12h mode
    REG_DAY = 0x03,     // 1-7, user-defined; this sketch uses 1=Sunday
    REG_DATE = 0x04,
    REG_MONTH = 0x05,
    REG_YEAR = 0x06,    // 00-99, leap year when divisible by 4
    REG_CONTROL = 0x07, // OUT, SQWE, RS1, RS0
    REG_RAM = 0x08      // 56 bytes battery-backed NVRAM, 0x08-0x3F
};
static const uint8_t RAM_SIZE = 56;

struct DateTime
{
    uint16_t year;
    uint8_t month, day, hour, minute, second, weekday; // weekday 0=Sunday
    bool halted;                                       // CH bit set
};

static uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t bin2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

// Arduino Wire has a 32-byte buffer, so transfers are chunked:
// the 56-byte NVRAM does not fit in a single transaction.
static bool writeRegs(uint8_t addr, const uint8_t *buf, uint8_t n)
{
    while (n > 0)
    {
        uint8_t chunk = n > 16 ? 16 : n;
        Wire.beginTransmission(RTC_ADDR);
        Wire.write(addr);
        for (uint8_t i = 0; i < chunk; i++)
            Wire.write(buf[i]);
        if (Wire.endTransmission() != 0)
            return false;
        addr += chunk;
        buf += chunk;
        n -= chunk;
    }
    return true;
}

static bool readRegs(uint8_t addr, uint8_t *buf, uint8_t n)
{
    while (n > 0)
    {
        uint8_t chunk = n > 16 ? 16 : n;
        Wire.beginTransmission(RTC_ADDR);
        Wire.write(addr);
        if (Wire.endTransmission() != 0)
            return false;
        if (Wire.requestFrom(RTC_ADDR, chunk) != chunk)
            return false;
        for (uint8_t i = 0; i < chunk; i++)
            buf[i] = Wire.read();
        addr += chunk;
        buf += chunk;
        n -= chunk;
    }
    return true;
}

static bool rtcPresent()
{
    Wire.beginTransmission(RTC_ADDR);
    return Wire.endTransmission() == 0;
}

static bool readTime(DateTime &t)
{
    uint8_t r[7];
    if (!readRegs(REG_SECONDS, r, 7))
        return false;
    t.halted = (r[0] & 0x80) != 0;
    t.second = bcd2bin(r[0] & 0x7F);
    t.minute = bcd2bin(r[1] & 0x7F);
    if (r[2] & 0x40)
    { // 12-hour mode: convert
        t.hour = bcd2bin(r[2] & 0x1F) % 12;
        if (r[2] & 0x20)
            t.hour += 12;
    }
    else
    {
        t.hour = bcd2bin(r[2] & 0x3F);
    }
    t.weekday = (r[3] & 0x07) ? (r[3] & 0x07) - 1 : 0;
    t.day = bcd2bin(r[4] & 0x3F);
    t.month = bcd2bin(r[5] & 0x1F);
    t.year = 2000 + bcd2bin(r[6]);
    return true;
}

static bool isLeap(uint16_t y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

static uint8_t daysInMonth(uint16_t y, uint8_t m)
{
    static const uint8_t d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && isLeap(y))
        return 29;
    return d[m - 1];
}

// Sakamoto's algorithm, 0=Sunday
static uint8_t weekdayOf(uint16_t y, uint8_t m, uint8_t d)
{
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3)
        y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static bool validDateTime(const DateTime &t)
{
    return t.year >= 2000 && t.year <= 2099 && t.month >= 1 && t.month <= 12 &&
           t.day >= 1 && t.day <= daysInMonth(t.year, t.month) &&
           t.hour <= 23 && t.minute <= 59 && t.second <= 59;
}

static bool writeTime(const DateTime &t)
{
    uint8_t r[7];
    r[0] = bin2bcd(t.second); // CH=0: oscillator runs
    r[1] = bin2bcd(t.minute);
    r[2] = bin2bcd(t.hour); // 24-hour mode
    r[3] = weekdayOf(t.year, t.month, t.day) + 1;
    r[4] = bin2bcd(t.day);
    r[5] = bin2bcd(t.month);
    r[6] = bin2bcd(t.year - 2000);
    return writeRegs(REG_SECONDS, r, 7);
}

static const char *weekdayName(uint8_t wd)
{
    static const char *names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    return names[wd % 7];
}

static void printDateTime(const DateTime &t)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%04u-%02u-%02u %s %02u:%02u:%02u",
             t.year, t.month, t.day, weekdayName(t.weekday),
             t.hour, t.minute, t.second);
    Serial.print(buf);
    if (t.halted)
        Serial.print("  (CH=1, oscillator halted)");
}

// Seconds since 2000-01-01, for elapsed-time comparisons.
static uint32_t toSeconds(const DateTime &t)
{
    uint32_t days = 0;
    for (uint16_t y = 2000; y < t.year; y++)
        days += isLeap(y) ? 366 : 365;
    for (uint8_t m = 1; m < t.month; m++)
        days += daysInMonth(t.year, m);
    days += t.day - 1;
    return ((days * 24 + t.hour) * 60 + t.minute) * 60 + t.second;
}

// ---- SQW ----

static const uint16_t SQW_FREQS[] = {1, 4096, 8192, 32768};

static bool readControl(uint8_t &c) { return readRegs(REG_CONTROL, &c, 1); }

static void printSqw()
{
    uint8_t c;
    if (!readControl(c))
    {
        Serial.println(F("RTC not answering on I2C."));
        return;
    }
    Serial.print(F("Control register: 0x"));
    if (c < 16)
        Serial.print('0');
    Serial.println(c, HEX);
    if (c & 0x10)
    {
        Serial.print(F("SQW enabled: "));
        Serial.print(SQW_FREQS[c & 0x03]);
        Serial.println(F(" Hz square wave on module pin 1 (open-drain)."));
    }
    else
    {
        Serial.print(F("SQW disabled; OUT bit drives pin 1 "));
        Serial.println((c & 0x80) ? F("high (via pull-up).") : F("low."));
    }
    Serial.print(F("Pin 1 / D2 currently reads "));
    Serial.println(digitalRead(SQW_PIN) ? F("HIGH") : F("LOW"));
}

// ---- Input handling ----

enum Mode
{
    MODE_MENU,
    MODE_TIME_MENU,
    MODE_SQW_MENU,
    MODE_RAM_MENU,
    MODE_SET_DATETIME,
    MODE_SET_DATE,
    MODE_SET_TIME,
    MODE_SET_SQW,
    MODE_RAM_WRITE,
    MODE_BATTERY_WAIT,
    MODE_WATCH
};

static Mode mode = MODE_MENU;
static char lineBuf[48];
static uint8_t lineLen = 0;
static uint32_t watchLastMs = 0;
static uint32_t batteryStartMs = 0;
static uint32_t batteryStartRtc = 0;

static void clearScreen() { Serial.print(F("\x1b[2J\x1b[3J\x1b[H")); }

static void printHeader(const char *title)
{
    Serial.print(F("DS1307 RTC test menu"));
    if (title)
    {
        Serial.print(F(" - "));
        Serial.print(title);
    }
    DateTime t;
    if (readTime(t) && !t.halted && validDateTime(t))
    {
        Serial.print(F("  "));
        printDateTime(t);
    }
    Serial.println();
}

static void printMainMenu()
{
    printHeader(NULL);
    Serial.println(F("  1  Time options"));
    Serial.println(F("  2  SQW options"));
    Serial.println(F("  3  NVRAM options"));
    Serial.println(F("  4  Battery backup test (guided)"));
    Serial.println(F("  r  Dump all registers"));
    Serial.println(F("  ?  This menu"));
}

static void printTimeMenu()
{
    printHeader("Time options");
    Serial.println(F("  1  Show time"));
    Serial.println(F("  2  Set the date and time"));
    Serial.println(F("  3  Set the date"));
    Serial.println(F("  4  Set the time"));
    Serial.println(F("  w  Watch time"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
}

static void printSqwMenu()
{
    printHeader("SQW options");
    Serial.println(F("  1  Show SQW setting"));
    Serial.println(F("  2  Set SQW (1, 4096, 8192, 32768, off, out0, out1)"));
    Serial.println(F("  3  Measure SQW frequency on D2 (2 s count)"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
}

static void printRamMenu()
{
    printHeader("NVRAM options");
    Serial.println(F("  1  Dump NVRAM (56 bytes, hex + ASCII)"));
    Serial.println(F("  2  Write text to NVRAM"));
    Serial.println(F("  3  Pattern test (saves and restores contents)"));
    Serial.println(F("  4  Clear NVRAM to 0x00"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
}

static void printCurrentMenu()
{
    switch (mode)
    {
    case MODE_TIME_MENU:
    case MODE_WATCH:
        printTimeMenu();
        break;
    case MODE_SQW_MENU:
        printSqwMenu();
        break;
    case MODE_RAM_MENU:
        printRamMenu();
        break;
    default:
        printMainMenu();
        break;
    }
}

static void showTime()
{
    DateTime t;
    if (!readTime(t))
    {
        Serial.println(F("RTC not answering on I2C."));
        return;
    }
    printDateTime(t);
    Serial.println();
    if (t.halted)
        Serial.println(F("CH=1: the oscillator is halted. Set the time to start it."));
}

static void dumpRegisters()
{
    uint8_t r[8];
    if (!readRegs(0, r, 8))
    {
        Serial.println(F("RTC not answering on I2C."));
        return;
    }
    DateTime t;
    readTime(t);
    Serial.println(F("Register    Description       Value   Decoded"));
    Serial.println(F("----------  ----------------  ------  ------------------------------"));
    char buf[80];
    snprintf(buf, sizeof(buf), "0x00        Seconds (BCD)     %6u  %u s%s",
             bcd2bin(r[0] & 0x7F), t.second, t.halted ? ", CH=1 halted" : ", CH=0 running");
    Serial.println(buf);
    snprintf(buf, sizeof(buf), "0x01        Minutes (BCD)     %6u  %u min", bcd2bin(r[1] & 0x7F), t.minute);
    Serial.println(buf);
    snprintf(buf, sizeof(buf), "0x02        Hours (BCD)       %6u  %02u:00 (%s mode)",
             bcd2bin(r[2] & ((r[2] & 0x40) ? 0x1F : 0x3F)), t.hour,
             (r[2] & 0x40) ? "12-hour" : "24-hour");
    Serial.println(buf);
    snprintf(buf, sizeof(buf), "0x03        Day               %6u  %s (1=Sunday here)", r[3] & 0x07, weekdayName(t.weekday));
    Serial.println(buf);
    snprintf(buf, sizeof(buf), "0x04        Date (BCD)        %6u  day %u", bcd2bin(r[4] & 0x3F), t.day);
    Serial.println(buf);
    snprintf(buf, sizeof(buf), "0x05        Month (BCD)       %6u  month %u", bcd2bin(r[5] & 0x1F), t.month);
    Serial.println(buf);
    snprintf(buf, sizeof(buf), "0x06        Year (BCD)        %6u  %u", bcd2bin(r[6]), t.year);
    Serial.println(buf);
    if (r[7] & 0x10)
        snprintf(buf, sizeof(buf), "0x07        Control          0x%02X  SQW on, %u Hz", r[7], SQW_FREQS[r[7] & 0x03]);
    else
        snprintf(buf, sizeof(buf), "0x07        Control          0x%02X  SQW off, OUT=%u", r[7], (r[7] & 0x80) ? 1 : 0);
    Serial.println(buf);
    Serial.println(F("0x08-0x3F   NVRAM             56 B    battery-backed (NVRAM options -> dump)"));
}

static void dumpRam()
{
    uint8_t ram[RAM_SIZE];
    if (!readRegs(REG_RAM, ram, RAM_SIZE))
    {
        Serial.println(F("RTC not answering on I2C."));
        return;
    }
    for (uint8_t base = 0; base < RAM_SIZE; base += 16)
    {
        char buf[80];
        int pos = snprintf(buf, sizeof(buf), "0x%02X  ", REG_RAM + base);
        for (uint8_t i = 0; i < 16 && base + i < RAM_SIZE; i++)
            pos += snprintf(buf + pos, sizeof(buf) - pos, "%02X ", ram[base + i]);
        pos += snprintf(buf + pos, sizeof(buf) - pos, " |");
        for (uint8_t i = 0; i < 16 && base + i < RAM_SIZE; i++)
        {
            uint8_t c = ram[base + i];
            buf[pos++] = (c >= 32 && c < 127) ? (char)c : '.';
        }
        buf[pos++] = '|';
        buf[pos] = '\0';
        Serial.println(buf);
    }
}

static void ramPatternTest()
{
    uint8_t saved[RAM_SIZE], pattern[RAM_SIZE], back[RAM_SIZE];
    if (!readRegs(REG_RAM, saved, RAM_SIZE))
    {
        Serial.println(F("RTC not answering on I2C."));
        return;
    }
    for (uint8_t i = 0; i < RAM_SIZE; i++)
        pattern[i] = 0xA5 ^ i;
    bool ok = writeRegs(REG_RAM, pattern, RAM_SIZE) &&
              readRegs(REG_RAM, back, RAM_SIZE) &&
              memcmp(pattern, back, RAM_SIZE) == 0;
    // Second pattern, inverted, to catch stuck bits both ways.
    for (uint8_t i = 0; i < RAM_SIZE; i++)
        pattern[i] = ~pattern[i];
    ok = ok && writeRegs(REG_RAM, pattern, RAM_SIZE) &&
         readRegs(REG_RAM, back, RAM_SIZE) &&
         memcmp(pattern, back, RAM_SIZE) == 0;
    writeRegs(REG_RAM, saved, RAM_SIZE); // restore whatever was there
    Serial.println(ok ? F("NVRAM pattern test: PASS (contents restored)")
                      : F("NVRAM pattern test: FAIL"));
}

static void measureSqw()
{
    Serial.println(F("Counting SQW edges on D2 for 2 seconds..."));
    uint32_t start = millis();
    uint32_t edges = 0;
    int last = digitalRead(SQW_PIN);
    while (millis() - start < 2000)
    {
        int now = digitalRead(SQW_PIN);
        if (now != last)
        {
            edges++;
            last = now;
        }
    }
    // edges/2 cycles in 2 s = edges/4 Hz. Polling tops out well below
    // 32768 Hz, so high settings will read low; that is the Uno, not the RTC.
    Serial.print(F("Measured approx "));
    Serial.print(edges / 4);
    Serial.println(F(" Hz (polling limit: trust 1 Hz and 4096 Hz readings most)"));
}

// ---- Parsers ----

static bool parseDateTime(const char *s, DateTime &t)
{
    int y, mo, d, h, mi, sec = 0;
    // Seconds optional: "2026-12-16 17:33" sets seconds to 0.
    if (sscanf(s, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &sec) < 5)
        return false;
    t.year = y; t.month = mo; t.day = d;
    t.hour = h; t.minute = mi; t.second = sec;
    t.halted = false;
    return validDateTime(t);
}

static bool parseDate(const char *s, DateTime &t)
{
    int y, mo, d;
    if (sscanf(s, "%d-%d-%d", &y, &mo, &d) != 3)
        return false;
    t.year = y; t.month = mo; t.day = d;
    return validDateTime(t);
}

static bool parseTimeOfDay(const char *s, DateTime &t)
{
    int h, mi, sec = 0;
    int n = sscanf(s, "%d:%d:%d", &h, &mi, &sec);
    if (n < 2)
        return false;
    t.hour = h; t.minute = mi; t.second = sec;
    return validDateTime(t);
}

// ---- Guided battery backup test ----

static void startBatteryTest()
{
    DateTime t;
    if (!readTime(t))
    {
        Serial.println(F("RTC not answering on I2C. Wire it up and set the time first."));
        return;
    }
    if (t.halted || !validDateTime(t))
    {
        Serial.println(F("Clock is halted or invalid. Set the date and time first (Time options)."));
        return;
    }
    Serial.println(F("Battery backup test"));
    Serial.println(F("Proves the module keeps time on the coin cell with VCC removed."));
    Serial.println(F("Checklist:"));
    Serial.println(F("  1. Coin cell on VBAT (pin 2, + to VBAT, - to GND). Never 5 V on VBAT."));
    Serial.println(F("  2. Keep GND connected. SQW/D2 may stay or go, it does not matter."));
    Serial.println(F("  3. When ready, disconnect VCC (pin 6), SDA (A4) and SCL (A5)"));
    Serial.println(F("     so there is no phantom power through the I2C pull-ups."));
    Serial.println(F("  4. Wait as long as you like (a minute proves it, an hour proves it well),"));
    Serial.println(F("     reconnect VCC/SDA/SCL, then press Enter here."));
    Serial.println(F("Press Enter now to start the clock on this test, or q to cancel."));
    batteryStartRtc = toSeconds(t);
    mode = MODE_BATTERY_WAIT;
    batteryStartMs = 0; // set when the user confirms the start
}

static void finishBatteryTest()
{
    DateTime t;
    if (!readTime(t))
    {
        Serial.println(F("RTC still not answering. Check VCC/SDA/SCL/GND and press Enter again, or q to quit."));
        return;
    }
    uint32_t rtcElapsed = toSeconds(t) - batteryStartRtc;
    uint32_t realElapsed = (millis() - batteryStartMs) / 1000;
    Serial.print(F("RTC advanced "));
    Serial.print(rtcElapsed);
    Serial.print(F(" s; this sketch waited "));
    Serial.print(realElapsed);
    Serial.println(F(" s."));
    if (t.halted)
        Serial.println(F("Verdict: FAIL - CH bit set, oscillator stopped. Check the coin cell and VBAT wiring."));
    else if (rtcElapsed + 2 >= realElapsed && realElapsed + 2 >= rtcElapsed)
        Serial.println(F("Verdict: PASS - time kept on battery, within 2 s of the wait."));
    else
        Serial.println(F("Verdict: FAIL - RTC time does not match the wait. Check VBAT and the cell voltage."));
    mode = MODE_MENU;
    printMainMenu();
}

// ---- Command handling ----

static void handleLine(char *s)
{
    // Trim leading spaces
    while (*s == ' ')
        s++;

    switch (mode)
    {
    case MODE_SET_DATETIME:
    case MODE_SET_DATE:
    case MODE_SET_TIME:
    {
        Mode back = MODE_TIME_MENU;
        if (s[0] == '\0')
        {
            Serial.println(F("Cancelled."));
            mode = back;
            printTimeMenu();
            return;
        }
        DateTime t;
        if (!readTime(t))
        {
            Serial.println(F("RTC not answering on I2C."));
            mode = back;
            return;
        }
        bool wasHalted = t.halted;
        bool ok = (mode == MODE_SET_DATETIME) ? parseDateTime(s, t)
                  : (mode == MODE_SET_DATE)   ? parseDate(s, t)
                                              : parseTimeOfDay(s, t);
        if (!ok)
        {
            Serial.println(F("Could not parse that. Blank line cancels."));
            return;
        }
        if (writeTime(t))
        {
            Serial.print(F("Set to "));
            readTime(t);
            printDateTime(t);
            Serial.println();
            if (wasHalted && mode != MODE_SET_DATETIME)
                Serial.println(F("Note: clock was halted, so the part you did not set was not guaranteed."));
        }
        else
            Serial.println(F("Write failed - RTC not answering?"));
        mode = back;
        printTimeMenu();
        return;
    }
    case MODE_SET_SQW:
    {
        if (s[0] == '\0')
        {
            Serial.println(F("Cancelled."));
            mode = MODE_SQW_MENU;
            printSqwMenu();
            return;
        }
        uint8_t c;
        bool ok = true;
        if (strcmp(s, "off") == 0)
            c = 0x00;
        else if (strcmp(s, "out0") == 0)
            c = 0x00;
        else if (strcmp(s, "out1") == 0)
            c = 0x80;
        else if (strcmp(s, "1") == 0)
            c = 0x10;
        else if (strcmp(s, "4096") == 0)
            c = 0x11;
        else if (strcmp(s, "8192") == 0)
            c = 0x12;
        else if (strcmp(s, "32768") == 0)
            c = 0x13;
        else
            ok = false;
        if (!ok)
        {
            Serial.println(F("Enter 1, 4096, 8192, 32768, off, out0 or out1. Blank cancels."));
            return;
        }
        if (writeRegs(REG_CONTROL, &c, 1))
            printSqw();
        else
            Serial.println(F("Write failed - RTC not answering?"));
        mode = MODE_SQW_MENU;
        printSqwMenu();
        return;
    }
    case MODE_RAM_WRITE:
    {
        if (s[0] != '\0')
        {
            uint8_t n = strlen(s);
            if (n > RAM_SIZE)
                n = RAM_SIZE;
            if (writeRegs(REG_RAM, (const uint8_t *)s, n))
            {
                Serial.print(F("Wrote "));
                Serial.print(n);
                Serial.println(F(" bytes to NVRAM (battery-backed; survives power loss)."));
            }
            else
                Serial.println(F("Write failed - RTC not answering?"));
        }
        else
            Serial.println(F("Cancelled."));
        mode = MODE_RAM_MENU;
        printRamMenu();
        return;
    }
    case MODE_BATTERY_WAIT:
        if (s[0] == 'q' || s[0] == 'Q')
        {
            Serial.println(F("Battery test cancelled."));
            mode = MODE_MENU;
            printMainMenu();
            return;
        }
        if (batteryStartMs == 0)
        {
            // First Enter: start timing, user now pulls the wires.
            DateTime t;
            if (readTime(t))
                batteryStartRtc = toSeconds(t);
            batteryStartMs = millis();
            Serial.println(F("Timing. Disconnect VCC/SDA/SCL now, wait, reconnect, press Enter."));
            return;
        }
        finishBatteryTest();
        return;
    default:
        break;
    }

    if (s[0] == '\0')
    { // bare Enter redraws current menu
        clearScreen();
        printCurrentMenu();
        return;
    }

    char cmd = s[0];
    if (cmd == '?')
    {
        clearScreen();
        printCurrentMenu();
        return;
    }

    switch (mode)
    {
    case MODE_MENU:
        if (cmd == '1') { mode = MODE_TIME_MENU; printTimeMenu(); }
        else if (cmd == '2') { mode = MODE_SQW_MENU; printSqwMenu(); }
        else if (cmd == '3') { mode = MODE_RAM_MENU; printRamMenu(); }
        else if (cmd == '4') startBatteryTest();
        else if (cmd == 'r' || cmd == 'R') dumpRegisters();
        else Serial.println(F("Unknown command. ? for menu."));
        break;
    case MODE_TIME_MENU:
        if (cmd == '1')
        {
            DateTime t;
            if (readTime(t) && (t.halted || !validDateTime(t)))
            {
                // Nothing meaningful to show yet: go straight to
                // setting it instead of scolding and bouncing back.
                printDateTime(t);
                Serial.println();
                Serial.println(F("Clock not set. Enter YYYY-MM-DD HH:MM[:SS] (blank cancels):"));
                mode = MODE_SET_DATETIME;
            }
            else
                showTime();
        }
        else if (cmd == '2') { mode = MODE_SET_DATETIME; Serial.println(F("Enter YYYY-MM-DD HH:MM[:SS] (blank cancels):")); }
        else if (cmd == '3') { mode = MODE_SET_DATE; Serial.println(F("Enter YYYY-MM-DD (blank cancels):")); }
        else if (cmd == '4') { mode = MODE_SET_TIME; Serial.println(F("Enter HH:MM:SS (blank cancels):")); }
        else if (cmd == 'w' || cmd == 'W') { mode = MODE_WATCH; watchLastMs = 0; Serial.println(F("Watching. Any key stops.")); }
        else if (cmd == 'b' || cmd == 'B') { mode = MODE_MENU; printMainMenu(); }
        else Serial.println(F("Unknown command. ? for menu."));
        break;
    case MODE_SQW_MENU:
        if (cmd == '1') printSqw();
        else if (cmd == '2') { mode = MODE_SET_SQW; Serial.println(F("Enter 1, 4096, 8192, 32768, off, out0 or out1 (blank cancels):")); }
        else if (cmd == '3') measureSqw();
        else if (cmd == 'b' || cmd == 'B') { mode = MODE_MENU; printMainMenu(); }
        else Serial.println(F("Unknown command. ? for menu."));
        break;
    case MODE_RAM_MENU:
        if (cmd == '1') dumpRam();
        else if (cmd == '2') { mode = MODE_RAM_WRITE; Serial.println(F("Type text to store at NVRAM start (max 56 chars, blank cancels):")); }
        else if (cmd == '3') ramPatternTest();
        else if (cmd == '4')
        {
            uint8_t zeros[RAM_SIZE] = {0};
            Serial.println(writeRegs(REG_RAM, zeros, RAM_SIZE) ? F("NVRAM cleared.") : F("Write failed."));
        }
        else if (cmd == 'b' || cmd == 'B') { mode = MODE_MENU; printMainMenu(); }
        else Serial.println(F("Unknown command. ? for menu."));
        break;
    default:
        break;
    }
}

void setup()
{
    Serial.begin(115200);
    Wire.begin();
    Wire.setClock(100000);
    pinMode(SQW_PIN, INPUT_PULLUP); // SQW is open-drain
    pinMode(LED_PIN, OUTPUT);
    delay(100);
    Serial.println();
    Serial.println(F("DS1307 RTC test sketch"));
    if (rtcPresent())
    {
        Serial.println(F("DS1307 found at 0x68."));
        showTime();
        printSqw();
    }
    else
    {
        Serial.println(F("No DS1307 answering at 0x68. Check VCC (5 V), GND, SDA=A4, SCL=A5."));
        Serial.println(F("Note: the DS1307 needs 4.5-5.5 V; it will not run at 3.3 V."));
    }
    printMainMenu();
}

void loop()
{
    // LED mirrors SQW pin (solid = low, blinking = square wave).
    digitalWrite(LED_PIN, digitalRead(SQW_PIN) ? LOW : HIGH);

    if (mode == MODE_WATCH)
    {
        if (millis() - watchLastMs >= 1000)
        {
            watchLastMs = millis();
            clearScreen();
            printHeader("Watching (any key stops)");
            showTime();
        }
        while (Serial.available())
        {
            char c = Serial.read();
            if (c == '\r' || c == '\n')
                continue; // the Enter that started watch must not stop it
            mode = MODE_TIME_MENU;
            clearScreen();
            printTimeMenu();
            return;
        }
        return;
    }

    while (Serial.available())
    {
        char c = Serial.read();
        if (c == '\r')
            continue;
        if (c == '\n')
        {
            lineBuf[lineLen] = '\0';
            lineLen = 0;
            handleLine(lineBuf);
        }
        else if (lineLen < sizeof(lineBuf) - 1)
        {
            lineBuf[lineLen++] = c;
        }
    }
}
