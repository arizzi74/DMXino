#include "Pairing.h"

#include <cstdio>
#include <cstring>

extern "C" {
#include <osapi.h>
}

namespace {

constexpr unsigned long codeLifetimeMs = 120000;
}  // namespace

bool randomHex(char *output, size_t characters) {
  uint8_t bytes[32];
  if (characters == 0 || characters % 2 || characters / 2 > sizeof(bytes) ||
      os_get_random(bytes, characters / 2) != 0) {
    return false;
  }
  constexpr char hex[] = "0123456789abcdef";
  for (size_t i = 0; i < characters / 2; ++i) {
    output[2 * i] = hex[bytes[i] >> 4];
    output[2 * i + 1] = hex[bytes[i] & 0x0f];
  }
  output[characters] = '\0';
  return true;
}

bool randomDecimalCode(char *output, uint8_t digits) {
  if (digits == 0 || digits > 9) {
    return false;
  }
  uint32_t range = 1;
  for (uint8_t digit = 0; digit < digits; ++digit) {
    range *= 10;
  }
  // Reject the tail of the uint32_t range to avoid modulo bias.
  const uint32_t limit = (UINT32_MAX / range) * range;
  uint32_t random;
  output[0] = '\0';
  do {
    if (os_get_random(reinterpret_cast<uint8_t *>(&random), sizeof(random)) != 0) {
      return false;
    }
  } while (random >= limit);
  snprintf(output, digits + 1, "%0*lu", static_cast<int>(digits),
           static_cast<unsigned long>(random % range));
  return true;
}

bool randomPairingCode(char *output) {
  return randomDecimalCode(output, Pairing::codeLength);
}

void Pairing::useStoredCode(const char *code) {
  persistent_ = true;
  strcpy(code_, code);
}

void Pairing::update(bool connected, unsigned long now) {
  if (persistent_) {
    return;
  }
  if (!connected) {
    code_[0] = '\0';
    return;
  }
  if (code_[0] && now - issuedAt_ < codeLifetimeMs) {
    return;
  }
  if (!randomPairingCode(code_)) {
    return;
  }
  issuedAt_ = now;
}
