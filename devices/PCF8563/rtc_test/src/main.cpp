// PCF8563 RTC breakout -- serial menu test sketch
//
// Target: Arduino Uno (PlatformIO, framework = arduino)
// Module: devices/PCF8563 in this repository (6-pin DIP-like breakout)
//
//   Module pin 1  SDA    -> Uno A4   (4.7k pull-up is on the module)
//   Module pin 2  SCL    -> Uno A5   (4.7k pull-up is on the module)
//   Module pin 3  GND    -> Uno GND
//   Module pin 4  /INT   -> Uno D2   (10k pull-up is on the module)
//   Module pin 5  V_BATT -> 3 V coin cell + (optional, see README)
//   Module pin 6  VDD    -> Uno 5V
//
// This talks to the chip directly over Wire instead of using a library,
// because the interesting parts of a *test* sketch for this module --
// the alarm registers, the AF/AIE bits and CLKOUT -- are exactly the
// parts most RTC libraries do not expose.  Register names, bit positions
// and the traps below are from the NXP PCF8563 data sheet:
//   https://www.nxp.com/docs/en/data-sheet/PCF8563.pdf
//
// Traps worth knowing before reading the code:
//   * Alarm enable bits are inverted: AE_x = 0 means that field takes
//     part in the alarm match, AE_x = 1 means it is ignored.
//   * AF (alarm flag) stays set, holding /INT low, until software
//     clears it by writing 0 to it.  Writing 1 leaves it unchanged.
//   * AIE only gates whether AF drives the /INT pin.  AF is set on a
//     match whether AIE is on or not.
//   * VL (bit 7 of the seconds register) means the clock contents are
//     not guaranteed -- it is set at power-on and after VDD has sagged
//     too low.  Writing the seconds register clears it.
//   * CLKOUT is open-drain and is ON at 32.768 kHz at power-on.  On
//     this module the CLKOUT pin (chip pin 7) is not brought out, so
//     enabling it only matters if you probe the chip pin directly
//     (with a pull-up resistor -- see README).

#include <Arduino.h>
#include <Wire.h>
#include <string.h>
#include <stdlib.h>

// ------------------------------------------------------------------
// Wiring / device constants
// ------------------------------------------------------------------

static const uint8_t RTC_ADDR = 0x51; // 7-bit I2C address (A2h write / A3h read)
static const uint8_t INT_PIN = 2;     // Uno D2 <- module pin 4 (/INT)

// Register addresses (data sheet Table 4)
enum Reg : uint8_t
{
  REG_CONTROL1 = 0x00, // TEST1 | N | STOP | N | TESTC | N | N | N
  REG_CONTROL2 = 0x01, // N | N | N | TI_TP | AF | TF | AIE | TIE
  REG_SECONDS = 0x02,  // VL | seconds (BCD)
  REG_MINUTES = 0x03,
  REG_HOURS = 0x04,
  REG_DAYS = 0x05,
  REG_WEEKDAYS = 0x06,      // 0 = Sunday .. 6 = Saturday (Table 14)
  REG_MONTHS = 0x07,        // C (century) | months (BCD)
  REG_YEARS = 0x08,         // years 00-99 (BCD)
  REG_ALARM_MINUTE = 0x09,  // AE_M | minute alarm (BCD)
  REG_ALARM_HOUR = 0x0A,    // AE_H | hour alarm (BCD)
  REG_ALARM_DAY = 0x0B,     // AE_D | day alarm (BCD)
  REG_ALARM_WEEKDAY = 0x0C, // AE_W | weekday alarm
  REG_CLKOUT = 0x0D,        // FE | ... | FD[1:0]
  REG_TIMER_CONTROL = 0x0E,
  REG_TIMER = 0x0F,
};

// Control_status_1 bits
static const uint8_t CTRL1_STOP = 0x20;  // bit 5: freeze the divider chain
static const uint8_t CTRL1_TESTC = 0x08; // bit 3: POR override; 0 = normal

// Control_status_2 bits
static const uint8_t CTRL2_TI_TP = 0x10; // bit 4: 1 = /INT pulses, 0 = follows TF
static const uint8_t CTRL2_AF = 0x08;    // bit 3: alarm flag
static const uint8_t CTRL2_TF = 0x04;    // bit 2: timer flag
static const uint8_t CTRL2_AIE = 0x02;   // bit 1: alarm interrupt enable
static const uint8_t CTRL2_TIE = 0x01;   // bit 0: timer interrupt enable

// Alarm / CLKOUT bits
static const uint8_t ALARM_AE = 0x80;  // AE_x: 1 = field ignored (see above)
static const uint8_t CLKOUT_FE = 0x80; // bit 7: CLKOUT output enable

// ------------------------------------------------------------------
// Small helpers
// ------------------------------------------------------------------

static uint8_t bcdToDec(uint8_t bcd)
{
  return (uint8_t)(((bcd >> 4) * 10) + (bcd & 0x0F));
}

static uint8_t decToBcd(uint8_t dec)
{
  return (uint8_t)(((dec / 10) << 4) | (dec % 10));
}

static bool isLeapYear(uint16_t year)
{
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

static uint8_t daysInMonth(uint16_t year, uint8_t month)
{
  static const uint8_t days[] = {31, 28, 31, 30, 31, 30,
                                 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12)
  if (month == 2 && isLeapYear(year))
    return 29;
  return days[month - 1];
}

// 0 = Sunday .. 6 = Saturday, matching data sheet Table 14.
// Sakamoto's algorithm; valid for the 2000-2099 range we accept.
static uint8_t weekdayFor(uint16_t year, uint8_t month, uint8_t day)
{
  static const uint8_t t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3)
    year -= 1;
  return (uint8_t)((year + year / 4 - year / 100 + year / 400 +
                    t[month - 1] + day) %
                   7);
}

static void printWeekday(uint8_t weekday)
{
  switch (weekday)
  {
  case 0:
    Serial.print(F("Sun"));
    break;
  case 1:
    Serial.print(F("Mon"));
    break;
  case 2:
    Serial.print(F("Tue"));
    break;
  case 3:
    Serial.print(F("Wed"));
    break;
  case 4:
    Serial.print(F("Thu"));
    break;
  case 5:
    Serial.print(F("Fri"));
    break;
  case 6:
    Serial.print(F("Sat"));
    break;
  default:
    Serial.print(F("???"));
    break;
  }
}

static void print2(uint8_t value)
{ // zero-padded two digits
  if (value < 10)
    Serial.print('0');
  Serial.print(value);
}

// ------------------------------------------------------------------
// I2C register access
// ------------------------------------------------------------------

// Read `count` registers starting at `reg` in one burst.  For the time
// registers this matters: the data sheet (section 8.5) says seconds
// through years must be read/written in a single access, otherwise a
// rollover between accesses can give a torn date/time.
static bool readRegs(uint8_t reg, uint8_t *buf, uint8_t count)
{
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0)
    return false; // repeated START
  if (Wire.requestFrom(RTC_ADDR, count) != count)
    return false;
  for (uint8_t i = 0; i < count; i++)
    buf[i] = (uint8_t)Wire.read();
  return true;
}

static bool writeRegs(uint8_t reg, const uint8_t *buf, uint8_t count)
{
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(reg);
  for (uint8_t i = 0; i < count; i++)
    Wire.write(buf[i]);
  return Wire.endTransmission() == 0;
}

static bool readReg(uint8_t reg, uint8_t &value)
{
  return readRegs(reg, &value, 1);
}

static bool writeReg(uint8_t reg, uint8_t value)
{
  return writeRegs(reg, &value, 1);
}

static void i2cError()
{
  Serial.println(F("I2C error: no answer from PCF8563 at 0x51."));
  Serial.println(F("Check SDA->A4, SCL->A5, GND, and VDD->5V (module pin 6)."));
}

// ------------------------------------------------------------------
// Time
// ------------------------------------------------------------------

struct DateTime
{
  uint16_t year; // 2000-2099 (century bit C = 0, our convention)
  uint8_t month, day, weekday, hour, minute, second;
  bool vl; // voltage-low: clock contents not guaranteed
};

static bool readTime(DateTime &now)
{
  uint8_t r[7];
  if (!readRegs(REG_SECONDS, r, sizeof(r)))
    return false;
  now.vl = (r[0] & 0x80) != 0;
  now.second = bcdToDec(r[0] & 0x7F);
  now.minute = bcdToDec(r[1] & 0x7F);
  now.hour = bcdToDec(r[2] & 0x3F);
  now.day = bcdToDec(r[3] & 0x3F);
  now.weekday = r[4] & 0x07;
  now.month = bcdToDec(r[5] & 0x1F);
  // Century bit: the data sheet only says C toggles when Years wraps
  // 99 -> 00.  We define C = 0 as the 2000s, so a set C reads as 21xx.
  now.year = (uint16_t)(((r[5] & 0x80) ? 2100 : 2000) + bcdToDec(r[6]));
  return true;
}

static void printTime(const DateTime &now, bool newline = true)
{
  Serial.print(now.year);
  Serial.print('-');
  print2(now.month);
  Serial.print('-');
  print2(now.day);
  Serial.print(' ');
  printWeekday(now.weekday);
  Serial.print(' ');
  print2(now.hour);
  Serial.print(':');
  print2(now.minute);
  Serial.print(':');
  print2(now.second);
  if (now.vl)
  {
    Serial.print(F("  [VL=1: time not guaranteed, please set it]"));
  }
  if (newline)
    Serial.println();
}

static void showTime()
{
  DateTime now;
  if (!readTime(now))
  {
    i2cError();
    return;
  }
  printTime(now);
}

