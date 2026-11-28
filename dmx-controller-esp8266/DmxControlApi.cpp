#include "DmxControlApi.h"

#if defined(DMX_ENABLE_NETWORK_API)
#include <stdio.h>
#include <string.h>

#include "DmxOutput.h"
#include "DmxSetupPage.h"

namespace {

constexpr uint16_t apiPort = 80;
constexpr unsigned long exchangeTimeoutMs = 8000;
constexpr unsigned long attemptIntervalMs = 1000;
constexpr unsigned long attemptResetMs = 120000;
constexpr uint8_t maxAttempts = 5;
constexpr unsigned long requestTimeoutMs = 2500;
constexpr unsigned long noopTimeoutMs = 10000;
constexpr unsigned int responseTimeoutMs = 750;

bool sameSubnet(IPAddress peer, IPAddress local, IPAddress mask) {
  const uint32_t bits = static_cast<uint32_t>(mask);
  return bits && (static_cast<uint32_t>(peer) & bits) == (static_cast<uint32_t>(local) & bits);
}

bool validHost(const char *host, IPAddress address) {
  char expected[22];
  const int length = snprintf(expected, sizeof(expected), "%u.%u.%u.%u",
                              address[0], address[1], address[2], address[3]);
  return length > 0 && strncmp(host, expected, length) == 0 &&
      (host[length] == '\0' || strcmp(host + length, ":80") == 0);
}

uint32_t readUint32(const uint8_t *bytes) {
  return (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
      (static_cast<uint32_t>(bytes[2]) << 8) | bytes[3];
}

void writeUint32(uint8_t *bytes, uint32_t value) {
  bytes[0] = value >> 24;
  bytes[1] = value >> 16;
  bytes[2] = value >> 8;
  bytes[3] = value;
}

enum class Command : uint8_t {
  Noop = 1, Status, ReadChannel, WriteChannel, ReadUniverse, WriteUniverse, Blackout, Revoke
};

enum class Result : uint8_t {
  Ok, BadPayload, UnknownCommand, OldNoop, DmxUnavailable
};

constexpr char binaryType[] = "application/octet-stream";

}  // namespace

DmxControlApi::DmxControlApi(Pairing &pairing, StoreWifi storeWifi)
    : pairing_(pairing), storeWifi_(storeWifi) {}

bool DmxControlApi::hasRecentNoop(unsigned long now) const {
  return hasNoop_ && now - lastNoopMs_ < noopTimeoutMs;
}

void DmxControlApi::clearPending() {
  pairingPending_ = false;
  DmxSpake2::clear(&pending_, sizeof(pending_));
}

void DmxControlApi::clearSession() {
  sessionActive_ = false;
  hasNoop_ = false;
  hasNoopSequence_ = false;
  lastNoop_ = 0;
  lastPacket_ = 0;
  DmxSpake2::clear(receiveKey_, sizeof(receiveKey_));
  DmxSpake2::clear(sendKey_, sizeof(sendKey_));
}

void DmxControlApi::closeClient() {
  if (clientOpen_) {
    client_.stop(responseTimeoutMs);
    clientOpen_ = false;
  }
  request_.reset();
}

void DmxControlApi::poll(bool dmxReady, bool setupActive) {
  const unsigned long now = millis();
  if (pairingPending_ && now - pendingStartedMs_ >= exchangeTimeoutMs) {
    clearPending();
  }
  if (hasNoop_ && !hasRecentNoop(now)) {
    hasNoop_ = false;
  }
  if (attempts_ && now - lastAttemptMs_ >= attemptResetMs) {
    attempts_ = 0;
  }
  const IPAddress current = setupActive ? WiFi.softAPIP()
      : WiFi.status() == WL_CONNECTED ? WiFi.localIP() : IPAddress();
  if (current != address_ || setupActive != setupActive_) {
    closeClient();
    clearPending();
    clearSession();
    if (server_) {
      server_->stop();
      server_.reset();
    }
    address_ = current;
    setupActive_ = setupActive;
    setupCsrf_[0] = '\0';
    if (static_cast<uint32_t>(address_) != 0) {
      if (setupActive_) {
        randomHex(setupCsrf_, sizeof(setupCsrf_) - 1);
      }
      server_.reset(new WiFiServer(address_, apiPort));
      server_->setNoDelay(true);
      server_->begin();
    }
  }
  if (!server_) {
    return;
  }

  if (!clientOpen_) {
    if (!server_->hasClientData()) {
      return;
    }
    client_ = server_->accept();
    if (!client_.connected()) {
      return;
    }
    clientOpen_ = true;
    client_.setTimeout(responseTimeoutMs);
    const IPAddress mask = setupActive_ ? IPAddress(255, 255, 255, 0) : WiFi.subnetMask();
    if (!sameSubnet(client_.remoteIP(), address_, mask)) {
      closeClient();
      return;
    }
    requestStartedMs_ = millis();
  }

  if (millis() - requestStartedMs_ >= requestTimeoutMs) {
    closeClient();
    return;
  }
  for (size_t i = 0; i < 256 && client_.available(); ++i) {
    const int byte = client_.read();
    if (byte < 0) {
      break;
    }
    if (request_.put(static_cast<uint8_t>(byte))) {
      handleRequest(dmxReady);
      return;
    }
  }
  if (!client_.connected()) {
    closeClient();
  }
}

void DmxControlApi::reply(unsigned int status, const char *reason, const char *type,
                         const uint8_t *body, size_t length, bool allowKeepAlive) {
  const bool keepAlive = allowKeepAlive && !request_.closeConnection;
  char header[384];
  const int size = snprintf(header, sizeof(header),
                            "HTTP/1.1 %u %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n"
                            "Cache-Control: no-store\r\n"
                            "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
                            "form-action 'self'; frame-ancestors 'none'; base-uri 'none'\r\n"
                            "X-Content-Type-Options: nosniff\r\nConnection: %s\r\n\r\n",
                            status, reason, type, static_cast<unsigned int>(length),
                            keepAlive ? "keep-alive" : "close");
  if (size <= 0 || static_cast<size_t>(size) >= sizeof(header) ||
      client_.write(reinterpret_cast<const uint8_t *>(header), size) != static_cast<size_t>(size) ||
      (length && client_.write(body, length) != length) || !client_.flush(responseTimeoutMs) ||
      !keepAlive) {
    closeClient();
    return;
  }
  request_.reset();
  requestStartedMs_ = millis();
}

void DmxControlApi::replyText(unsigned int status, const char *reason, const char *message,
                             bool allowKeepAlive) {
  reply(status, reason, "text/plain", reinterpret_cast<const uint8_t *>(message),
        strlen(message), allowKeepAlive);
}

void DmxControlApi::handleSetupRequest() {
  using Method = DmxHttpRequest::Method;
  if (!setupCsrf_[0]) {
    replyText(503, "Service Unavailable", "Setup session unavailable\n");
    return;
  }
  if (request_.method == Method::Get && strcmp(request_.path, "/") == 0) {
    char page[1440];
    const int length = renderDmxSetupPage(page, sizeof(page), setupCsrf_);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(page)) {
      replyText(503, "Service Unavailable", "Setup page unavailable\n");
      return;
    }
    reply(200, "OK", "text/html; charset=utf-8", reinterpret_cast<const uint8_t *>(page), length, true);
    return;
  }
  if (request_.method == Method::Post && strcmp(request_.path, "/setup") == 0) {
    char ssid[33];
    char password[65];
    if (!parseDmxSetupForm(request_.body, request_.contentLength, setupCsrf_, ssid, password) ||
        !storeWifi_(ssid, password)) {
      replyText(400, "Bad Request", "Could not save settings. Check the network name and password.\n");
      return;
    }
    replyText(202, "Accepted", "Settings saved. Connecting to Wi-Fi.\n");
    return;
  }
  replyText(404, "Not Found", "Open / to set up Wi-Fi\n");
}

