#include <Arduino.h>
#include <U8x8lib.h>

namespace {

constexpr unsigned long statusTimeoutMs = 5000;
constexpr unsigned long oledPowerSettleMs = 100;
constexpr uint8_t lineCapacity = 96;
constexpr uint8_t oledGround = 11;
constexpr uint8_t oledPower = 10;
constexpr uint8_t oledScl = 9;
constexpr uint8_t oledSda = 8;
U8X8_SSD1306_128X64_NONAME_SW_I2C oled(oledScl, oledSda, U8X8_PIN_NONE);

enum class Mode : uint8_t { Setup, Station };
enum class Link : uint8_t { Starting, Online, Offline };

struct Status {
  char ip[16];
  char code[7];
  Mode mode;
  bool wifi;
  bool dmx;
  uint8_t clients;
};

Status status{};
unsigned long lastStatusMs;
unsigned long oledPowerOnMs;
Link link = Link::Starting;
bool oledReady;
bool oledScanPending = true;
bool renderPending;
char lineBuffer[lineCapacity];
char setupKey[64];
uint8_t lineLength;
bool discardLine;

bool parseByte(const char *value, uint8_t &result) {
  uint16_t number = 0;
  uint8_t digits = 0;
  while (*value >= '0' && *value <= '9' && digits < 3) {
    number = number * 10 + (*value++ - '0');
    ++digits;
  }
  if (!digits || *value || number > 255) {
    return false;
  }
  result = number;
  return true;
}

bool validIp(const char *value) {
  for (uint8_t octet = 0; octet < 4; ++octet) {
    uint16_t number = 0;
    uint8_t digits = 0;
    while (*value >= '0' && *value <= '9' && digits < 3) {
      number = number * 10 + (*value++ - '0');
      ++digits;
    }
    if (!digits || number > 255 || *value != (octet == 3 ? '\0' : '.')) {
      return false;
    }
    ++value;
  }
  return true;
}

bool validCode(const char *value) {
  if (!*value) {
    return true;
  }
  for (uint8_t i = 0; i < 6; ++i) {
    if (*value < '0' || *value > '9') {
      return false;
    }
    ++value;
  }
  return !*value;
}

bool parseFlag(const char *value, bool &result) {
  if ((*value != '0' && *value != '1') || value[1]) {
    return false;
  }
  result = *value == '1';
  return true;
}

bool parseStatus(char *line, Status &next) {
  static const char prefix[] PROGMEM = "STATUS|";
  if (strncmp_P(line, prefix, sizeof(prefix) - 1) != 0) {
    return false;
  }

  uint8_t seen = 0;
  char *field = line + sizeof(prefix) - 1;
  while (field) {
    char *following = strchr(field, '|');
    if (following) {
      *following++ = '\0';
    }
    char *value = strchr(field, '=');
    if (!value) {
      return false;
    }
    *value++ = '\0';
    uint8_t bit;
    if (strcmp_P(field, PSTR("V")) == 0 && strcmp_P(value, PSTR("1")) == 0) {
      bit = 1 << 0;
    } else if (strcmp_P(field, PSTR("MODE")) == 0) {
      bit = 1 << 1;
      if (strcmp_P(value, PSTR("AP")) == 0) {
        next.mode = Mode::Setup;
      } else if (strcmp_P(value, PSTR("STA")) == 0) {
        next.mode = Mode::Station;
      } else {
        return false;
      }
    } else if (strcmp_P(field, PSTR("IP")) == 0 && validIp(value)) {
      bit = 1 << 2;
      strcpy(next.ip, value);
    } else if (strcmp_P(field, PSTR("CODE")) == 0 && validCode(value)) {
      bit = 1 << 3;
      strcpy(next.code, value);
    } else if (strcmp_P(field, PSTR("WIFI")) == 0 && parseFlag(value, next.wifi)) {
      bit = 1 << 4;
    } else if (strcmp_P(field, PSTR("DMX")) == 0 && parseFlag(value, next.dmx)) {
      bit = 1 << 5;
    } else if (strcmp_P(field, PSTR("CLIENTS")) == 0 && parseByte(value, next.clients)) {
      bit = 1 << 6;
    } else {
      return false;
    }
    if (seen & bit) {
      return false;
    }
    seen |= bit;
    field = following;
  }
  return seen == 0x7f;
}

void receiveStatus();

void printRow(uint8_t row, const __FlashStringHelper *text) {
  oled.setCursor(0, row);
  oled.print(text);
  receiveStatus();
}

void clearRows() {
  for (uint8_t row = 0; row < 8; ++row) {
    oled.clearLine(row);
    receiveStatus();
  }
}

void renderStatus(const Status snapshot) {
  clearRows();
  if (snapshot.mode == Mode::Setup) {
    printRow(0, F("SETUP MODE"));
    printRow(1, F("DMX-SETUP"));
    oled.drawString(0, 2, snapshot.ip);
    if (setupKey[0]) {
      char key[sizeof(setupKey)];
      strcpy(key, setupKey);
      printRow(3, F("WI-FI KEY"));
      const uint8_t length = strlen(key);
      for (uint8_t offset = 0; offset < length; offset += 16) {
        char row[17]{};
        strncpy(row, key + offset, sizeof(row) - 1);
        oled.drawString(0, 4 + offset / 16, row);
        receiveStatus();
      }
    }
  } else if (!snapshot.wifi) {
    printRow(0, F("WI-FI OFFLINE"));
    printRow(2, snapshot.dmx ? F("DMX ACTIVE") : F("DMX INACTIVE"));
  } else {
    printRow(0, snapshot.dmx ? F("DMX ONLINE") : F("DMX INACTIVE"));
    if (snapshot.clients) {
      printRow(4, F("REMOTE CONNECTED"));
      printRow(6, F("512 CHANNELS"));
    } else {
      oled.drawString(0, 2, snapshot.ip);
      receiveStatus();
      if (snapshot.code[0]) {
        printRow(4, F("PAIRING CODE"));
        for (uint8_t digit = 0; digit < 6; ++digit) {
          oled.draw2x2Glyph(2 + 2 * digit, 5, snapshot.code[digit]);
          receiveStatus();
        }
      } else {
        printRow(4, F("WAITING TO PAIR"));
      }
    }
  }
}

void handleLine() {
  static const char keyPrefix[] PROGMEM = "SETUPKEY|V=1|KEY=";
  if (strncmp_P(lineBuffer, keyPrefix, sizeof(keyPrefix) - 1) == 0) {
    const char *key = lineBuffer + sizeof(keyPrefix) - 1;
    const size_t length = strlen(key);
    if (link == Link::Online && status.mode == Mode::Setup &&
        length >= 8 && length < sizeof(setupKey) && strcmp(setupKey, key) != 0) {
      strcpy(setupKey, key);
      renderPending = true;
    }
    return;
  }
  Status next{};
  if (!parseStatus(lineBuffer, next)) {
    return;
  }
  const bool changed = link != Link::Online || status.mode != next.mode || status.wifi != next.wifi ||
                       status.dmx != next.dmx || status.clients != next.clients ||
                       strcmp(status.ip, next.ip) != 0 || strcmp(status.code, next.code) != 0;
  status = next;
  if (next.mode != Mode::Setup) {
    setupKey[0] = '\0';
  }
#if defined(DMX_DISPLAY_DIAGNOSTICS)
  if (link != Link::Online) {
    Serial.print(F("LINK|ONLINE\n"));
  }
#endif
  link = Link::Online;
  lastStatusMs = millis();
  Serial.print(F("ACK|V=1\n"));
  renderPending |= changed;
}

void receiveStatus() {
  for (uint8_t count = 0; count < 64 && Serial.available(); ++count) {
    const int byte = Serial.read();
    if (byte == '\n') {
      if (!discardLine && lineLength) {
        if (lineBuffer[lineLength - 1] == '\r') {
          --lineLength;
        }
        lineBuffer[lineLength] = '\0';
        handleLine();
      }
      lineLength = 0;
      discardLine = false;
    } else if ((byte != '\r' && (byte < 0x20 || byte > 0x7e)) ||
               lineLength == sizeof(lineBuffer) - 1 ||
               (lineLength && lineBuffer[lineLength - 1] == '\r')) {
      discardLine = true;
    } else if (!discardLine) {
      lineBuffer[lineLength++] = byte;
    }
  }
}

void pullLow(uint8_t pin) {
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
}

bool releaseClock() {
  pinMode(oledScl, INPUT_PULLUP);
  const unsigned long start = micros();
  while (digitalRead(oledScl) == LOW) {
    if (micros() - start >= 1000) {
      return false;
    }
  }
  delayMicroseconds(5);
  return true;
}

bool probeDisplay(uint8_t address) {
  pinMode(oledSda, INPUT_PULLUP);
  if (!releaseClock() || digitalRead(oledSda) == LOW) {
    return false;
  }
  pullLow(oledSda);
  delayMicroseconds(5);
  pullLow(oledScl);
  const uint8_t addressByte = address << 1;
  for (uint8_t bit = 0x80; bit != 0; bit >>= 1) {
    if (addressByte & bit) {
      pinMode(oledSda, INPUT_PULLUP);
    } else {
      pullLow(oledSda);
    }
    delayMicroseconds(5);
    if (!releaseClock()) {
      pinMode(oledSda, INPUT_PULLUP);
      return false;
    }
    pullLow(oledScl);
  }

  pinMode(oledSda, INPUT_PULLUP);
  delayMicroseconds(5);
  const bool acknowledged = releaseClock() && digitalRead(oledSda) == LOW;
  pullLow(oledScl);
  pullLow(oledSda);
  delayMicroseconds(5);
  const bool stopped = releaseClock();
  pinMode(oledSda, INPUT_PULLUP);
  return acknowledged && stopped;
}

void initializeDisplay() {
  for (uint8_t address = 0x3c; address <= 0x3d; ++address) {
    if (probeDisplay(address)) {
      oled.setI2CAddress(address << 1);
      oled.setBusClock(100000);
      oled.begin();
      oled.setFont(u8x8_font_chroma48medium8_r);
      printRow(0, F("DMX CONTROLLER"));
      printRow(2, F("Starting..."));
      oledReady = true;
#if defined(DMX_DISPLAY_DIAGNOSTICS)
      Serial.print(F("OLED|ADDR=0x"));
      Serial.println(address, HEX);
#endif
      return;
    }
  }
#if defined(DMX_DISPLAY_DIAGNOSTICS)
  Serial.println(F("OLED|MISSING"));
#endif
}

}  // namespace

void setup() {
  Serial.begin(115200);
  pullLow(oledGround);
  digitalWrite(oledPower, HIGH);
  pinMode(oledPower, OUTPUT);
  oledPowerOnMs = millis();
  lastStatusMs = oledPowerOnMs;
}

void loop() {
  if (oledScanPending && millis() - oledPowerOnMs >= oledPowerSettleMs) {
    oledScanPending = false;
    initializeDisplay();
  }
  receiveStatus();
  if (link != Link::Offline && millis() - lastStatusMs >= statusTimeoutMs) {
    link = Link::Offline;
    status = Status{};
    setupKey[0] = '\0';
    renderPending = true;
#if defined(DMX_DISPLAY_DIAGNOSTICS)
    Serial.print(F("LINK|OFFLINE\n"));
#endif
  }
  if (renderPending && oledReady) {
    renderPending = false;
    if (link == Link::Online) {
      renderStatus(status);
    } else {
      clearRows();
      printRow(0, F("ESP OFFLINE"));
      printRow(2, F("Waiting for"));
      printRow(3, F("controller..."));
    }
  }
}