// Set the clock.  STOP freezes the divider chain while we write, so the
// first 1 Hz tick lands a known ~0.5 s after STOP is released (data
// sheet Table 26).  Writing the seconds register also clears VL.
static bool setTime(const DateTime &t)
{
  uint8_t r[7];
  r[0] = decToBcd(t.second); // VL bit written as 0
  r[1] = decToBcd(t.minute);
  r[2] = decToBcd(t.hour);
  r[3] = decToBcd(t.day);
  r[4] = t.weekday & 0x07;
  r[5] = decToBcd(t.month); // century bit C = 0 (2000s)
  r[6] = decToBcd((uint8_t)(t.year - 2000));

  if (!writeReg(REG_CONTROL1, CTRL1_STOP))
    return false;
  bool ok = writeRegs(REG_SECONDS, r, sizeof(r));
  // Release STOP and clear TESTC (normal operation, no POR override).
  ok = writeReg(REG_CONTROL1, 0x00) && ok;
  return ok;
}

// ------------------------------------------------------------------
// Alarm
// ------------------------------------------------------------------

struct Alarm
{
  uint8_t minute, hour, day, weekday;
  bool minuteEn, hourEn, dayEn, weekdayEn; // AE_x == 0
};

static bool readAlarm(Alarm &a, uint8_t &control2)
{
  uint8_t r[4];
  if (!readRegs(REG_ALARM_MINUTE, r, sizeof(r)))
    return false;
  if (!readReg(REG_CONTROL2, control2))
    return false;
  a.minute = bcdToDec(r[0] & 0x7F);
  a.minuteEn = !(r[0] & ALARM_AE);
  a.hour = bcdToDec(r[1] & 0x3F);
  a.hourEn = !(r[1] & ALARM_AE);
  a.day = bcdToDec(r[2] & 0x3F);
  a.dayEn = !(r[2] & ALARM_AE);
  a.weekday = r[3] & 0x07;
  a.weekdayEn = !(r[3] & ALARM_AE);
  return true;
}

static bool anyAlarmFieldEnabled(const Alarm &a)
{
  return a.minuteEn || a.hourEn || a.dayEn || a.weekdayEn;
}

static void printAlarmField(const __FlashStringHelper *name, bool enabled,
                            uint8_t value, bool isWeekday)
{
  Serial.print(F("  "));
  Serial.print(name);
  Serial.print(F(": "));
  if (!enabled)
  {
    Serial.println(F("ignored (AE=1)"));
  }
  else if (isWeekday)
  {
    printWeekday(value);
    Serial.print(F(" ("));
    Serial.print(value);
    Serial.println(F(")"));
  }
  else
  {
    print2(value);
    Serial.println();
  }
}

static void showAlarm()
{
  Alarm a;
  uint8_t control2;
  if (!readAlarm(a, control2))
  {
    i2cError();
    return;
  }

  if (!anyAlarmFieldEnabled(a))
  {
    Serial.println(F("Alarm: no fields enabled, so it can never match."));
  }
  else
  {
    Serial.println(F("Alarm matches when all enabled fields match:"));
  }
  printAlarmField(F("minute "), a.minuteEn, a.minute, false);
  printAlarmField(F("hour   "), a.hourEn, a.hour, false);
  printAlarmField(F("day    "), a.dayEn, a.day, false);
  printAlarmField(F("weekday"), a.weekdayEn, a.weekday, true);

  Serial.print(F("  AF (alarm flag)   : "));
  Serial.println((control2 & CTRL2_AF) ? F("SET") : F("clear"));
  Serial.print(F("  AIE (interrupt)   : "));
  Serial.println((control2 & CTRL2_AIE) ? F("enabled, AF drives /INT")
                                        : F("disabled, /INT not driven"));
  Serial.print(F("  /INT pin (Uno D2) : "));
  Serial.println(digitalRead(INT_PIN) == LOW ? F("LOW (asserted)")
                                             : F("high (idle)"));
}

// Read-modify-write Control_status_2.  AF/TF are preserved by writing
// back the value just read (writing 1 = leave unchanged, writing 0 to
// an already-clear flag is harmless), unless clearAf is requested.
static bool updateControl2(bool clearAf, int8_t aie)
{ // aie: -1 keep, 0/1 set
  uint8_t control2;
  if (!readReg(REG_CONTROL2, control2))
    return false;
  uint8_t next = control2 & (CTRL2_AF | CTRL2_TF | CTRL2_AIE | CTRL2_TIE);
  // TI_TP (bit 4) is preserved too, in case the timer is in use.
  next |= control2 & CTRL2_TI_TP;
  if (clearAf)
    next &= (uint8_t)~CTRL2_AF;
  if (aie == 0)
    next &= (uint8_t)~CTRL2_AIE;
  if (aie == 1)
    next |= CTRL2_AIE;
  return writeReg(REG_CONTROL2, next);
}

static void enableAlarm()
{
  Alarm a;
  uint8_t control2;
  if (!readAlarm(a, control2))
  {
    i2cError();
    return;
  }
  if (!anyAlarmFieldEnabled(a))
  {
    Serial.println(F("Nothing to enable: no alarm fields are set. "
                     "Use Alarm options to set an alarm first."));
    return;
  }
  // Clear any stale AF first, then let AF drive /INT.
  if (!updateControl2(true, 1))
  {
    i2cError();
    return;
  }
  Serial.println(F("Alarm enabled: AF cleared, AIE=1 (/INT will go low "
                   "on a match)."));
  showAlarm();
}

static void disableAlarm()
{
  // AIE=0 stops /INT being driven and clearing AF releases the pin if
  // it is currently asserted.  The alarm registers are left alone, so
  // Alarm options can re-enable the same alarm.  (AF will still be set
  // internally on a match; it just will not reach the pin.)
  if (!updateControl2(true, 0))
  {
    i2cError();
    return;
  }
  Serial.println(F("Alarm interrupt disabled: AIE=0, AF cleared. "
                   "Alarm setting kept."));
  showAlarm();
}

static void clearAlarmFlag()
{
  if (!updateControl2(true, -1))
  {
    i2cError();
    return;
  }
  Serial.println(F("AF cleared. /INT should be high again (unless the "
                   "timer flag is also driving it)."));
  showAlarm();
}

// ------------------------------------------------------------------
// CLKOUT
// ------------------------------------------------------------------

static const __FlashStringHelper *clkoutFreqName(uint8_t fd)
{
  switch (fd & 0x03)
  { // FD[1:0], data sheet Table 22
  case 0:
    return F("32768 Hz");
  case 1:
    return F("1024 Hz");
  case 2:
    return F("32 Hz");
  default:
    return F("1 Hz");
  }
}

static void showClkout()
{
  uint8_t reg;
  if (!readReg(REG_CLKOUT, reg))
  {
    i2cError();
    return;
  }
  Serial.print(F("CLKOUT: "));
  if (reg & CLKOUT_FE)
  {
    Serial.print(F("enabled (FE=1) at "));
    Serial.println(clkoutFreqName(reg));
  }
  else
  {
    Serial.print(F("disabled (FE=0), frequency selection "));
    Serial.println(clkoutFreqName(reg));
  }
  Serial.println(F("  Note: CLKOUT (chip pin 7) is not wired to a module "
                   "pin; probe the chip pin with a pull-up to see it."));
}

// ------------------------------------------------------------------
// Register dump
// ------------------------------------------------------------------

static void printPadded(const char *s, uint8_t width)
{
  uint8_t len = 0;
  while (s[len] != '\0')
  {
    Serial.print(s[len]);
    len++;
  }
  while (len < width)
  {
    Serial.print(' ');
    len++;
  }
}

// Right-aligned in a field of the given width (the Value column).
static void printRightPadded(const char *s, uint8_t width)
{
  uint8_t len = 0;
  while (s[len] != '\0')
    len++;
  while (len < width)
  {
    Serial.print(' ');
    len++;
  }
  Serial.print(s);
}

static void printHexByte(uint8_t v)
{
  Serial.print(F("0x"));
  if (v < 0x10)
    Serial.print('0');
  Serial.print(v, HEX);
}

// The Value column, formatted by what the register actually stores
// (data sheet section 8): the time/date and alarm minute/hour/day
// registers are BCD, so their digits are decimal and shown without
// a 0x prefix; weekdays and the timer count are plain binary shown
// as decimal; the control/CLKOUT/timer-control registers are bit
// fields and keep hex.  Flag bits sharing a BCD register (VL, AE, C)
// are masked out here and reported in the Decoded column instead.
// Width of the formatted value, so the column can be right-aligned.
static uint8_t valueWidth(uint8_t addr, uint8_t v)
{
  switch (addr)
  {
  case REG_WEEKDAYS:
  case REG_ALARM_WEEKDAY:
    return 1;
  case REG_TIMER:
    return (v >= 100) ? 3 : (v >= 10) ? 2 : 1;
  case REG_CONTROL1:
  case REG_CONTROL2:
  case REG_CLKOUT:
  case REG_TIMER_CONTROL:
    return 4; // 0xNN
  default:
    return 2; // BCD digits
  }
}

static void printValue(uint8_t addr, uint8_t v)
{
  switch (addr)
  {
  case REG_SECONDS:
  case REG_MINUTES:
  case REG_ALARM_MINUTE:
    print2(bcdToDec(v & 0x7F));
    break;
  case REG_HOURS:
  case REG_DAYS:
  case REG_ALARM_HOUR:
  case REG_ALARM_DAY:
    print2(bcdToDec(v & 0x3F));
    break;
  case REG_MONTHS:
    print2(bcdToDec(v & 0x1F));
    break;
  case REG_YEARS:
    print2(bcdToDec(v));
    break;
  case REG_WEEKDAYS:
  case REG_ALARM_WEEKDAY:
    Serial.print(v & 0x07);
    break;
  case REG_TIMER:
    Serial.print(v);
    break;
  default:
    printHexByte(v);
    break;
  }
}