void DmxControlApi::handleRequest(bool dmxReady) {
  using Method = DmxHttpRequest::Method;
  using State = DmxHttpRequest::State;
  if (request_.state == State::TooLarge) {
    replyText(413, "Content Too Large", "Request too large\n");
    return;
  }
  if (request_.state == State::LengthRequired) {
    replyText(411, "Length Required", "Content-Length is required\n");
    return;
  }
  if (request_.state != State::Ready) {
    replyText(400, "Bad Request", "Invalid request\n");
    return;
  }
  if (!validHost(request_.host, address_)) {
    replyText(400, "Bad Request", "Use the controller's numeric IPv4 address\n");
    return;
  }
  if (setupActive_) {
    handleSetupRequest();
    return;
  }

  if (request_.method == Method::Post) {
    if (strcmp(request_.path, "/v2/pair/start") == 0) {
      startPairing();
      return;
    }
    if (strcmp(request_.path, "/v2/pair/finish") == 0) {
      finishPairing();
      return;
    }
    if (strcmp(request_.path, "/v2/control") == 0) {
      handleControl(dmxReady);
      return;
    }
  }
  replyText(404, "Not Found", "Use the version 2 DMX API\n");
}

void DmxControlApi::startPairing() {
  const unsigned long now = millis();
  if (request_.contentLength != DmxSpake2::pointSize || request_.body[0] != 4) {
    replyText(400, "Bad Request", "Expected an uncompressed P-256 point\n");
    return;
  }
  if (hasRecentNoop(now) || pairingPending_) {
    replyText(409, "Conflict", "Pairing unavailable while a remote is active or pairing\n", true);
    return;
  }
  if (attempts_ >= maxAttempts || (attempts_ && now - lastAttemptMs_ < attemptIntervalMs)) {
    replyText(429, "Too Many Requests", "Pairing temporarily rate limited\n", true);
    return;
  }
  if (!pairing_.code()[0]) {
    replyText(503, "Service Unavailable", "Pairing code unavailable\n");
    return;
  }
  lastAttemptMs_ = now;
  ++attempts_;
  uint8_t controllerPoint[DmxSpake2::pointSize];
  if (!DmxSpake2::respond(pairing_.code(), request_.body, controllerPoint, pending_)) {
    replyText(400, "Bad Request", "Pairing could not start\n");
    return;
  }
  pendingPeer_ = client_.remoteIP();
  pendingStartedMs_ = millis();
  pairingPending_ = true;
  reply(200, "OK", binaryType, controllerPoint, sizeof(controllerPoint), true);
}

