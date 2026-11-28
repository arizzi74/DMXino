#pragma once

#include <Arduino.h>

class Pairing {
public:
  static constexpr size_t codeLength = 6;
  void update(bool connected, unsigned long now);
  void useStoredCode(const char *code);
  const char *code() const { return code_; }

private:
  char code_[codeLength + 1]{};
  unsigned long issuedAt_ = 0;
  bool persistent_ = false;
};

bool randomHex(char *output, size_t characters);
bool randomDecimalCode(char *output, uint8_t digits);
bool randomPairingCode(char *output);