// Human-readable decoding of one register value.  r is the whole
// register file, for the few decodings that need a neighbour (the
// century bit for Years, the timer source clock for Timer).
static void printDecoded(uint8_t addr, const uint8_t *r)
{
  uint8_t v = r[addr];
  switch (addr)
  {
  case REG_CONTROL1:
    Serial.print(F("STOP="));
    Serial.print((v & CTRL1_STOP) ? F("1 (clock frozen)") : F("0 (running)"));
    Serial.print(F(", TESTC="));
    Serial.print((v & CTRL1_TESTC) ? '1' : '0');
    if (v & 0x80)
      Serial.print(F(", TEST1=1 (test mode!)"));
    break;
  case REG_CONTROL2:
    Serial.print(F("TI_TP="));
    Serial.print((v & CTRL2_TI_TP) ? F("1 (pulse)") : F("0 (follow TF)"));
    Serial.print(F(", AF="));
    Serial.print((v & CTRL2_AF) ? F("SET") : F("clear"));
    Serial.print(F(", TF="));
    Serial.print((v & CTRL2_TF) ? F("SET") : F("clear"));
    Serial.print(F(", AIE="));
    Serial.print((v & CTRL2_AIE) ? '1' : '0');
    Serial.print(F(", TIE="));
    Serial.print((v & CTRL2_TIE) ? '1' : '0');
    break;
  case REG_SECONDS:
    Serial.print(bcdToDec(v & 0x7F));
    Serial.print(F(" s, VL="));
    Serial.print((v & 0x80) ? F("1 (time not guaranteed)") : F("0"));
    break;
  case REG_MINUTES:
    Serial.print(bcdToDec(v & 0x7F));
    Serial.print(F(" min"));
    break;
  case REG_HOURS:
    Serial.print(bcdToDec(v & 0x3F));
    Serial.print(F(" h"));
    break;
  case REG_DAYS:
    Serial.print(F("day "));
    Serial.print(bcdToDec(v & 0x3F));
    break;
  case REG_WEEKDAYS:
    printWeekday(v & 0x07);
    Serial.print(F(" ("));
    Serial.print(v & 0x07);
    Serial.print(')');
    break;
  case REG_MONTHS:
  {
    static const char *const months[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    uint8_t month = bcdToDec(v & 0x1F);
    if (month >= 1 && month <= 12)
      Serial.print(months[month - 1]);
    else
      Serial.print(month);
    Serial.print(F(", C="));
    Serial.print((v & 0x80) ? F("1 (2100s)") : F("0 (2000s)"));
    break;
  }
  case REG_YEARS:
    Serial.print((uint16_t)(((r[REG_MONTHS] & 0x80) ? 2100 : 2000) +
                            bcdToDec(v)));
    break;
  case REG_ALARM_MINUTE:
  case REG_ALARM_HOUR:
  case REG_ALARM_DAY:
    Serial.print(bcdToDec(v & 0x7F));
    Serial.print((v & ALARM_AE) ? F(" (ignored, AE=1)")
                                : F(" (enabled, AE=0)"));
    break;
  case REG_ALARM_WEEKDAY:
    printWeekday(v & 0x07);
    Serial.print((v & ALARM_AE) ? F(" (ignored, AE=1)")
                                : F(" (enabled, AE=0)"));
    break;
  case REG_CLKOUT:
    Serial.print((v & CLKOUT_FE) ? F("enabled at ") : F("disabled, selection "));
    Serial.print(clkoutFreqName(v));
    break;
  case REG_TIMER_CONTROL:
  {
    static const char *const sources[4] = {"4096 Hz", "64 Hz", "1 Hz",
                                           "1/60 Hz"};
    Serial.print(F("TE="));
    Serial.print((v & 0x80) ? F("1 (counting)") : F("0 (stopped)"));
    Serial.print(F(", source "));
    Serial.print(sources[v & 0x03]);
    break;
  }
  case REG_TIMER:
  {
    static const char *const sources[4] = {"4096 Hz", "64 Hz", "1 Hz",
                                           "1/60 Hz"};
    Serial.print(F("count "));
    Serial.print(v);
    Serial.print(F(" remaining, source "));
    Serial.print(sources[r[REG_TIMER_CONTROL] & 0x03]);
    break;
  }
  }
}

static void dumpRegisters()
{
  // (BCD) marks the registers the data sheet codes in BCD; their
  // Value column shows plain decimal digits, no 0x prefix.
  static const char *const names[16] = {
      "Control_status_1", "Control_status_2", "VL_seconds (BCD)",
      "Minutes (BCD)", "Hours (BCD)", "Days (BCD)", "Weekdays",
      "Century_months (BCD)", "Years (BCD)", "Minute_alarm (BCD)",
      "Hour_alarm (BCD)", "Day_alarm (BCD)", "Weekday_alarm",
      "CLKOUT_control", "Timer_control", "Timer"};
  uint8_t r[16];
  if (!readRegs(0x00, r, sizeof(r)))
  {
    i2cError();
    return;
  }
  printPadded("Register", 10);
  printPadded("Description", 22);
  printRightPadded("Value", 6);
  Serial.print(F("  "));
  Serial.println(F("Decoded"));
  printPadded("--------", 10);
  printPadded("-----------", 22);
  printRightPadded("-----", 6);
  Serial.print(F("  "));
  Serial.println(F("-------"));
  for (uint8_t i = 0; i < 16; i++)
  {
    printHexByte(i);
    Serial.print(F("      "));
    printPadded(names[i], 22);
    for (uint8_t pad = valueWidth(i, r[i]); pad < 6; pad++)
      Serial.print(' ');
    printValue(i, r[i]);
    Serial.print(F("  "));
    printDecoded(i, r);
    Serial.println();
  }
}

// ------------------------------------------------------------------
// Input parsing
// ------------------------------------------------------------------

// Parse an unsigned decimal integer at *p, advancing *p past it.
// Returns false if there is no digit at *p.
static bool parseUint(const char *&p, long &value)
{
  if (*p < '0' || *p > '9')
    return false;
  value = 0;
  while (*p >= '0' && *p <= '9')
  {
    value = value * 10 + (*p - '0');
    p++;
  }
  return true;
}

static void skipSpaces(const char *&p)
{
  while (*p == ' ' || *p == '\t')
    p++;
}

// "2026-12-16 10:37:00" or "2026-12-16 10:37" (seconds default
// to 0) -- weekday is worked out from the date.
static bool parseDateTime(const char *line, DateTime &t)
{
  const char *p = line;
  long year, month, day, hour, minute, second;
  skipSpaces(p);
  if (!parseUint(p, year) || *p++ != '-')
    return false;
  if (!parseUint(p, month) || *p++ != '-')
    return false;
  if (!parseUint(p, day))
    return false;
  skipSpaces(p);
  if (!parseUint(p, hour) || *p++ != ':')
    return false;
  if (!parseUint(p, minute))
    return false;
  second = 0;
  if (*p == ':')
  {
    p++;
    if (!parseUint(p, second))
      return false;
  }
  skipSpaces(p);
  if (*p != '\0')
    return false;

  if (year < 2000 || year > 2099)
    return false;
  if (month < 1 || month > 12)
    return false;
  if (day < 1 || day > daysInMonth((uint16_t)year, (uint8_t)month))
    return false;
  if (hour > 23 || minute > 59 || second > 59)
    return false;

  t.year = (uint16_t)year;
  t.month = (uint8_t)month;
  t.day = (uint8_t)day;
  t.hour = (uint8_t)hour;
  t.minute = (uint8_t)minute;
  t.second = (uint8_t)second;
  t.weekday = weekdayFor(t.year, t.month, t.day);
  t.vl = false;
  return true;
}

// "2026-12-16" -- date only, for setting the date without touching
// the time of day.
static bool parseDate(const char *line, uint16_t &year, uint8_t &month,
                      uint8_t &day)
{
  const char *p = line;
  long y, m, d;
  skipSpaces(p);
  if (!parseUint(p, y) || *p++ != '-')
    return false;
  if (!parseUint(p, m) || *p++ != '-')
    return false;
  if (!parseUint(p, d))
    return false;
  skipSpaces(p);
  if (*p != '\0')
    return false;
  if (y < 2000 || y > 2099 || m < 1 || m > 12)
    return false;
  if (d < 1 || d > daysInMonth((uint16_t)y, (uint8_t)m))
    return false;
  year = (uint16_t)y;
  month = (uint8_t)m;
  day = (uint8_t)d;
  return true;
}

// "13:05:30" or "13:05" -- time of day only, for setting the time
// without touching the date.
static bool parseTimeOfDay(const char *line, uint8_t &hour, uint8_t &minute,
                           uint8_t &second)
{
  const char *p = line;
  long h, m, s = 0;
  skipSpaces(p);
  if (!parseUint(p, h) || *p++ != ':')
    return false;
  if (!parseUint(p, m))
    return false;
  if (*p == ':')
  {
    p++;
    if (!parseUint(p, s))
      return false;
  }
  skipSpaces(p);
  if (*p != '\0')
    return false;
  if (h > 23 || m > 59 || s > 59)
    return false;
  hour = (uint8_t)h;
  minute = (uint8_t)m;
  second = (uint8_t)s;
  return true;
}

// One alarm field token: a number, or '*' / '-' for "ignore this field".
static bool parseAlarmField(const char *&p, long &value, bool &enabled)
{
  skipSpaces(p);
  if (*p == '*' || *p == '-')
  {
    p++;
    enabled = false;
    value = 0;
    return true;
  }
  enabled = true;
  return parseUint(p, value);
}

// "07:30"            daily alarm
// "07:30 15"         on the 15th of the month
// "07:30 * 1"        on Mondays (0=Sun .. 6=Sat)
// "07:30 15 1"       both day and weekday must match
// "off"              disable every alarm field and the interrupt
static bool parseAlarm(const char *line, Alarm &a, bool &off)
{
  const char *p = line;
  skipSpaces(p);
  off = false;
  if (strcmp(p, "off") == 0)
  {
    off = true;
    a.minuteEn = a.hourEn = a.dayEn = a.weekdayEn = false;
    a.minute = a.hour = a.day = a.weekday = 0;
    return true;
  }

  long hour, minute, day = 0, weekday = 0;
  bool dayEn = false, weekdayEn = false;
  if (!parseUint(p, hour) || *p++ != ':')
    return false;
  if (!parseUint(p, minute))
    return false;
  skipSpaces(p);
  if (*p != '\0')
  {
    if (!parseAlarmField(p, day, dayEn))
      return false;
    skipSpaces(p);
    if (*p != '\0')
    {
      if (!parseAlarmField(p, weekday, weekdayEn))
        return false;
      skipSpaces(p);
      if (*p != '\0')
        return false;
    }
  }

  if (hour > 23 || minute > 59)
    return false;
  if (dayEn && (day < 1 || day > 31))
    return false;
  if (weekdayEn && weekday > 6)
    return false;

  a.hour = (uint8_t)hour;
  a.hourEn = true;
  a.minute = (uint8_t)minute;
  a.minuteEn = true;
  a.day = (uint8_t)day;
  a.dayEn = dayEn;
  a.weekday = (uint8_t)weekday;
  a.weekdayEn = weekdayEn;
  return true;
}

static bool writeAlarm(const Alarm &a)
{
  uint8_t r[4];
  r[0] = decToBcd(a.minute) | (a.minuteEn ? 0 : ALARM_AE);
  r[1] = decToBcd(a.hour) | (a.hourEn ? 0 : ALARM_AE);
  r[2] = decToBcd(a.day) | (a.dayEn ? 0 : ALARM_AE);
  r[3] = (a.weekday & 0x07) | (a.weekdayEn ? 0 : ALARM_AE);
  return writeRegs(REG_ALARM_MINUTE, r, sizeof(r));
}

// ------------------------------------------------------------------
// Countdown timer (registers 0x0E/0x0F)
//
// The chip timer counts down from an 8-bit binary value at one of
// four source clocks (4096 Hz, 64 Hz, 1 Hz, 1/60 Hz), sets TF at the
// end of every countdown, and reloads -- so repeating is native.
// TI_TP=1 makes /INT pulse at each expiry (pulse width depends on
// the source clock; 1/64 s for the 1 Hz and 1/60 Hz sources);
// TI_TP=0 makes /INT follow TF, staying low until TF is cleared.
// One-shot is done in software: on expiry the sketch disables TE
// (stopping the reload) but leaves TF/TIE set, so /INT stays held
// low until the timer is turned off from the menu.
//
// The 1 Hz calibration pulse is just the timer at source=1 Hz, n=1,
// repeating, in pulse mode: a 15.6 ms low pulse on /INT (module
// pin 4, already pulled up on board) every second, ready for a
// scope without probing the crystal pins or CLKOUT.
// ------------------------------------------------------------------

static bool timerArmed = false; // sketch is managing a running timer
static bool timerRepeat = true;
static bool timerCalibPulse = false;
static uint32_t timerPeriodMs = 0;
static uint32_t timerLastPollMs = 0;

static const char *timerSourceName(uint8_t td)
{
  switch (td & 0x03)
  {
  case 0:
    return "4096 Hz";
  case 1:
    return "64 Hz";
  case 2:
    return "1 Hz";
  default:
    return "1/60 Hz";
  }
}

static uint32_t timerPeriodFor(uint8_t td, uint8_t n)
{
  switch (td & 0x03)
  {
  case 0:
    return ((uint32_t)n * 1000UL) / 4096UL;
  case 1:
    return ((uint32_t)n * 1000UL) / 64UL;
  case 2:
    return (uint32_t)n * 1000UL;
  default:
    return (uint32_t)n * 60000UL;
  }
}

static void printDurationMs(uint32_t ms)
{
  if (ms < 10000UL)
  {
    Serial.print(ms);
    Serial.print(F(" ms"));
  }
  else
  {
    Serial.print(ms / 1000UL);
    if (ms % 1000UL)
    {
      Serial.print('.');
      uint32_t frac = ms % 1000UL;
      Serial.print((char)('0' + frac / 100));
      Serial.print((char)('0' + (frac / 10) % 10));
      Serial.print((char)('0' + frac % 10));
    }
    Serial.print(F(" s"));
  }
}

static bool startTimer(uint8_t td, uint8_t n, bool repeat, bool calibPulse)
{
  uint8_t control2;
  if (!readReg(REG_CONTROL2, control2))
    return false;
  // Load with the timer stopped, clear any stale TF, set the
  // interrupt mode, then enable.  AF/AIE are preserved.
  if (!writeReg(REG_TIMER_CONTROL, td & 0x03))
    return false;
  if (!writeReg(REG_TIMER, n))
    return false;
  uint8_t next = (control2 & (CTRL2_AF | CTRL2_AIE)) | CTRL2_TIE |
                 (repeat ? CTRL2_TI_TP : 0);
  if (!writeReg(REG_CONTROL2, next))
    return false;
  if (!writeReg(REG_TIMER_CONTROL, 0x80 | (td & 0x03)))
    return false;
  timerArmed = true;
  timerRepeat = repeat;
  timerCalibPulse = calibPulse;
  timerPeriodMs = timerPeriodFor(td, n);
  return true;
}

static bool stopTimer()
{
  uint8_t control2;
  if (!readReg(REG_CONTROL2, control2))
    return false;
  // TE=0 and TD=1/60 Hz for power saving, per the data sheet.
  if (!writeReg(REG_TIMER_CONTROL, 0x03))
    return false;
  uint8_t next = control2 & (CTRL2_AF | CTRL2_AIE); // clear TF/TIE/TI_TP
  if (!writeReg(REG_CONTROL2, next))
    return false;
  timerArmed = false;
  timerCalibPulse = false;
  return true;
}

static void showTimer()
{
  uint8_t timerControl, count, control2;
  if (!readReg(REG_TIMER_CONTROL, timerControl) ||
      !readReg(REG_TIMER, count) ||
      !readReg(REG_CONTROL2, control2))
  {
    i2cError();
    return;
  }
  uint8_t td = timerControl & 0x03;
  Serial.print(F("Timer: "));
  Serial.print((timerControl & 0x80) ? F("enabled") : F("disabled"));
  Serial.print(F(", source "));
  Serial.print(timerSourceName(td));
  Serial.print(F(", count remaining "));
  Serial.print(count);
  Serial.print(F(" ("));
  printDurationMs(timerPeriodFor(td, count));
  Serial.println(F(")"));
  Serial.print(F("  TF "));
  Serial.print((control2 & CTRL2_TF) ? F("SET") : F("clear"));
  Serial.print(F(", TIE "));
  Serial.print((control2 & CTRL2_TIE) ? F("on") : F("off"));
  Serial.print(F(", /INT mode "));
  Serial.print((control2 & CTRL2_TI_TP) ? F("pulse (TI_TP=1)")
                                        : F("follows TF (TI_TP=0)"));
  Serial.print(F(", /INT pin "));
  Serial.println(digitalRead(INT_PIN) == LOW ? F("LOW (asserted)")
                                             : F("high (idle)"));
  if (timerArmed)
  {
    Serial.print(F("  Sketch mode: "));
    if (timerCalibPulse)
      Serial.println(F("1 Hz calibration pulse on /INT"));
    else if (timerRepeat)
      Serial.println(F("repeating"));
    else
      Serial.println(F("one-shot"));
  }
}

static void announceTimer(const __FlashStringHelper *msg)
{
  Serial.println();
  Serial.println(msg);
  Serial.print(F("> "));
}

// Poll TF so expiries are announced and one-shot timers stop.
static void pollTimer()
{
  if (!timerArmed || timerCalibPulse)
    return;
  uint32_t now = millis();
  if ((uint32_t)(now - timerLastPollMs) < 50)
    return;
  timerLastPollMs = now;
  uint8_t control2;
  if (!readReg(REG_CONTROL2, control2))
    return;
  if (!(control2 & CTRL2_TF))
    return;
  if (timerRepeat)
  {
    // Clear TF for the next period, preserving everything else.
    uint8_t next = control2 & (CTRL2_TI_TP | CTRL2_AF | CTRL2_AIE | CTRL2_TIE);
    writeReg(REG_CONTROL2, next);
    if (timerPeriodMs >= 1000)
    {
      announceTimer(F("*** Timer expired (repeating; /INT pulsed). "
                      "Timer options -> Stop timer stops it. ***"));
    }
  }
  else
  {
    // One-shot: stop the reload, leave TF/TIE set so /INT stays low.
    writeReg(REG_TIMER_CONTROL, 0x03);
    timerArmed = false;
    announceTimer(F("*** Timer expired (one-shot; /INT held LOW). "
                    "Timer options -> Stop timer releases it. ***"));
  }
}

static bool wordEquals(const char *p, const char *word)
{
  while (*word)
  {
    char a = *p++, b = *word++;
    if (a >= 'A' && a <= 'Z')
      a = (char)(a - 'A' + 'a');
    if (a != b)
      return false;
  }
  return *p == '\0' || *p == ' ' || *p == '\t';
}

// Parse "<duration> [repeat|once]", "raw <td> <n> [repeat|once]",
// "1hz", or "off".  Durations: 500ms, 0.5, 90, 1.5m, 2h (default s).
static void handleTimerCommand(const char *line)
{
  const char *p = line;
  skipSpaces(p);
  if (wordEquals(p, "off"))
  {
    if (!stopTimer())
      i2cError();
    else
      Serial.println(F("Timer off; /INT released."));
    return;
  }
  if (wordEquals(p, "1hz"))
  {
    if (!startTimer(2, 1, true, true))
    {
      i2cError();
      return;
    }
    Serial.println(F("1 Hz calibration pulse on /INT (module pin 4): "
                     "15.6 ms low pulse every second. "
                     "Scope that pin; Timer options -> Stop timer stops it."));
    return;
  }
  bool repeat = true;
  uint8_t td, n;
  if (wordEquals(p, "raw"))
  {
    p += 3;
    long tdValue, nValue;
    skipSpaces(p);
    if (!parseUint(p, tdValue))
    {
      Serial.println(F("Usage: raw <td 0-3> <n 1-255> [repeat|once]"));
      return;
    }
    skipSpaces(p);
    if (!parseUint(p, nValue) || tdValue > 3 || nValue < 1 || nValue > 255)
    {
      Serial.println(F("Usage: raw <td 0-3> <n 1-255> [repeat|once]"));
      return;
    }
    td = (uint8_t)tdValue;
    n = (uint8_t)nValue;
  }
  else
  {
    long whole;
    if (!parseUint(p, whole))
    {
      Serial.println(F("Usage: <duration> [repeat|once], raw <td> <n>, 1hz, or off. "
                       "Durations like 500ms, 0.5, 90, 1.5m, 2h."));
      return;
    }
    long fracThousandths = 0;
    if (*p == '.')
    {
      p++;
      long scale = 100;
      bool any = false;
      while (*p >= '0' && *p <= '9')
      {
        if (scale > 0)
        {
          fracThousandths += (*p - '0') * scale;
          scale /= 10;
        }
        p++;
        any = true;
      }
      if (!any)
      {
        Serial.println(F("Bad duration."));
        return;
      }
    }
    uint32_t unitMs = 1000; // default seconds
    if (wordEquals(p, "ms"))
    {
      unitMs = 1;
      p += 2;
    }
    else if (*p == 's')
    {
      unitMs = 1000;
      p++;
    }
    else if (*p == 'm')
    {
      unitMs = 60000;
      p++;
    }
    else if (*p == 'h')
    {
      unitMs = 3600000UL;
      p++;
    }
    uint32_t durationMs = (uint32_t)whole * unitMs +
                          (uint32_t)fracThousandths * unitMs / 1000UL;
    if (durationMs == 0)
    {
      Serial.println(F("Duration must be above zero."));
      return;
    }
    // Finest source clock whose 8-bit count can hold the duration.
    if (durationMs <= 62)
    {
      td = 0;
      n = (uint8_t)((durationMs * 4096UL + 500) / 1000UL);
    }
    else if (durationMs <= 3984)
    {
      td = 1;
      n = (uint8_t)((durationMs * 64UL + 500) / 1000UL);
    }
    else if (durationMs <= 255000UL)
    {
      td = 2;
      n = (uint8_t)((durationMs + 500) / 1000UL);
    }
    else if (durationMs <= 15300000UL)
    {
      td = 3;
      n = (uint8_t)((durationMs + 30000UL) / 60000UL);
    }
    else
    {
      Serial.println(F("Too long: the timer tops out at 255 minutes (4.25 h)."));
      return;
    }
    if (n == 0)
      n = 1;
  }
  skipSpaces(p);
  if (wordEquals(p, "once"))
    repeat = false;
  else if (wordEquals(p, "repeat") || *p == '\0')
    repeat = true;
  else
  {
    Serial.println(F("Say repeat or once (default repeat)."));
    return;
  }

  if (!startTimer(td, n, repeat, false))
  {
    i2cError();
    return;
  }
  Serial.print(F("Timer started: "));
  printDurationMs(timerPeriodMs);
  Serial.print(F(" period (source "));
  Serial.print(timerSourceName(td));
  Serial.print(F(", count "));
  Serial.print(n);
  Serial.print(F("), "));
  Serial.println(repeat ? F("repeating, /INT pulses each expiry.")
                        : F("one-shot, /INT held low at expiry."));
}

// ------------------------------------------------------------------
// Calibrate: measure RTC drift against millis()
//
// Sync to a seconds-register tick, then count RTC second ticks
// against elapsed millis().  Drift in ppm is
//   (rtc_ms - real_ms) / real_ms * 1e6
// so 1 s of drift over 1000 s (16.7 minutes) is 1000 ppm, which is
// 32.768 Hz at the 32.768 kHz crystal.  Resolution improves with run
// length: tick detection is good to a few ms, so ~1000 s gets near
// 1 ppm resolution.
//
// The reference is the limit, not the method.  An Uno/Nano millis()
// runs from a ceramic resonator at about +/-0.5% (+/-5000 ppm), so
// calibrating against one dials the RTC to match that resonator,
// not true time.  The same measurement against an ESP32 crystal
// (+/-10 ppm class) or an NTP-synced clock is what lets the trimmer
// capacitor be set to within a few ppm.
// ------------------------------------------------------------------

static void clearScreen();

static bool calibrating = false;
static bool calibSynced = false;
static int8_t calibLastSecond = -1;
static uint32_t calibStartMs = 0;
static uint32_t calibLastPollMs = 0;
static uint32_t calibTicks = 0;

// Print a signed fixed-point value: scaled = value * 10^decimals.
static void printSignedScaled(int64_t scaled, uint8_t decimals)
{
  if (scaled < 0)
  {
    Serial.print('-');
    scaled = -scaled;
  }
  else
  {
    Serial.print('+');
  }
  int64_t divisor = 1;
  for (uint8_t i = 0; i < decimals; i++)
    divisor *= 10;
  Serial.print((long)(scaled / divisor));
  if (decimals > 0)
  {
    Serial.print('.');
    int64_t frac = scaled % divisor;
    for (int64_t place = divisor / 10; place > 0; place /= 10)
    {
      Serial.print((char)('0' + (frac / place) % 10));
    }
  }
}

// Drift in tenths of a ppm; positive means the RTC runs fast.
static int64_t calibDriftPpm10(uint32_t elapsedMs)
{
  int64_t diffMs = (int64_t)calibTicks * 1000 - (int64_t)elapsedMs;
  return diffMs * 10000000LL / (int64_t)elapsedMs;
}

static void drawCalibrate(uint32_t elapsedMs)
{
  clearScreen();
  Serial.println(F("Calibrating... press any key to stop."));
  Serial.println(F("Reference: millis() -- only as accurate as this "
                   "board's clock (Uno resonator ~+/-5000 ppm; "
                   "ESP32/NTP for true ppm)."));
  Serial.println();
  Serial.print(F("Elapsed (millis): "));
  Serial.print(elapsedMs / 1000);
  Serial.println(F(" s"));
  Serial.print(F("RTC second ticks: "));
  Serial.println(calibTicks);
  if (calibTicks == 0 || elapsedMs == 0)
    return;
  int64_t ppm10 = calibDriftPpm10(elapsedMs);
  Serial.print(F("Drift:            "));
  printSignedScaled(ppm10, 1);
  Serial.println(F(" ppm (positive = RTC fast)"));
  Serial.print(F("Crystal offset:   "));
  printSignedScaled(ppm10 * 32768 / 100000, 2); // Hz x100
  Serial.println(F(" Hz at 32.768 kHz"));
  Serial.print(F("Rate error:       "));
  printSignedScaled(ppm10 * 864 / 10000, 1); // seconds/day x10
  Serial.println(F(" s/day"));
  Serial.print(F("Resolution:       ~"));
  Serial.print(5000000UL / elapsedMs); // ~5 ms tick-detection uncertainty
  Serial.println(F(" ppm at this run length"));
  Serial.println();
  if (ppm10 > 0)
  {
    Serial.println(F("RTC fast: increase trimmer capacitance to slow it."));
  }
  else if (ppm10 < 0)
  {
    Serial.println(F("RTC slow: decrease trimmer capacitance to speed it."));
  }
}

static void startCalibrate()
{
  calibrating = true;
  calibSynced = false;
  calibLastSecond = -1;
  calibTicks = 0;
  calibLastPollMs = 0;
  clearScreen();
  Serial.println(F("Calibrating... press any key to stop."));
  Serial.println(F("Waiting for the next RTC second tick to sync..."));
}

static void stopCalibrate()
{
  calibrating = false;
  if (!calibSynced || calibTicks == 0)
  {
    Serial.println(F("Calibration stopped before a measurement "
                     "could be made."));
    return;
  }
  uint32_t elapsedMs = millis() - calibStartMs;
  Serial.println(F("Calibration summary:"));
  Serial.print(F("  Ran "));
  Serial.print(elapsedMs / 1000);
  Serial.print(F(" s (millis) for "));
  Serial.print(calibTicks);
  Serial.println(F(" RTC seconds."));
  Serial.print(F("  Drift "));
  printSignedScaled(calibDriftPpm10(elapsedMs), 1);
  Serial.println(F(" ppm relative to millis() on this board."));
}

static void pollCalibrate()
{
  if (!calibrating)
    return;
  uint32_t now = millis();
  if ((uint32_t)(now - calibLastPollMs) < 5)
    return; // poll every 5 ms
  calibLastPollMs = now;
  uint8_t raw;
  if (!readReg(REG_SECONDS, raw))
  {
    calibrating = false;
    i2cError();
    Serial.println(F("Calibration aborted."));
    return;
  }
  int8_t second = (int8_t)bcdToDec(raw & 0x7F);
  if (calibLastSecond < 0)
  {
    calibLastSecond = second; // baseline; wait for it to change
    return;
  }
  if (second == calibLastSecond)
    return;
  calibLastSecond = second;
  if (!calibSynced)
  {
    calibSynced = true;
    calibStartMs = now;
    calibTicks = 0;
    drawCalibrate(0);
    return;
  }
  calibTicks++;
  drawCalibrate(now - calibStartMs);
}

// ------------------------------------------------------------------
// Menu
// ------------------------------------------------------------------

enum Mode : uint8_t
{
  MODE_MENU,
  MODE_SET_DATETIME,
  MODE_SET_DATE,
  MODE_SET_TIME_ONLY,
  MODE_SET_ALARM,
  MODE_SET_CLKOUT,
  MODE_SET_TIMER,
  MODE_BATTERY_MINUTES,   // guided battery-alarm test: ask how long
  MODE_BATTERY_WAIT,      // ...wires pulled, watching /INT
  MODE_BATTERY_RECONNECT  // ...asserted/timeout, waiting for reconnect
};
static Mode mode = MODE_MENU;

// Which menu page is showing: the main menu or one of its submenus.
enum MenuPage : uint8_t
{
  PAGE_MAIN,
  PAGE_TIME,
  PAGE_ALARM,
  PAGE_TIMER,
  PAGE_CALIBRATE
};
static MenuPage page = PAGE_MAIN;
static bool watching = false;
static uint32_t lastWatchPrint = 0;
static int lastIntLevel = HIGH;

// The Uno's built-in LED (D13) mirrors /INT so an assertion is visible
// without a terminal: solid while /INT is held low (alarm, one-shot
// timer), flashing for the 1 Hz calibration pulse.  An ISR on D2
// catches pulses too short for loop() polling to see reliably (the
// calibration pulse is only 15.6 ms, fast timer pulses far less);
// updateLed() then stretches each flash to about 120 ms so it is
// actually visible.
static volatile bool intAsserted = false;
static volatile bool intSeen = false;
static volatile uint32_t intAssertedAt = 0;
static bool ledOn = false;

static void intIsr()
{
  if (digitalRead(INT_PIN) == LOW)
  {
    intAsserted = true;
    intSeen = true;
    intAssertedAt = millis();
  }
  else
  {
    intAsserted = false;
  }
}

static void updateLed()
{
  bool want = intAsserted ||
              (intSeen && (uint32_t)(millis() - intAssertedAt) < 120);
  if (want != ledOn)
  {
    ledOn = want;
    digitalWrite(LED_BUILTIN, ledOn ? HIGH : LOW);
  }
}

// ANSI escape: clear the screen and move the cursor home.  The
// PlatformIO serial monitor passes these through to the terminal.
static void clearScreen()
{
  Serial.print(F("\x1B[2J\x1B[3J\x1B[H"));
}

static void printPrompt()
{
  Serial.print(F("> "));
}

static void printMenuHeader(const __FlashStringHelper *title)
{
  Serial.println();
  Serial.print(F("PCF8563 RTC test menu"));
  if (title != nullptr)
  {
    Serial.print(F(" - "));
    Serial.print(title);
  }
  // Once the time has been set (VL clear), show it on the title line.
  DateTime now;
  if (readTime(now) && !now.vl)
  {
    Serial.print(F("  "));
    printTime(now, false);
  }
  // An "A" after the time when an alarm is armed: at least one alarm
  // field enabled and AIE on, so a match will drive /INT.
  Alarm a;
  uint8_t control2;
  if (readAlarm(a, control2) && anyAlarmFieldEnabled(a) &&
      (control2 & CTRL2_AIE))
  {
    Serial.print(F("  A"));
  }
  Serial.println();
}

static void printMenu()
{
  switch (page)
  {
  case PAGE_MAIN:
    printMenuHeader(nullptr);
    Serial.println(F("  1  Time options"));
    Serial.println(F("  2  Alarm options"));
    Serial.println(F("  3  Timer options"));
    Serial.println(F("  4  Calibrate options"));
    Serial.println(F("  5  Battery alarm test (guided)"));
    Serial.println(F("  r  Dump all registers"));
    Serial.println(F("  ?  This menu"));
    break;
  case PAGE_TIME:
    printMenuHeader(F("Time options"));
    Serial.println(F("  1  Show time"));
    Serial.println(F("  2  Set the date and time  (YYYY-MM-DD HH:MM[:SS])"));
    Serial.println(F("  3  Set the date           (YYYY-MM-DD)"));
    Serial.println(F("  4  Set the time           (HH:MM:SS)"));
    Serial.println(F("  w  Watch time             (refreshes each second, any key stops)"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
    break;
  case PAGE_ALARM:
    printMenuHeader(F("Alarm options"));
    Serial.println(F("  1  Show alarm"));
    Serial.println(F("  2  Set alarm       (HH:MM [day|*] [weekday|*], or off)"));
    Serial.println(F("  3  Enable alarm    (clear AF, AIE=1: /INT on match)"));
    Serial.println(F("  4  Disable alarm   (AIE=0, clear AF; setting kept)"));
    Serial.println(F("  5  Clear alarm flag AF (release /INT)"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
    break;
  case PAGE_TIMER:
    printMenuHeader(F("Timer options"));
    Serial.println(F("  1  Set timer       (90, 1.5m repeat, 5 once, raw, off)"));
    Serial.println(F("  2  Show timer"));
    Serial.println(F("  3  Stop timer"));
    Serial.println(F("  4  1 Hz pulse      (/INT calibration pulse, toggles)"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
    break;
  case PAGE_CALIBRATE:
    printMenuHeader(F("Calibrate options"));
    Serial.println(F("  1  Calibrate drift (vs millis(), any key stops)"));
    Serial.println(F("  2  1 Hz pulse      (/INT calibration pulse, toggles)"));
    Serial.println(F("  3  Set CLKOUT      (off, 32768, 1024, 32, or 1 Hz)"));
    Serial.println(F("  4  Show CLKOUT"));
    Serial.println(F("  b  Back"));
    Serial.println(F("  ?  This menu"));
    break;
  }
  printPrompt();
}

static void gotoPage(MenuPage newPage)
{
  page = newPage;
  clearScreen();
  printMenu();
}

static void toggleCalibPulse()
{
  if (timerCalibPulse)
  {
    if (!stopTimer())
      i2cError();
    else
      Serial.println(F("1 Hz /INT pulse off."));
  }
  else
  {
    handleTimerCommand("1hz");
  }
}


// ------------------------------------------------------------------
// Guided battery-alarm test
//
// Proves the RTC, running on its backup battery with VDD removed,
// still asserts /INT when the alarm matches.  The host side needs
// only a pull-up on /INT (D2's internal pull-up to the Uno's 5 V
// does nicely, and is a separate supply from the coin cell, so the
// pull-up current never touches the battery).
// ------------------------------------------------------------------

static uint32_t battStartMs = 0;
static uint32_t battExpectedMs = 0; // until the alarm minute
static uint32_t battLastReportMs = 0;
static bool battAsserted = false;
static bool battCancelled = false;
static uint32_t battAssertedAfterMs = 0;

static void startBatteryTestPrompt()
{
  DateTime now;
  if (!readTime(now))
  {
    i2cError();
    printPrompt();
    return;
  }
  if (now.vl)
  {
    Serial.println(F("VL is set: set the date and time first "
                     "(Time options), then run this test."));
    printPrompt();
    return;
  }
  Serial.println(F("Battery alarm test: the sketch sets an alarm a few "
                   "minutes out, you pull the module's VDD (and SDA/SCL), "
                   "and we watch /INT.  The RTC runs on its backup "
                   "battery; D2's internal pull-up to the Uno's 5 V is "
                   "what /INT pulls against."));
  Serial.println(F("Minutes until the alarm, 1-10 (blank cancels):"));
  mode = MODE_BATTERY_MINUTES;
  printPrompt();
}

static void handleBatteryMinutesLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] == '\0')
  {
    Serial.println(F("Cancelled."));
    printPrompt();
    return;
  }
  const char *p = line;
  long minutes;
  skipSpaces(p);
  if (!parseUint(p, minutes) || minutes < 1 || minutes > 10)
  {
    Serial.println(F("Enter a whole number of minutes, 1-10."));
    printPrompt();
    return;
  }
  DateTime now;
  if (!readTime(now) || now.vl)
  {
    i2cError();
    printPrompt();
    return;
  }
  // Alarm fires at second 00 of the target minute.
  long total = (long)now.hour * 60 + now.minute + minutes;
  uint8_t alarmHour = (uint8_t)((total / 60) % 24);
  uint8_t alarmMinute = (uint8_t)(total % 60);
  long dayOffset = total / (24 * 60);
  Alarm a;
  a.minute = alarmMinute;
  a.minuteEn = true;
  a.hour = alarmHour;
  a.hourEn = true;
  a.weekday = 0;
  a.weekdayEn = false;
  a.dayEn = dayOffset > 0;
  a.day = now.day;
  uint16_t year = now.year;
  uint8_t month = now.month;
  while (dayOffset-- > 0)
  {
    a.day++;
    if (a.day > daysInMonth(year, month))
    {
      a.day = 1;
      if (++month > 12)
      {
        month = 1;
        year++;
      }
    }
  }
  if (!writeAlarm(a) || !updateControl2(true, 1))
  {
    i2cError();
    printPrompt();
    return;
  }
  battStartMs = millis();
  battLastReportMs = battStartMs;
  battExpectedMs = (uint32_t)(minutes * 60 - now.second) * 1000UL;
  battAsserted = false;
  battCancelled = false;
  Serial.print(F("Alarm set for "));
  print2(alarmHour);
  Serial.print(':');
  print2(alarmMinute);
  Serial.println(F(" (AF cleared, AIE on).  Now:"));
  Serial.println(F("  1. Keep GND, /INT->D2 and the backup battery "
                   "connected."));
  Serial.println(F("  2. Disconnect VDD (module pin 6) from the Uno 5 V."));
  Serial.println(F("  3. Disconnect SDA (A4) and SCL (A5) too, so there "
                   "is no phantom power through the I2C pull-ups."));
  Serial.println(F("The RTC is now on battery alone and will not answer "
                   "I2C.  Watching /INT; the built-in LED lights when it "
                   "asserts.  Type q then Enter to cancel."));
  mode = MODE_BATTERY_WAIT;
  printPrompt();
}

static void batteryReconnectPrompt()
{
  Serial.println(F("Reconnect VDD (pin 6), SDA (A4) and SCL (A5), "
                   "then press Enter to verify (q quits)."));
  mode = MODE_BATTERY_RECONNECT;
  printPrompt();
}

// Called from loop() while the guided test is waiting on /INT.
static void pollBatteryTest()
{
  if (mode != MODE_BATTERY_WAIT)
    return;
  uint32_t now = millis();
  if (digitalRead(INT_PIN) == LOW)
  {
    battAsserted = true;
    battAssertedAfterMs = now - battStartMs;
    Serial.println();
    Serial.print(F("*** /INT asserted after "));
    Serial.print(battAssertedAfterMs / 1000);
    Serial.println(F(" s, with the RTC on battery power. ***"));
    batteryReconnectPrompt();
    return;
  }
  if ((uint32_t)(now - battStartMs) > battExpectedMs + 60000UL)
  {
    Serial.println();
    Serial.println(F("*** No /INT assertion 60 s past the alarm minute. ***"));
    batteryReconnectPrompt();
    return;
  }
  if ((uint32_t)(now - battLastReportMs) >= 10000UL)
  {
    battLastReportMs = now;
    long remaining =
        (long)((battExpectedMs - (now - battStartMs)) / 1000);
    Serial.print(F("Waiting for /INT... about "));
    Serial.print(remaining > 0 ? remaining : 0);
    Serial.println(F(" s to the alarm minute."));
    printPrompt();
  }
}

static void handleBatteryWaitLine(const char *line)
{
  if (line[0] == 'q' || line[0] == 'Q')
  {
    battCancelled = true;
    Serial.println(F("Test cancelled."));
    batteryReconnectPrompt();
  }
  else
  {
    Serial.println(F("Still watching /INT (q then Enter cancels)."));
    printPrompt();
  }
}

static void handleBatteryReconnectLine(const char *line)
{
  if (line[0] == 'q' || line[0] == 'Q')
  {
    mode = MODE_MENU;
    Serial.println(F("Test abandoned; AF may still be set "
                     "(Alarm options clears it)."));
    printMenu();
    return;
  }
  DateTime now;
  uint8_t control2;
  if (!readTime(now) || !readReg(REG_CONTROL2, control2))
  {
    Serial.println(F("RTC still not answering on I2C.  Check VDD, "
                     "SDA and SCL are reconnected, then press Enter "
                     "again (q quits)."));
    printPrompt();
    return;
  }
  bool af = (control2 & CTRL2_AF) != 0;
  Serial.print(F("RTC back on I2C.  Clock reads "));
  printTime(now);
  Serial.print(F("AF="));
  Serial.print(af ? F("SET") : F("clear"));
  Serial.print(F(", VL="));
  Serial.println(now.vl ? F("1") : F("0"));
  updateControl2(true, -1); // clear AF, release /INT
  if (battCancelled)
    Serial.println(F("Verdict: cancelled, no result."));
  else if (battAsserted && af && !now.vl)
    Serial.println(F("Verdict: PASS -- alarm asserted /INT on battery "
                     "power, AF latched, clock kept time (VL clear)."));
  else if (battAsserted && af)
    Serial.println(F("Verdict: /INT asserted and AF latched, but VL "
                     "is set -- the battery did not hold the supply "
                     "cleanly.  Check V_BATT and the switch-over."));
  else if (battAsserted)
    Serial.println(F("Verdict: /INT asserted but AF is clear -- "
                     "something else pulled the pin down."));
  else
    Serial.println(F("Verdict: FAIL -- no /INT assertion.  Check the "
                     "battery on V_BATT, GND, and /INT->D2 wiring."));
  mode = MODE_MENU;
  printMenu();
}

// Returns true if the command was handled (prompt already printed or
// a submenu/prompt entered); false to fall through to the shared
// ?, b, blank and unknown handling.
static bool handlePageCommand(char cmd)
{
  switch (page)
  {
  case PAGE_MAIN:
    switch (cmd)
    {
    case '1':
      gotoPage(PAGE_TIME);
      return true;
    case '2':
      gotoPage(PAGE_ALARM);
      return true;
    case '3':
      gotoPage(PAGE_TIMER);
      return true;
    case '4':
      gotoPage(PAGE_CALIBRATE);
      return true;
    case '5':
      startBatteryTestPrompt();
      return true;
    case 'r':
      dumpRegisters();
      break;
    default:
      return false;
    }
    break;
  case PAGE_TIME:
    switch (cmd)
    {
    case '1':
    {
      DateTime now;
      if (readTime(now) && now.vl)
      {
        // Nothing meaningful to show yet: go straight to setting
        // it instead of scolding and bouncing back.
        printTime(now);
        Serial.println(F("Clock not set. Enter date/time as "
                         "YYYY-MM-DD HH:MM[:SS] (blank line cancels):"));
        mode = MODE_SET_DATETIME;
        printPrompt();
        return true;
      }
      showTime();
      break;
    }
    case '2':
      mode = MODE_SET_DATETIME;
      Serial.println(F("Enter date/time as YYYY-MM-DD HH:MM[:SS] "
                       "(blank line cancels):"));
      printPrompt();
      return true;
    case '3':
      mode = MODE_SET_DATE;
      Serial.println(F("Enter date as YYYY-MM-DD; the time of day is "
                       "kept (blank line cancels):"));
      printPrompt();
      return true;
    case '4':
      mode = MODE_SET_TIME_ONLY;
      Serial.println(F("Enter time as HH:MM:SS; the date is kept "
                       "(blank line cancels):"));
      printPrompt();
      return true;
    case 'w':
      watching = true;
      lastWatchPrint = millis() - 1000; // refresh on the next loop pass
      return true;
    default:
      return false;
    }
    break;
  case PAGE_ALARM:
    switch (cmd)
    {
    case '1':
      showAlarm();
      break;
    case '2':
      mode = MODE_SET_ALARM;
      Serial.println(F("Enter alarm as HH:MM, HH:MM DD, HH:MM * W "
                       "(W: 0=Sun..6=Sat), or off (blank cancels):"));
      printPrompt();
      return true;
    case '3':
      enableAlarm();
      break;
    case '4':
      disableAlarm();
      break;
    case '5':
      clearAlarmFlag();
      break;
    default:
      return false;
    }
    break;
  case PAGE_TIMER:
    switch (cmd)
    {
    case '1':
    case 't':
      mode = MODE_SET_TIMER;
      Serial.println(F("Enter timer: <duration> [repeat|once] "
                       "(500ms, 0.5, 90, 1.5m, 2h), "
                       "raw <td 0-3> <n 1-255>, 1hz, or off "
                       "(blank cancels):"));
      printPrompt();
      return true;
    case '2':
    case 'u':
      showTimer();
      break;
    case '3':
    case 'x':
      if (!stopTimer())
        i2cError();
      else
        Serial.println(F("Timer stopped; /INT released."));
      break;
    case '4':
    case 'p':
      toggleCalibPulse();
      break;
    default:
      return false;
    }
    break;
  case PAGE_CALIBRATE:
    switch (cmd)
    {
    case '1':
    case 'c':
      startCalibrate();
      return true;
    case '2':
    case 'p':
      toggleCalibPulse();
      break;
    case '3':
      showClkout();
      mode = MODE_SET_CLKOUT;
      Serial.println(F("Enter off, 32768, 1024, 32, or 1 (blank cancels):"));
      printPrompt();
      return true;
    case '4':
      showClkout();
      break;
    default:
      return false;
    }
    break;
  }
  printPrompt();
  return true;
}

static void handleMenuLine(const char *line)
{
  // Single-character commands; ignore anything after the first word so
  // stray spaces do not matter.
  char cmd = line[0];
  if (handlePageCommand(cmd))
    return;
  switch (cmd)
  {
  case 'b':
    if (page != PAGE_MAIN)
    {
      gotoPage(PAGE_MAIN);
      return;
    }
    break;
  case '?':
  case 'm':
  case 'h':
    clearScreen();
    printMenu();
    return;
  case '\0':
    // Bare Enter at a menu: clear and redraw (also refreshes the
    // time shown in the menu header).
    clearScreen();
    printMenu();
    return;
  default:
    Serial.print(F("Unknown command '"));
    Serial.print(cmd);
    Serial.println(F("'. Press ? for the menu."));
    break;
  }
  printPrompt();
}

static void handleSetDateTimeLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] == '\0')
  {
    Serial.println(F("Cancelled."));
  }
  else
  {
    DateTime t;
    if (!parseDateTime(line, t))
    {
      Serial.println(F("Could not parse that. Example: 2026-12-16 10:37:00 "
                       "(year 2000-2099)."));
    }
    else if (!setTime(t))
    {
      i2cError();
    }
    else
    {
      Serial.print(F("Time set to "));
      printTime(t);
      Serial.print(F("Clock now reads "));
      showTime();
      Serial.println(F("(First tick is ~0.5 s after setting, so the clock "
                       "starts about half a second behind the value typed.)"));
    }
  }
  printPrompt();
}

// Shared tail for the date-only and time-only setters: write the
// merged date/time back and report it.  The part that was kept is
// only as trustworthy as it was before, so say so if VL was set.
static void finishPartialSet(DateTime &t, bool wasVl)
{
  t.weekday = weekdayFor(t.year, t.month, t.day);
  t.vl = false;
  if (!setTime(t))
  {
    i2cError();
    return;
  }
  Serial.print(F("Clock now reads "));
  printTime(t);
  if (wasVl)
  {
    Serial.println(F("Note: VL was set, so the part you did not set "
                     "was not guaranteed. Set the date and time "
                     "together if it looks wrong."));
  }
}

static void handleSetDateLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] == '\0')
  {
    Serial.println(F("Cancelled."));
  }
  else
  {
    uint16_t year;
    uint8_t month, day;
    DateTime t;
    if (!parseDate(line, year, month, day))
    {
      Serial.println(F("Could not parse that. Example: 2026-12-16 "
                       "(year 2000-2099)."));
    }
    else if (!readTime(t))
    {
      i2cError();
    }
    else
    {
      bool wasVl = t.vl;
      t.year = year;
      t.month = month;
      t.day = day;
      finishPartialSet(t, wasVl);
    }
  }
  printPrompt();
}