void DmxControlApi::finishPairing() {
  if (request_.contentLength != DmxSpake2::proofSize) {
    replyText(400, "Bad Request", "Expected a 32-byte pairing proof\n");
    return;
  }
  if (!pairingPending_ || pendingPeer_ != client_.remoteIP() || hasRecentNoop(millis())) {
    replyText(409, "Conflict", "Pairing exchange unavailable\n");
    return;
  }
  if (!DmxSpake2::equal(request_.body, pending_.clientProof, DmxSpake2::proofSize)) {
    clearPending();
    replyText(401, "Unauthorized", "Pairing denied\n");
    return;
  }

  clearSession();
  memcpy(receiveKey_, pending_.receiveKey, sizeof(receiveKey_));
  memcpy(sendKey_, pending_.sendKey, sizeof(sendKey_));
  memcpy(request_.body, pending_.controllerProof, DmxSpake2::proofSize);
  clearPending();
  sessionActive_ = true;
  attempts_ = 0;
  reply(200, "OK", binaryType, request_.body, DmxSpake2::proofSize, true);
}

void DmxControlApi::handleControl(bool dmxReady) {
  static_assert(sizeof(request_.body) == DmxSpake2::overhead + 1 + DmxOutput::slotCount,
                "HTTP buffer must fit an encrypted universe");
  if (request_.contentLength <= DmxSpake2::overhead) {
    replyText(400, "Bad Request", "Expected an encrypted packet\n");
    return;
  }

  const uint32_t sequence = readUint32(request_.body);
  const size_t length = request_.contentLength - DmxSpake2::overhead;
  if (!sessionActive_ || sequence <= lastPacket_ ||
      !DmxSpake2::open(receiveKey_, request_.body, length)) {
    // The same error covers expired keys, replay, and unauthenticated ciphertext.
    replyText(401, "Unauthorized", "Packet rejected\n", true);
    return;
  }
  lastPacket_ = sequence;
  uint8_t *payload = request_.body + DmxSpake2::sequenceSize;
  const bool revoke = length == 1 && payload[0] == static_cast<uint8_t>(Command::Revoke);
  const size_t replyLength = runCommand(payload, length, dmxReady);
  DmxSpake2::seal(sendKey_, request_.body, replyLength);
  if (revoke) {
    clearSession();
  }
  reply(200, "OK", binaryType, request_.body, DmxSpake2::overhead + replyLength, true);
}

