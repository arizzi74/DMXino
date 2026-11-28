#pragma once

#if defined(DMX_ENABLE_NETWORK_API)
#include <ESP8266WiFi.h>
#include <memory>

#include "DmxHttp.h"
#include "DmxSpake2.h"
#include "Pairing.h"

class DmxControlApi {
public:
  using StoreWifi = bool (*)(const char *ssid, const char *password);
  DmxControlApi(Pairing &pairing, StoreWifi storeWifi);

  void poll(bool dmxReady, bool setupActive);
  bool hasRecentNoop(unsigned long now) const;

private:
  void closeClient();
  void clearPending();
  void clearSession();
  void handleRequest(bool dmxReady);
  void handleSetupRequest();
  void startPairing();
  void finishPairing();
  void handleControl(bool dmxReady);
  size_t runCommand(uint8_t *payload, size_t length, bool dmxReady);

  void reply(unsigned int status, const char *reason, const char *type,
             const uint8_t *body, size_t length, bool allowKeepAlive);
  void replyText(unsigned int status, const char *reason, const char *message,
                 bool allowKeepAlive = false);

  Pairing &pairing_;
  StoreWifi storeWifi_;
  std::unique_ptr<WiFiServer> server_;
  WiFiClient client_;
  IPAddress address_;
  IPAddress pendingPeer_;
  DmxHttpRequest request_;
  DmxSpake2::Exchange pending_{};
  uint8_t receiveKey_[DmxSpake2::keySize]{};
  uint8_t sendKey_[DmxSpake2::keySize]{};
  unsigned long requestStartedMs_ = 0;
  unsigned long lastNoopMs_ = 0;
  unsigned long pendingStartedMs_ = 0;
  unsigned long lastAttemptMs_ = 0;
  uint32_t lastPacket_ = 0;
  uint32_t lastNoop_ = 0;
  char setupCsrf_[33]{};
  uint8_t attempts_ = 0;
  bool clientOpen_ = false;
  bool setupActive_ = false;
  bool pairingPending_ = false;
  bool sessionActive_ = false;
  bool hasNoopSequence_ = false;
  bool hasNoop_ = false;
};
#endif