static void handleSetTimeOnlyLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] == '\0')
  {
    Serial.println(F("Cancelled."));
  }
  else
  {
    uint8_t hour, minute, second;
    DateTime t;
    if (!parseTimeOfDay(line, hour, minute, second))
    {
      Serial.println(F("Could not parse that. Example: 13:05:30."));
    }
    else if (!readTime(t))
    {
      i2cError();
    }
    else
    {
      bool wasVl = t.vl;
      t.hour = hour;
      t.minute = minute;
      t.second = second;
      finishPartialSet(t, wasVl);
    }
  }
  printPrompt();
}

static void handleSetAlarmLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] == '\0')
  {
    Serial.println(F("Cancelled."));
  }
  else
  {
    Alarm a;
    bool off;
    if (!parseAlarm(line, a, off))
    {
      Serial.println(F("Could not parse that. Examples: 07:30   07:30 15   "
                       "07:30 * 1   off"));
    }
    else if (!writeAlarm(a))
    {
      i2cError();
    }
    else if (off)
    {
      updateControl2(true, 0);
      Serial.println(F("Alarm fields all disabled, AIE=0, AF cleared."));
      showAlarm();
    }
    else
    {
      // A freshly set alarm is meant to fire: clear any stale AF and
      // turn the interrupt on.  Alarm options turns it back off.
      updateControl2(true, 1);
      Serial.println(F("Alarm set and enabled (AIE=1). Note it fires when "
                       "the time *increments into* the match, so setting "
                       "it to the current minute will not fire until "
                       "tomorrow (or the next matching day)."));
      showAlarm();
    }
  }
  printPrompt();
}

