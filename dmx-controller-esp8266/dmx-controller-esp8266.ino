#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>

#include "DmxControlApi.h"
#include "DmxOutput.h"
#include "Pairing.h"
#include "PairingStore.h"

namespace {

constexpr char setupSsid[] = "DMX-SETUP";
constexpr uint8_t setupKeyDigits = 8;
constexpr uint32_t settingsVersion = 0x444d5801;
constexpr unsigned long stationTimeoutMs = 15000;
constexpr unsigned long statusIntervalMs = 1000;
constexpr uint8_t wifiResetPin = 13;
constexpr unsigned long wifiResetHoldMs = 5000;
constexpr unsigned long wifiResetReleaseMs = 30;

struct NetworkSettings {
  uint32_t version;
  char ssid[33];
  char password[65];
  char setupPassword[64];
};

NetworkSettings settings{};
Pairing pairing;
#if defined(DMX_ENABLE_NETWORK_API)
bool saveWifiFromSetup(const char *ssid, const char *password);
DmxControlApi controlApi(pairing, saveWifiFromSetup);
bool webWifiPending;
bool stationCodeAttempted;
unsigned long lastSetupKeyMs;
#endif
unsigned long connectionStartedMs;
unsigned long lastNetworkCheckMs;
unsigned long lastStatusMs;
unsigned long wifiResetChangedMs;
bool apActive;
bool dmxInitialized;
bool wifiResetPressed;
bool wifiResetArmed;
char lastStatus[96];
char apPassword[64];

#if defined(DMX_USB_PROVISIONING)
char uartLine[332];
#elif defined(DMX_ENABLE_OUTPUT) && defined(DMX_USB_SLOT_TEST)
char uartLine[24];
#else
char uartLine[16];
#endif
size_t uartLength;
bool dropLine;

#if defined(DMX_ENABLE_OUTPUT) && defined(DMX_USB_SLOT_TEST)
constexpr unsigned long slotTestDurationMs = 1000;
uint16_t testChannels[2];
unsigned long testStartedMs;

bool readNumber(const char *&input, char separator, uint16_t limit, uint16_t &number) {
  number = 0;
  if (*input < '0' || *input > '9') {
    return false;
  }
  while (*input >= '0' && *input <= '9') {
    number = number * 10 + (*input++ - '0');
    if (number > limit) {
      return false;
    }
  }
  if (*input != separator) {
    return false;
  }
  if (separator) {
    ++input;
  }
  return true;
}

void clearSlotTest() {
  for (uint16_t &channel : testChannels) {
    if (channel) {
      DmxOutput::setSlot(channel, 0);
      channel = 0;
    }
  }
}

void updateSlotTest(unsigned long now) {
  if (testChannels[0] && now - testStartedMs >= slotTestDurationMs) {
    clearSlotTest();
  }
}

void startSlotTest(const char *input, bool paired) {
  if (!dmxInitialized) {
    Serial.print(F("SLOT|UNAVAILABLE\n"));
    return;
  }
  uint16_t channel;
  uint16_t level;
  uint16_t secondChannel = 0;
  uint16_t secondLevel = 0;
  if (!readNumber(input, '|', DmxOutput::slotCount, channel) || channel == 0 ||
      !readNumber(input, paired ? '|' : '\0', 255, level) ||
      (paired && (!readNumber(input, '|', DmxOutput::slotCount, secondChannel) ||
                  secondChannel == 0 || secondChannel == channel ||
                  !readNumber(input, '\0', 255, secondLevel)))) {
    Serial.print(F("SLOT|INVALID\n"));
    return;
  }
  clearSlotTest();
  DmxOutput::setSlot(channel, level);
  if (secondChannel) {
    DmxOutput::setSlot(secondChannel, secondLevel);
  }
  testChannels[0] = channel;
  testChannels[1] = secondChannel;
  testStartedMs = millis();
  Serial.print(F("SLOT|OK\n"));
}

void reportDmxCheck() {
  Serial.printf("DMX|FRAMES=%lu|SLOTS=%u|DE=%u\n",
                static_cast<unsigned long>(DmxOutput::completedFrames()),
                static_cast<unsigned int>(DmxOutput::slotCount),
                static_cast<unsigned int>(DmxOutput::driverEnabled()));
}
#endif

bool validPassword(const char *password, bool allowEmpty) {
  const size_t length = strlen(password);
  if (length == 0 && allowEmpty) {
    return true;
  }
  if (length < 8 || length > 63) {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    if (password[i] < 0x20 || password[i] > 0x7e) {
      return false;
    }
  }
  return true;
}

void loadSettings() {
  EEPROM.begin(sizeof(NetworkSettings));
  EEPROM.get(0, settings);
  if (settings.version != settingsVersion || settings.ssid[32] ||
      settings.password[64] || settings.setupPassword[63] ||
      !validPassword(settings.password, true) ||
      !validPassword(settings.setupPassword, false)) {
    settings = NetworkSettings{};
  }
}

bool persistNetworkSettings(const NetworkSettings &next) {
  EEPROM.put(0, next);
  if (!EEPROM.commit()) {
    EEPROM.put(0, settings);
    return false;
  }
  settings = next;
  return true;
}

bool ensureSetupPassword() {
  if (apPassword[0]) {
    return true;
  }
  if (strspn(settings.setupPassword, "0123456789") == setupKeyDigits &&
      settings.setupPassword[setupKeyDigits] == '\0') {
    strcpy(apPassword, settings.setupPassword);
    return true;
  }
  return randomDecimalCode(apPassword, setupKeyDigits);
}

void startSetupAp(bool clearStationCredentials = false) {
  if (WiFi.getMode() & WIFI_STA) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, clearStationCredentials);
  }
  // The ESP8266 shares one radio between station scans and the setup AP.
  WiFi.mode(WIFI_AP);
  if (apActive || !ensureSetupPassword()) {
    return;
  }
  apActive = WiFi.softAP(setupSsid, apPassword);
}

