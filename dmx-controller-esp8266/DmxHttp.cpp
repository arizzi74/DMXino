#include "DmxHttp.h"

#include <new>
#include <string.h>
#include <strings.h>

namespace {

bool readDecimal(const char *text, size_t limit, size_t &value) {
  value = 0;
  if (*text < '0' || *text > '9') {
    return false;
  }
  while (*text >= '0' && *text <= '9') {
    value = value * 10 + static_cast<unsigned>(*text++ - '0');
    if (value > limit) {
      return false;
    }
  }
  return *text == '\0';
}

bool headerNameCharacter(char ch) {
  return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') ||
         (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == '_';
}

}  // namespace

void DmxHttpRequest::reset() {
  new (this) DmxHttpRequest();
}

bool DmxHttpRequest::finishLine() {
  if (state == State::Start) {
    char *target = strchr(line_, ' ');
    if (!target) {
      return false;
    }
    *target++ = '\0';
    char *version = strchr(target, ' ');
    if (!version || strcmp(version, " HTTP/1.1") != 0) {
      return false;
    }
    *version = '\0';
    if (*target != '/' || strlen(target) >= sizeof(path)) {
      return false;
    }
    strcpy(path, target);
    if (strcmp(line_, "GET") == 0) {
      method = Method::Get;
    } else if (strcmp(line_, "PUT") == 0) {
      method = Method::Put;
    } else if (strcmp(line_, "POST") == 0) {
      method = Method::Post;
    } else if (strcmp(line_, "DELETE") == 0) {
      method = Method::Delete;
    }
    state = State::Headers;
    return true;
  }

  if (lineLength_ == 0) {
    if (!hasHost_) {
      return false;
    }
    if ((method == Method::Put || method == Method::Post) && !hasLength_) {
      state = State::LengthRequired;
      return false;
    }
    if ((method == Method::Get || method == Method::Delete) && contentLength != 0) {
      return false;
    }
    state = contentLength ? State::Body : State::Ready;
    return true;
  }

  char *value = strchr(line_, ':');
  if (!value || value == line_) {
    return false;
  }
  *value++ = '\0';
  for (const char *name = line_; *name; ++name) {
    if (!headerNameCharacter(*name)) {
      return false;
    }
  }
  while (*value == ' ' || *value == '\t') {
    ++value;
  }
  char *end = value + strlen(value);
  while (end > value && (end[-1] == ' ' || end[-1] == '\t')) {
    *--end = '\0';
  }

  if (strcasecmp(line_, "Content-Length") == 0) {
    if (hasLength_) {
      return false;
    }
    hasLength_ = true;
    if (!readDecimal(value, sizeof(body), contentLength)) {
      state = contentLength > sizeof(body) ? State::TooLarge : State::Invalid;
      return false;
    }
  } else if (strcasecmp(line_, "Host") == 0) {
    if (hasHost_ || !*value || strlen(value) >= sizeof(host)) {
      return false;
    }
    strcpy(host, value);
    hasHost_ = true;
  } else if (strcasecmp(line_, "Transfer-Encoding") == 0 || strcasecmp(line_, "Expect") == 0) {
    return false;
  } else if (strcasecmp(line_, "Connection") == 0 && strcasecmp(value, "keep-alive") != 0) {
    closeConnection = true;
  }
  return true;
}

bool DmxHttpRequest::put(uint8_t byte) {
  if (state == State::Body) {
    body[bodyLength_++] = byte;
    if (bodyLength_ == contentLength) {
      state = State::Ready;
    }
    return state == State::Ready;
  }
  if (state != State::Start && state != State::Headers) {
    return true;
  }
  if (++headerBytes_ > 1024 || (lineLength_ == sizeof(line_) - 1 && byte != '\r' && byte != '\n')) {
    state = State::TooLarge;
  } else if (carriageReturn_) {
    if (byte != '\n') {
      state = State::Invalid;
    } else {
      line_[lineLength_] = '\0';
      if (!finishLine() && (state == State::Start || state == State::Headers)) {
        state = State::Invalid;
      }
      lineLength_ = 0;
      carriageReturn_ = false;
    }
  } else if (byte == '\r') {
    carriageReturn_ = true;
  } else if ((byte < 0x20 && byte != '\t') || byte > 0x7e) {
    state = State::Invalid;
  } else {
    line_[lineLength_++] = static_cast<char>(byte);
  }
  return state != State::Start && state != State::Headers && state != State::Body;
}