static void handleSetClkoutLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] == '\0')
  {
    Serial.println(F("Cancelled."));
  }
  else
  {
    uint8_t reg;
    bool ok = true;
    if (strcmp(line, "off") == 0 || strcmp(line, "0") == 0)
    {
      // Keep the frequency selection, just clear FE.
      uint8_t current = 0;
      readReg(REG_CLKOUT, current);
      reg = current & 0x03;
    }
    else if (strcmp(line, "32768") == 0)
    {
      reg = CLKOUT_FE | 0;
    }
    else if (strcmp(line, "1024") == 0)
    {
      reg = CLKOUT_FE | 1;
    }
    else if (strcmp(line, "32") == 0)
    {
      reg = CLKOUT_FE | 2;
    }
    else if (strcmp(line, "1") == 0)
    {
      reg = CLKOUT_FE | 3;
    }
    else
    {
      ok = false;
      reg = 0;
      Serial.println(F("Enter off, 32768, 1024, 32, or 1."));
    }
    if (ok)
    {
      if (!writeReg(REG_CLKOUT, reg))
        i2cError();
      else
        showClkout();
    }
  }
  printPrompt();
}

static void handleSetTimerLine(const char *line)
{
  mode = MODE_MENU;
  if (line[0] != '\0')
    handleTimerCommand(line);
  printPrompt();
}