void startNetwork() {
  if (settings.ssid[0]) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.ssid, settings.password);
    connectionStartedMs = millis();
  } else {
    startSetupAp();
  }
}

void resetSavedWifi(unsigned long now) {
  if (!settings.ssid[0] || !ensureSetupPassword()) {
    return;
  }
  NetworkSettings next{};
  next.version = settingsVersion;
  strcpy(next.setupPassword, apPassword);
  if (!persistNetworkSettings(next)) {
    return;
  }
#if defined(DMX_ENABLE_NETWORK_API)
  webWifiPending = false;
  stationCodeAttempted = false;
  pairing.useStoredCode("");
#endif
  startSetupAp(true);
  connectionStartedMs = now;
}

void pollWifiResetButton(unsigned long now) {
  const bool pressed = digitalRead(wifiResetPin) == LOW;
  if (pressed != wifiResetPressed) {
    wifiResetPressed = pressed;
    wifiResetChangedMs = now;
  }
  if (!wifiResetArmed) {
    wifiResetArmed = !pressed && now - wifiResetChangedMs >= wifiResetReleaseMs;
  } else if (pressed && now - wifiResetChangedMs >= wifiResetHoldMs) {
    wifiResetArmed = false;
    resetSavedWifi(now);
  }
}

#if defined(DMX_ENABLE_NETWORK_API)
bool saveWifiFromSetup(const char *ssid, const char *password) {
  if (webWifiPending || !*ssid || strlen(ssid) >= sizeof(settings.ssid) ||
      !validPassword(password, true)) {
    return false;
  }
  NetworkSettings next{};
  next.version = settingsVersion;
  strcpy(next.ssid, ssid);
  strcpy(next.password, password);
  strcpy(next.setupPassword, apPassword);
  if (!persistNetworkSettings(next)) {
    return false;
  }
  webWifiPending = true;
  return true;
}
#endif

