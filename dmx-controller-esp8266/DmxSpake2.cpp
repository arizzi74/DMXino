#include "DmxSpake2.h"

#if defined(DMX_ENABLE_NETWORK_API)
#include <bearssl/bearssl.h>
#include <pgmspace.h>
#include <string.h>

#include "Pairing.h"

#if defined(ARDUINO_ARCH_ESP8266)
#include <StackThunk.h>
#endif

extern "C" {
#include <osapi.h>
}

namespace DmxSpake2 {
namespace {

constexpr int curve = BR_EC_secp256r1;
const br_ec_impl &ec = br_ec_p256_m15;
constexpr size_t scalarSize = 32;

constexpr char clientId[] = "client";
constexpr char controllerId[] = "controller";
constexpr char confirmationInfo[] = "ConfirmationKeysDMXino v2";
constexpr char trafficInfo[] = "DMXino v2 traffic keys";
constexpr char codeDomain[] = "DMXino v2 PIN";

// RFC 9382 section 6 M and N, decoded to uncompressed SEC1.
constexpr uint8_t pointM[] = {
    0x04, 0x88, 0x6e, 0x2f, 0x97, 0xac, 0xe4, 0x6e, 0x55, 0xba, 0x9d, 0xd7, 0x24, 0x25, 0x79, 0xf2,
    0x99, 0x3b, 0x64, 0xe1, 0x6e, 0xf3, 0xdc, 0xab, 0x95, 0xaf, 0xd4, 0x97, 0x33, 0x3d, 0x8f, 0xa1,
    0x2f, 0x5f, 0xf3, 0x55, 0x16, 0x3e, 0x43, 0xce, 0x22, 0x4e, 0x0b, 0x0e, 0x65, 0xff, 0x02, 0xac,
    0x8e, 0x5c, 0x7b, 0xe0, 0x94, 0x19, 0xc7, 0x85, 0xe0, 0xca, 0x54, 0x7d, 0x55, 0xa1, 0x2e, 0x2d,
    0x20,
};
constexpr uint8_t pointN[] = {
    0x04, 0xd8, 0xbb, 0xd6, 0xc6, 0x39, 0xc6, 0x29, 0x37, 0xb0, 0x4d, 0x99, 0x7f, 0x38, 0xc3, 0x77,
    0x07, 0x19, 0xc6, 0x29, 0xd7, 0x01, 0x4d, 0x49, 0xa2, 0x4b, 0x4f, 0x98, 0xba, 0xa1, 0x29, 0x2b,
    0x49, 0x07, 0xd6, 0x0a, 0xa6, 0xbf, 0xad, 0xe4, 0x50, 0x08, 0xa6, 0x36, 0x33, 0x7f, 0x51, 0x68,
    0xc6, 0x4d, 0x9b, 0xd3, 0x60, 0x34, 0x80, 0x8c, 0xd5, 0x64, 0x49, 0x0b, 0x1e, 0x65, 0x6e, 0xdb,
    0xe7,
};
static_assert(sizeof(pointM) == pointSize && sizeof(pointN) == pointSize, "SPAKE2 point length");

bool validScalar(const uint8_t *scalar, const uint8_t *order) {
  uint8_t nonzero = 0;
  unsigned int borrow = 0;
  for (size_t i = scalarSize; i-- > 0;) {
    nonzero |= scalar[i];
    borrow = (static_cast<unsigned int>(scalar[i]) - order[i] - borrow) >> 31;
  }
  return (nonzero != 0) & (borrow != 0);
}

bool passwordScalar(const char *code, const uint8_t *order, uint8_t *w) {
  for (unsigned int attempt = 0; attempt <= UINT8_MAX; ++attempt) {
    const uint8_t counter = attempt;
    br_sha256_context sha;
    br_sha256_init(&sha);
    br_sha256_update(&sha, codeDomain, sizeof(codeDomain) - 1);
    br_sha256_update(&sha, code, Pairing::codeLength);
    br_sha256_update(&sha, &counter, sizeof(counter));
    br_sha256_out(&sha, w);
    clear(&sha, sizeof(sha));
    if (validScalar(w, order)) {
      return true;
    }
  }
  return false;
}

}  // namespace

extern "C" bool dmxSpake2DerivePoints(const uint8_t *clientPoint, const uint8_t *w, const uint8_t *order,
                                     uint8_t *controllerPoint, uint8_t *shared) {
  uint8_t y[scalarSize];
  do {
    if (os_get_random(y, sizeof(y)) != 0) {
      clear(y, sizeof(y));
      return false;
    }
  } while (!validScalar(y, order));

  uint8_t negW[scalarSize];
  unsigned int borrow = 0;
  for (size_t i = scalarSize; i-- > 0;) {
    const unsigned int difference = static_cast<unsigned int>(order[i]) - w[i] - borrow;
    negW[i] = difference;
    borrow = difference >> 31;
  }

  const uint8_t one[] = {1};
  memcpy(shared, clientPoint, pointSize);
  memcpy(controllerPoint, pointN, pointSize);
  const bool derived = ec.muladd(shared, pointM, pointSize, one, sizeof(one),
                                 negW, sizeof(negW), curve) &&
      ec.mul(shared, pointSize, y, sizeof(y), curve) &&
      ec.muladd(controllerPoint, nullptr, pointSize, w, scalarSize, y, sizeof(y), curve);
  clear(y, sizeof(y));
  clear(negW, sizeof(negW));
  return derived;
}

#if defined(ARDUINO_ARCH_ESP8266)
make_stack_thunk(dmxSpake2DerivePoints)
extern "C" bool thunk_dmxSpake2DerivePoints(const uint8_t *, const uint8_t *, const uint8_t *,
                                           uint8_t *, uint8_t *);
#endif

namespace {

bool derivePoints(const uint8_t *clientPoint, const uint8_t *w, const uint8_t *order,
                  uint8_t *controllerPoint, uint8_t *shared) {
#if defined(ARDUINO_ARCH_ESP8266)
  // P-256 multiplication needs more stack than the Arduino continuation provides.
  if (ESP.getMaxFreeBlockSize() < 6500) {
    return false;
  }
  stack_thunk_add_ref();
  const bool success = thunk_dmxSpake2DerivePoints(clientPoint, w, order, controllerPoint, shared);
  const uint32_t bottom = stack_thunk_get_stack_bot();
  clear(reinterpret_cast<void *>(bottom), stack_thunk_get_stack_top() - bottom + sizeof(uint32_t));
  stack_thunk_del_ref();
  return success;
#else
  return dmxSpake2DerivePoints(clientPoint, w, order, controllerPoint, shared);
#endif
}

void expand(const uint8_t *secret, size_t secretLength, const char *info, void *key, size_t length) {
  br_hkdf_context hkdf;
  br_hkdf_init(&hkdf, &br_sha256_vtable, BR_HKDF_NO_SALT, 0);
  br_hkdf_inject(&hkdf, secret, secretLength);
  br_hkdf_flip(&hkdf);
  br_hkdf_produce(&hkdf, info, strlen(info), key, length);
  clear(&hkdf, sizeof(hkdf));
}

void prove(const uint8_t *key, const uint8_t *transcript, size_t length, uint8_t *proof) {
  br_hmac_key_context keyContext;
  br_hmac_context hmac;
  br_hmac_key_init(&keyContext, &br_sha256_vtable, key, 16);
  br_hmac_init(&hmac, &keyContext, proofSize);
  br_hmac_update(&hmac, transcript, length);
  br_hmac_out(&hmac, proof);
  clear(&keyContext, sizeof(keyContext));
  clear(&hmac, sizeof(hmac));
}

uint8_t *appendField(uint8_t *output, const void *field, uint8_t length) {
  // RFC 9382 uses uint64 little-endian lengths. These fields are all under 256 bytes.
  memset(output, 0, 8);
  output[0] = length;
  memcpy(output + 8, field, length);
  return output + 8 + length;
}

void deriveKeys(const uint8_t *clientPoint, const uint8_t *controllerPoint, const uint8_t *shared,
                const uint8_t *w, Exchange &exchange) {
  uint8_t transcript[6 * 8 + sizeof(clientId) + sizeof(controllerId) - 2 + 3 * pointSize + scalarSize];
  uint8_t *next = appendField(transcript, clientId, sizeof(clientId) - 1);
  next = appendField(next, controllerId, sizeof(controllerId) - 1);
  next = appendField(next, clientPoint, pointSize);
  next = appendField(next, controllerPoint, pointSize);
  next = appendField(next, shared, pointSize);
  appendField(next, w, scalarSize);

  br_sha256_context sha;
  uint8_t digest[32];
  br_sha256_init(&sha);
  br_sha256_update(&sha, transcript, sizeof(transcript));
  br_sha256_out(&sha, digest);
  clear(&sha, sizeof(sha));

  uint8_t confirmations[32];
  expand(digest + 16, 16, confirmationInfo, confirmations, sizeof(confirmations));
  prove(confirmations, transcript, sizeof(transcript), exchange.clientProof);
  prove(confirmations + 16, transcript, sizeof(transcript), exchange.controllerProof);
  clear(confirmations, sizeof(confirmations));
  clear(transcript, sizeof(transcript));

  uint8_t keys[2 * keySize];
  expand(digest, 16, trafficInfo, keys, sizeof(keys));
  memcpy(exchange.receiveKey, keys, keySize);
  memcpy(exchange.sendKey, keys + keySize, keySize);
  clear(digest, sizeof(digest));
  clear(keys, sizeof(keys));
}

void crypt(const uint8_t *key, uint8_t *packet, size_t length, uint8_t *tag, bool encrypt) {
  uint8_t nonce[12]{};
  memcpy(nonce + sizeof(nonce) - sequenceSize, packet, sequenceSize);
  br_poly1305_ctmul_run(key, nonce, packet + sequenceSize, length, packet, sequenceSize,
                      tag, br_chacha20_ct_run, encrypt);
}

}  // namespace

bool respond(const char *code, const uint8_t *clientPoint, uint8_t *controllerPoint, Exchange &exchange) {
  if (!code[0] || clientPoint[0] != 0x04) {
    return false;
  }
  size_t orderSize;
  const uint8_t *flashOrder = ec.order(curve, &orderSize);
  if (orderSize != scalarSize) {
    return false;
  }
  // The ESP8266 BearSSL port keeps this constant in program flash.
  uint8_t order[scalarSize];
  memcpy_P(order, flashOrder, sizeof(order));
  uint8_t w[scalarSize];
  uint8_t shared[pointSize];
  const bool success = passwordScalar(code, order, w) &&
      derivePoints(clientPoint, w, order, controllerPoint, shared);
  if (success) {
    deriveKeys(clientPoint, controllerPoint, shared, w, exchange);
  }
  clear(w, sizeof(w));
  clear(shared, sizeof(shared));
  return success;
}

bool equal(const uint8_t *a, const uint8_t *b, size_t length) {
  uint8_t difference = 0;
  for (size_t i = 0; i < length; ++i) {
    difference |= a[i] ^ b[i];
  }
  return difference == 0;
}

void clear(void *data, size_t length) {
  volatile uint8_t *byte = static_cast<uint8_t *>(data);
  while (length--) {
    *byte++ = 0;
  }
}

bool open(const uint8_t *key, uint8_t *packet, size_t plaintextLength) {
  uint8_t expected[tagSize];
  crypt(key, packet, plaintextLength, expected, false);
  return equal(expected, packet + sequenceSize + plaintextLength, tagSize);
}

void seal(const uint8_t *key, uint8_t *packet, size_t plaintextLength) {
  crypt(key, packet, plaintextLength, packet + sequenceSize + plaintextLength, true);
}

}  // namespace DmxSpake2
#endif