static void handleLine(char *line)
{
  // Trim leading and trailing spaces.
  while (*line == ' ' || *line == '\t')
    line++;
  size_t len = strlen(line);
  while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t'))
  {
    line[--len] = '\0';
  }
  switch (mode)
  {
  case MODE_MENU:
    handleMenuLine(line);
    break;
  case MODE_SET_DATETIME:
    handleSetDateTimeLine(line);
    break;
  case MODE_SET_DATE:
    handleSetDateLine(line);
    break;
  case MODE_SET_TIME_ONLY:
    handleSetTimeOnlyLine(line);
    break;
  case MODE_SET_ALARM:
    handleSetAlarmLine(line);
    break;
  case MODE_SET_CLKOUT:
    handleSetClkoutLine(line);
    break;
  case MODE_SET_TIMER:
    handleSetTimerLine(line);
    break;
  case MODE_BATTERY_MINUTES:
    handleBatteryMinutesLine(line);
    break;
  case MODE_BATTERY_WAIT:
    handleBatteryWaitLine(line);
    break;
  case MODE_BATTERY_RECONNECT:
    handleBatteryReconnectLine(line);
    break;
  }
}

// ------------------------------------------------------------------
// Arduino entry points
// ------------------------------------------------------------------

void setup()
{
  Serial.begin(115200);
  Wire.begin();
  Wire.setClock(100000); // standard-mode I2C is plenty for an RTC
  // The module already pulls /INT up with 10k; the Uno's internal
  // pull-up is just a backstop so D2 does not float if /INT is unwired.
  pinMode(INT_PIN, INPUT_PULLUP);
  lastIntLevel = digitalRead(INT_PIN);
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  intAsserted = (lastIntLevel == LOW);
  if (intAsserted)
  {
    intSeen = true;
    intAssertedAt = millis();
  }
  attachInterrupt(digitalPinToInterrupt(INT_PIN), intIsr, CHANGE);

  Serial.println();
  Serial.println(F("--- PCF8563 RTC test ---"));
  Serial.println(F("SDA->A4  SCL->A5  /INT->D2  GND->GND  VDD->5V"));

  uint8_t control1;
  if (!readReg(REG_CONTROL1, control1))
  {
    i2cError();
    Serial.println(F("Menu is still available; fix the wiring and retry."));
  }
  else
  {
    Serial.println(F("PCF8563 found at I2C address 0x51."));
    if (control1 & CTRL1_STOP)
    {
      Serial.println(F("WARNING: STOP bit is set, the clock is frozen. "
                       "Setting the date and time (Time options) clears it."));
    }
    // Deliberately do not auto-set the time here: this is a test tool,
    // and silently overwriting the clock would hide exactly the
    // battery-backup / VL behaviour we want to observe.
    showTime();
    showAlarm();
    showClkout();
  }
  printMenu();
}