#if defined(DMX_USB_PROVISIONING)
int hexValue(char value) {
  if (value >= '0' && value <= '9') {
    return value - '0';
  }
  if (value >= 'a' && value <= 'f') {
    return value - 'a' + 10;
  }
  if (value >= 'A' && value <= 'F') {
    return value - 'A' + 10;
  }
  return -1;
}

bool decodeField(char *&field, char *destination, size_t capacity, bool last) {
  char *separator = strchr(field, '|');
  if (last == (separator != nullptr)) {
    return false;
  }
  const size_t length = separator ? static_cast<size_t>(separator - field) : strlen(field);
  if (length % 2 || length / 2 >= capacity) {
    return false;
  }
  for (size_t i = 0; i < length; i += 2) {
    const int high = hexValue(field[i]);
    const int low = hexValue(field[i + 1]);
    if (high < 0 || low < 0 || (high == 0 && low == 0)) {
      return false;
    }
    destination[i / 2] = static_cast<char>((high << 4) | low);
  }
  destination[length / 2] = '\0';
  if (separator) {
    field = separator + 1;
  }
  return true;
}

void provisionWifi(char *fields) {
  NetworkSettings next{};
  next.version = settingsVersion;
  if (!decodeField(fields, next.ssid, sizeof(next.ssid), false) ||
      !decodeField(fields, next.password, sizeof(next.password), false) ||
      !decodeField(fields, next.setupPassword, sizeof(next.setupPassword), true) ||
      !validPassword(next.password, true) ||
      !validPassword(next.setupPassword, false)) {
    Serial.print(F("CONFIG|INVALID\n"));
    return;
  }
  if (!persistNetworkSettings(next)) {
    Serial.print(F("CONFIG|WRITE_FAILED\n"));
    return;
  }
  Serial.print(F("CONFIG|SAVED\n"));
  Serial.flush();
  ESP.restart();
}
#endif

void handleUartLine() {
  if (strcmp(uartLine, "ACK|V=1") == 0) {
    return;
  }
#if defined(DMX_USB_PROVISIONING)
  if (strncmp(uartLine, "WIFI|", 5) == 0) {
    provisionWifi(uartLine + 5);
  }
#endif
#if defined(DMX_ENABLE_OUTPUT) && defined(DMX_USB_SLOT_TEST)
  if (strcmp(uartLine, "DMX|CHECK") == 0) {
    reportDmxCheck();
    return;
  }
  if (strncmp(uartLine, "SLOT|", 5) == 0) {
    startSlotTest(uartLine + 5, false);
  } else if (strncmp(uartLine, "PAIR|", 5) == 0) {
    startSlotTest(uartLine + 5, true);
  }
#endif
}

void readUart() {
  for (uint8_t count = 0; count < 64 && Serial.available(); ++count) {
    const int byte = Serial.read();
    if (byte == '\n') {
      if (!dropLine && uartLength) {
        uartLine[uartLength] = '\0';
        handleUartLine();
      }
      uartLength = 0;
      dropLine = false;
    } else if (byte < 0x20 || byte > 0x7e || uartLength == sizeof(uartLine) - 1) {
      dropLine = true;
    } else if (!dropLine) {
      uartLine[uartLength++] = byte;
    }
  }
}

