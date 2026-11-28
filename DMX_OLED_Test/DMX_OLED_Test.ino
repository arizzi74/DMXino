#include <Arduino.h>
#include <U8x8lib.h>

#if defined(OLED_GPIO_POWER) && !defined(OLED_SOFTWARE_I2C)
#define OLED_SOFTWARE_I2C
#endif

#if defined(OLED_GPIO_POWER)
constexpr uint8_t gndPin = 11;
constexpr uint8_t vccPin = 10;
constexpr uint8_t sclPin = 9;
constexpr uint8_t sdaPin = 8;
#elif defined(OLED_SOFTWARE_I2C)
constexpr uint8_t sclPin = 5;
constexpr uint8_t sdaPin = 4;
#endif

#if defined(OLED_SOFTWARE_I2C)
#if defined(OLED_SH1106)
U8X8_SH1106_128X64_NONAME_SW_I2C oled(sclPin, sdaPin, U8X8_PIN_NONE);
#else
U8X8_SSD1306_128X64_NONAME_SW_I2C oled(sclPin, sdaPin, U8X8_PIN_NONE);
#endif
#else
#include <Wire.h>
#if defined(OLED_SH1106)
U8X8_SH1106_128X64_NONAME_HW_I2C oled(U8X8_PIN_NONE);
#else
U8X8_SSD1306_128X64_NONAME_HW_I2C oled(U8X8_PIN_NONE);
#endif
#endif

constexpr unsigned long busClockHz = 100000;
constexpr unsigned long startupSettleMs = 100;
constexpr unsigned long counterIntervalMs = 1000;
unsigned long lastUpdateMs = 0;
unsigned long counter = 0;
bool scanPending = true;
bool displayReady = false;

#if defined(OLED_SOFTWARE_I2C)
constexpr unsigned int halfClockUs = 5;

void pullLow(uint8_t pin) {
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
}

bool releaseClock() {
  pinMode(sclPin, INPUT_PULLUP);
  const unsigned long start = micros();
  while (digitalRead(sclPin) == LOW) {
    if (micros() - start >= 1000) {
      return false;
    }
  }
  delayMicroseconds(halfClockUs);
  return true;
}

bool probeAddress(uint8_t address) {
  pinMode(sdaPin, INPUT_PULLUP);
  if (!releaseClock() || digitalRead(sdaPin) == LOW) {
    return false;
  }
  pullLow(sdaPin);
  delayMicroseconds(halfClockUs);
  pullLow(sclPin);

  const uint8_t addressByte = address << 1;
  for (uint8_t bit = 0x80; bit != 0; bit >>= 1) {
    if (addressByte & bit) {
      pinMode(sdaPin, INPUT_PULLUP);
    } else {
      pullLow(sdaPin);
    }
    delayMicroseconds(halfClockUs);
    if (!releaseClock()) {
      pinMode(sdaPin, INPUT_PULLUP);
      return false;
    }
    pullLow(sclPin);
  }

  pinMode(sdaPin, INPUT_PULLUP);
  delayMicroseconds(halfClockUs);
  const bool acknowledged = releaseClock() && digitalRead(sdaPin) == LOW;

  // Send STOP by releasing SDA while SCL is high.
  pullLow(sclPin);
  pullLow(sdaPin);
  delayMicroseconds(halfClockUs);
  const bool stopped = releaseClock();
  pinMode(sdaPin, INPUT_PULLUP);
  delayMicroseconds(halfClockUs);
  return acknowledged && stopped;
}
#else
bool probeAddress(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}
#endif

uint8_t scanBus() {
  uint8_t displayAddress = 0;
  for (uint8_t address = 0x08; address <= 0x77; ++address) {
    if (probeAddress(address)) {
      Serial.print(F("I2C ACK at 0x"));
      Serial.println(address, HEX);
      if (displayAddress == 0 && (address == 0x3C || address == 0x3D)) {
        displayAddress = address;
      }
    }
  }
  return displayAddress;
}

void drawCounter() {
  oled.setCursor(0, 6);
  oled.print(F("Count "));
  oled.print(counter);
  Serial.print(F("OLED counter "));
  Serial.println(counter);
}

void initializeDisplay() {
  const uint8_t address = scanBus();
  if (address == 0) {
    Serial.println(F("No OLED ACK at 0x3C or 0x3D"));
    return;
  }

  oled.setBusClock(busClockHz);
  oled.setI2CAddress(address << 1);
  oled.begin();
  oled.setFont(u8x8_font_chroma48medium8_r);
  oled.setCursor(0, 0);
  oled.print(F("DMX CONTROLLER"));
  oled.setCursor(0, 2);
  oled.print(F("OLED TEST"));
  oled.setCursor(0, 4);
  oled.print(F("SYSTEM ONLINE"));

#if defined(OLED_SH1106)
  Serial.print(F("Drawing with SH1106 at 0x"));
#else
  Serial.print(F("Drawing with SSD1306 at 0x"));
#endif
  Serial.println(address, HEX);
  drawCounter();
  lastUpdateMs = millis();
  displayReady = true;
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("DMX_OLED_Test"));
#if defined(OLED_GPIO_POWER)
  digitalWrite(gndPin, LOW);
  pinMode(gndPin, OUTPUT);
  digitalWrite(vccPin, HIGH);
  pinMode(vccPin, OUTPUT);
  Serial.print(F("OLED power on VCC D"));
  Serial.print(vccPin);
  Serial.print(F(", GND D"));
  Serial.println(gndPin);
#endif
#if defined(OLED_SOFTWARE_I2C)
  Serial.print(F("Software I2C on SCL D"));
  Serial.print(sclPin);
  Serial.print(F(", SDA D"));
  Serial.println(sdaPin);
#else
  Serial.println(F("Hardware I2C on SCL A5, SDA A4"));
  Wire.begin();
  Wire.setClock(busClockHz);
  Wire.setWireTimeout(2500, true);
#endif
  lastUpdateMs = millis();
}

void loop() {
  const unsigned long now = millis();
  if (scanPending && now - lastUpdateMs >= startupSettleMs) {
    scanPending = false;
    initializeDisplay();
    return;
  }

  if (displayReady && now - lastUpdateMs >= counterIntervalMs) {
    lastUpdateMs = now;
    ++counter;
    drawCounter();
  }
}