void loop()
{
  updateLed();
  pollBatteryTest();

  // Watch for /INT being asserted while we sit at the menu.
  int intLevel = digitalRead(INT_PIN);
  if (intLevel == LOW && lastIntLevel == HIGH && !watching && !calibrating &&
      !timerCalibPulse && mode == MODE_MENU)
  {
    // While watching, the refreshed display shows the /INT state
    // instead, so this announcement would only be cleared away.
    // Timer expiries the sketch manages are announced by pollTimer();
    // here we identify the source from AF/TF so an alarm firing
    // during a timer run is still reported as an alarm.
    uint8_t control2 = 0;
    if (!readReg(REG_CONTROL2, control2))
    {
      // /INT asserted but the RTC does not answer on I2C: it is
      // running on its backup battery with VDD removed, and the
      // alarm/timer still fired.  The pin is the whole message.
      Serial.println();
      Serial.println(F("*** /INT asserted (LOW) -- source unknown, "
                       "RTC not answering on I2C (on backup battery?). ***"));
      printPrompt();
    }
    else if (control2 & CTRL2_AF)
    {
      Serial.println();
      Serial.println(F("*** /INT asserted (LOW) -- alarm fired. "
                       "Alarm options clears AF and releases the pin. ***"));
      printPrompt();
    }
    else if ((control2 & CTRL2_TF) && !timerArmed)
    {
      Serial.println();
      Serial.println(F("*** /INT asserted (LOW) -- timer fired. "
                       "Timer options -> Stop timer releases the pin. ***"));
      printPrompt();
    }
  }
  lastIntLevel = intLevel;

  if (watching && (uint32_t)(millis() - lastWatchPrint) >= 1000)
  {
    lastWatchPrint = millis();
    clearScreen();
    Serial.println(F("Watching... press any key to stop."));
    showTime();
    if (intLevel == LOW)
    {
      Serial.println(F("*** /INT asserted (LOW) -- alarm (or timer) fired. "
                       "Stop watching, then clear AF in Alarm options. ***"));
    }
  }

  pollCalibrate();
  pollTimer();

  // Non-blocking line input, so /INT polling above keeps running
  // while the user is typing.  Local echo is provided by the
  // PlatformIO monitor (monitor_echo = yes in platformio.ini).
  static char line[64];
  static uint8_t len = 0;
  while (Serial.available() > 0)
  {
    char c = (char)Serial.read();
    if ((watching || calibrating) && (c == '\r' || c == '\n'))
    {
      // Ignore line endings: the Enter that submitted the 'w'/'c'
      // command arrives as CR/LF after the mode has already started,
      // and must not be mistaken for the keypress that stops it.
      continue;
    }
    if (watching || calibrating)
    {
      len = 0;
      // Land back on a clean menu rather than a stale status display.
      clearScreen();
      if (watching)
      {
        watching = false;
      }
      else
      {
        stopCalibrate(); // summary stays visible above the menu
      }
      printMenu();
      // Swallow the rest of this line (usually just the Enter key).
      while (Serial.available() > 0)
        Serial.read();
      break;
    }
    if (c == '\r' || c == '\n')
    {
      if (c == '\n' && len == 0)
        continue; // second half of CRLF
      line[len] = '\0';
      len = 0;
      Serial.println();
      handleLine(line);
    }
    else if (c == 0x08 || c == 0x7F)
    { // backspace / delete
      if (len > 0)
        len--;
    }
    else if (len < sizeof(line) - 1)
    {
      line[len++] = c;
    }
    }
  }