size_t DmxControlApi::runCommand(uint8_t *payload, size_t length, bool dmxReady) {
  const auto command = static_cast<Command>(payload[0]);
  payload[0] = static_cast<uint8_t>(Result::Ok);
  if (command == Command::Noop && length == 5) {
    const uint32_t sequence = readUint32(payload + 1);
    if (hasNoopSequence_ && sequence <= lastNoop_) {
      payload[0] = static_cast<uint8_t>(Result::OldNoop);
      return 1;
    }
    lastNoop_ = sequence;
    hasNoopSequence_ = true;
    hasNoop_ = true;
    lastNoopMs_ = millis();
    return 1;
  }
  if (command == Command::Status && length == 1) {
    payload[1] = (dmxReady ? 1 : 0) | (hasRecentNoop(millis()) ? 2 : 0) | (hasNoopSequence_ ? 4 : 0);
    writeUint32(payload + 2, DmxOutput::completedFrames());
    writeUint32(payload + 6, lastNoop_);
    return 10;
  }
  if (command == Command::Revoke && length == 1) {
    return 1;
  }

  if (command < Command::Noop || command > Command::Revoke) {
    payload[0] = static_cast<uint8_t>(Result::UnknownCommand);
    return 1;
  }
  if (command >= Command::ReadChannel && command <= Command::Blackout) {
    if (!dmxReady) {
      payload[0] = static_cast<uint8_t>(Result::DmxUnavailable);
      return 1;
    }
    uint8_t universe[DmxOutput::slotCount];
    if ((command == Command::ReadChannel && length == 3) ||
        (command == Command::WriteChannel && length == 4)) {
      const uint16_t channel = (static_cast<uint16_t>(payload[1]) << 8) | payload[2];
      if (channel >= 1 && channel <= DmxOutput::slotCount) {
        if (command == Command::WriteChannel) {
          DmxOutput::setSlot(channel, payload[3]);
          return 1;
        }
        DmxOutput::copyUniverse(universe);
        payload[1] = universe[channel - 1];
        return 2;
      }
    }
    if (command == Command::ReadUniverse && length == 1) {
      DmxOutput::copyUniverse(universe);
      memcpy(payload + 1, universe, sizeof(universe));
      return sizeof(universe) + 1;
    }
    if (command == Command::WriteUniverse && length == sizeof(universe) + 1) {
      memcpy(universe, payload + 1, sizeof(universe));
      DmxOutput::replaceUniverse(universe);
      return 1;
    }
    if (command == Command::Blackout && length == 1) {
      memset(universe, 0, sizeof(universe));
      DmxOutput::replaceUniverse(universe);
      return 1;
    }
  }
  payload[0] = static_cast<uint8_t>(Result::BadPayload);
  return 1;
}
#endif
