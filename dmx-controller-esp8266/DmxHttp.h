#pragma once

#include <stddef.h>
#include <stdint.h>

struct DmxHttpRequest {
  enum class Method { Get, Put, Post, Delete, Other };
  enum class State { Start, Headers, Body, Ready, Invalid, TooLarge, LengthRequired };

  bool put(uint8_t byte);
  void reset();

  Method method = Method::Other;
  State state = State::Start;
  char path[48]{};
  char host[22]{};
  size_t contentLength = 0;
  uint8_t body[533]{};
  bool closeConnection = false;

private:
  bool finishLine();
  char line_[192]{};
  size_t lineLength_ = 0;
  size_t headerBytes_ = 0;
  size_t bodyLength_ = 0;
  bool carriageReturn_ = false;
  bool hasLength_ = false;
  bool hasHost_ = false;
};
