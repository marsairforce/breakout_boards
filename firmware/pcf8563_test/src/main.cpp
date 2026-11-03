#include <Arduino.h>
#include <Wire.h>
#include <RTClib.h>

// Instantiate the PCF8563 object
RTC_PCF8563 rtc;

void setup()
{
  // Initialize serial communication
  Serial.begin(9600);
  while (!Serial)
  {
    delay(10); // Wait for serial port to connect (mainly for native USB boards)
  }

  Serial.println("--- PCF8563 RTC Test ---");

  // Initialize I2C communication
  if (!rtc.begin())
  {
    Serial.println("Error: Could not find PCF8563 RTC chip! Check your wiring.");
    while (1)
      delay(10); // Halt execution
  }

  // Check if the RTC is running or has lost power/integrity
  if (rtc.lostPower())
  {
    Serial.println("RTC lost power, setting the time...");

    // This sets the RTC to the date & time this sketch was compiled
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));

    // Alternatively, to set a specific date and time manually:
    // rtc.adjust(DateTime(2026, 11, 2, 20, 0, 0)); // YYYY, MM, DD, HH, MM, SS
  }

  Serial.println("PCF8563 Initialized successfully.");
}

void loop()
{
  // Fetch current date and time
  DateTime now = rtc.now();

  // Print the date: YYYY/MM/DD
  Serial.print(now.year(), DEC);
  Serial.print('/');
  Serial.print(now.month(), DEC);
  Serial.print('/');
  Serial.print(now.day(), DEC);
  Serial.print(" ");

  // Print the time: HH:MM:SS
  Serial.print(now.hour(), DEC);
  Serial.print(':');
  if (now.minute() < 10)
    Serial.print('0'); // Leading zero padding
  Serial.print(now.minute(), DEC);
  Serial.print(':');
  if (now.second() < 10)
    Serial.print('0'); // Leading zero padding
  Serial.print(now.second(), DEC);
  Serial.println();

  // Wait 1 second before updating
  delay(1000);
}
