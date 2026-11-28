#pragma once

#include <stddef.h>
#include <stdint.h>

namespace DmxSpake2 {
constexpr size_t pointSize = 65;
constexpr size_t proofSize = 32;
constexpr size_t keySize = 32;

struct Exchange {
  uint8_t clientProof[proofSize];
  uint8_t controllerProof[proofSize];
  uint8_t receiveKey[keySize];
  uint8_t sendKey[keySize];
};

bool respond(const char *code, const uint8_t *clientPoint, uint8_t *controllerPoint, Exchange &exchange);
bool equal(const uint8_t *a, const uint8_t *b, size_t length);
void clear(void *data, size_t length);

constexpr size_t sequenceSize = 4;
constexpr size_t tagSize = 16;
constexpr size_t overhead = sequenceSize + tagSize;
// A packet is the four-byte sequence, followed by ciphertext and its tag.
bool open(const uint8_t *key, uint8_t *packet, size_t plaintextLength);
void seal(const uint8_t *key, uint8_t *packet, size_t plaintextLength);
}
