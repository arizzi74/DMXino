#include "PairingStore.h"

#if defined(DMX_ENABLE_NETWORK_API)
#include <Arduino.h>
#include <LittleFS.h>
#include <bearssl/bearssl.h>

#include "Pairing.h"

namespace {

bool mounted;
struct PairingRecord {
  char ssid[33];
  char code[7];
};

bool flashAreaIsBlank() {
  constexpr uint32_t flashMapStart = 0x40200000;
  const uint32_t start = reinterpret_cast<uintptr_t>(&_FS_start) - flashMapStart;
  const uint32_t end = reinterpret_cast<uintptr_t>(&_FS_end) - flashMapStart;
  if (end <= start || end > ESP.getFlashChipRealSize()) {
    return false;
  }
  uint32_t block[128];
  for (uint32_t address = start; address < end; address += sizeof(block)) {
    if (!ESP.flashRead(address, block, sizeof(block))) {
      return false;
    }
    for (uint32_t word : block) {
      if (word != 0xffffffff) {
        return false;
      }
    }
    if ((address & 0xfff) == 0) {
      yield();
    }
  }
  return true;
}

void pairingPath(const char *ssid, char (&path)[31]) {
  uint8_t hash[32];
  br_sha256_context context;
  br_sha256_init(&context);
  br_sha256_update(&context, ssid, strlen(ssid));
  br_sha256_out(&context, hash);
  constexpr char hex[] = "0123456789abcdef";
  strcpy(path, "/pair-");
  // ESP8266 LittleFS limits each name to 31 characters.
  for (size_t i = 0; i < 12; ++i) {
    path[6 + i * 2] = hex[hash[i] >> 4];
    path[7 + i * 2] = hex[hash[i] & 0x0f];
  }
  path[30] = '\0';
}

bool validCode(const char (&code)[7]) {
  for (size_t i = 0; i < 6; ++i) {
    if (code[i] < '0' || code[i] > '9') {
      return false;
    }
  }
  return true;
}

}  // namespace

bool mountPairingStore() {
  LittleFSConfig config;
  config.setAutoFormat(false);
  LittleFS.setConfig(config);
  mounted = LittleFS.begin();
  if (!mounted && flashAreaIsBlank() && LittleFS.format()) {
    mounted = LittleFS.begin();
  }
  return mounted;
}

bool loadOrCreatePairingCode(const char *ssid, char (&code)[7]) {
  code[0] = '\0';
  if (!mounted || !*ssid) {
    return false;
  }
  char path[31];
  pairingPath(ssid, path);
  PairingRecord record{};
  if (LittleFS.exists(path)) {
    File file = LittleFS.open(path, "r");
    if (!file || file.size() != sizeof(record) ||
        file.read(reinterpret_cast<uint8_t *>(&record), sizeof(record)) != sizeof(record) ||
        record.ssid[32] || strcmp(record.ssid, ssid) != 0 ||
        record.code[6] || !validCode(record.code)) {
      return false;
    }
    memcpy(code, record.code, sizeof(record.code));
    return true;
  }

  constexpr char temporary[] = "/pair-new";
  if (strlen(ssid) >= sizeof(record.ssid) || !randomPairingCode(record.code)) {
    return false;
  }
  strcpy(record.ssid, ssid);
  File file = LittleFS.open(temporary, "w");
  const bool written = file &&
      file.write(reinterpret_cast<const uint8_t *>(&record), sizeof(record)) == sizeof(record);
  file.close();
  if (!written || !LittleFS.rename(temporary, path)) {
    LittleFS.remove(temporary);
    return false;
  }
  memcpy(code, record.code, sizeof(record.code));
  return true;
}
#endif
