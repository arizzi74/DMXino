#include <Arduino.h>

constexpr unsigned long blinkIntervalMs = 500;
constexpr unsigned long heartbeatIntervalMs = 1000;

unsigned long lastBlinkMs = 0;
unsigned long lastHeartbeatMs = 0;
unsigned long heartbeatCount = 0;
bool ledOn = false;

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

  Serial.begin(115200);
  Serial.println(F("DMX_Hardware_Test v1.0 ATmega328P"));

  lastBlinkMs = millis();
  lastHeartbeatMs = lastBlinkMs;
}

void loop() {
  const unsigned long now = millis();

  if (now - lastBlinkMs >= blinkIntervalMs) {
    lastBlinkMs = now;
    ledOn = !ledOn;
    digitalWrite(LED_BUILTIN, ledOn ? HIGH : LOW);
  }

  if (now - lastHeartbeatMs >= heartbeatIntervalMs) {
    lastHeartbeatMs = now;
    Serial.print(F("Heartbeat "));
    Serial.print(++heartbeatCount);
    Serial.print(F(" uptime_ms="));
    Serial.println(now);
  }
}