void publishStatus(unsigned long now) {
#if defined(DMX_UART_TIMEOUT_TEST)
  constexpr unsigned long cycleMs = 30000;
  constexpr unsigned long silenceBeginsMs = 10000;
  constexpr unsigned long silenceEndsMs = 22000;
  const unsigned long cyclePosition = now % cycleMs;
  if (cyclePosition >= silenceBeginsMs && cyclePosition < silenceEndsMs) {
    return;
  }
#endif
  const bool connected = WiFi.status() == WL_CONNECTED;
  const bool inSetup = !connected && apActive;
  const IPAddress ip = inSetup ? WiFi.softAPIP() : WiFi.localIP();
  pairing.update(connected, now);

  unsigned int clients = 0;
#if defined(DMX_ENABLE_NETWORK_API)
  clients = connected && controlApi.hasRecentNoop(now) ? 1 : 0;
#endif
  const char *visibleCode = connected && clients == 0 ? pairing.code() : "";
  char frame[sizeof(lastStatus)];
  const int length = snprintf(
      frame, sizeof(frame), "STATUS|V=1|MODE=%s|IP=%u.%u.%u.%u|CODE=%s|WIFI=%u|DMX=%u|CLIENTS=%u\n",
      inSetup ? "AP" : "STA", ip[0], ip[1], ip[2], ip[3], visibleCode,
      static_cast<unsigned int>(connected), static_cast<unsigned int>(dmxInitialized), clients);
  if (length <= 0 || static_cast<size_t>(length) >= sizeof(frame)) {
    return;
  }
  if ((strcmp(lastStatus, frame) != 0 || now - lastStatusMs >= statusIntervalMs) &&
      Serial.availableForWrite() >= length) {
    strcpy(lastStatus, frame);
    lastStatusMs = now;
    Serial.write(reinterpret_cast<const uint8_t *>(frame), length);
  }
#if defined(DMX_ENABLE_NETWORK_API)
  if (inSetup && apPassword[0] && now - lastSetupKeyMs >= statusIntervalMs) {
    const int keyLength = snprintf(frame, sizeof(frame), "SETUPKEY|V=1|KEY=%s\n", apPassword);
    if (keyLength > 0 && static_cast<size_t>(keyLength) < sizeof(frame) &&
        Serial.availableForWrite() >= keyLength) {
      lastSetupKeyMs = now;
      Serial.write(reinterpret_cast<const uint8_t *>(frame), keyLength);
    }
  }
#endif
}

void updateNetwork(unsigned long now) {
#if defined(DMX_ENABLE_NETWORK_API)
  if (webWifiPending) {
    webWifiPending = false;
    stationCodeAttempted = false;
    pairing.useStoredCode("");
    WiFi.disconnect(false);
    WiFi.mode(WIFI_AP_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.ssid, settings.password);
    connectionStartedMs = now;
    return;
  }
#endif
  if (WiFi.status() == WL_CONNECTED) {
#if defined(DMX_ENABLE_NETWORK_API)
    if (!stationCodeAttempted) {
      stationCodeAttempted = true;
      char code[7]{};
      loadOrCreatePairingCode(settings.ssid, code);
      pairing.useStoredCode(code);
    }
#endif
    if (apActive) {
      WiFi.softAPdisconnect(true);
      apActive = false;
    }
    connectionStartedMs = now;
  } else if ((!apActive || WiFi.getMode() == WIFI_AP_STA) &&
             now - connectionStartedMs >= stationTimeoutMs) {
    startSetupAp();
    connectionStartedMs = now;
  }
}

}  // namespace

void setup() {
  DmxOutput::holdDisabled();
  pinMode(wifiResetPin, INPUT_PULLUP);
  Serial.begin(115200, SERIAL_8N1);
  Serial.setDebugOutput(false);
  Serial1.setDebugOutput(false);
#if defined(DMX_ENABLE_NETWORK_API)
  mountPairingStore();
  pairing.useStoredCode("");
#endif
#if defined(DMX_ENABLE_OUTPUT)
  dmxInitialized = DmxOutput::begin();
#endif
  WiFi.persistent(false);
  loadSettings();
  startNetwork();
}

void loop() {
  readUart();
  const unsigned long now = millis();
#if defined(DMX_ENABLE_OUTPUT) && defined(DMX_USB_SLOT_TEST)
  updateSlotTest(now);
#endif
  if (now - lastNetworkCheckMs >= 20) {
    lastNetworkCheckMs = now;
    pollWifiResetButton(now);
    updateNetwork(now);
    publishStatus(now);
  }
#if defined(DMX_ENABLE_NETWORK_API)
  controlApi.poll(dmxInitialized, apActive && WiFi.status() != WL_CONNECTED);
#endif
  yield();
}
