#include "DmxSetupPage.h"

#if defined(DMX_ENABLE_NETWORK_API)
#include <stdio.h>
#include <string.h>

namespace {

int hexDigit(uint8_t value) {
  if (value >= '0' && value <= '9') {
    return value - '0';
  }
  value |= 0x20;
  return value >= 'a' && value <= 'f' ? value - 'a' + 10 : -1;
}

bool decode(const uint8_t *data, size_t length, char *output, size_t capacity) {
  size_t written = 0;
  for (size_t i = 0; i < length; ++i) {
    uint8_t value = data[i];
    if (value == '+') {
      value = ' ';
    } else if (value == '%') {
      if (i + 2 >= length) {
        return false;
      }
      const int high = hexDigit(data[++i]);
      const int low = hexDigit(data[++i]);
      if (high < 0 || low < 0) {
        return false;
      }
      value = static_cast<uint8_t>((high << 4) | low);
    }
    if (!value || written >= capacity - 1) {
      return false;
    }
    output[written++] = value;
  }
  output[written] = '\0';
  return true;
}

}  // namespace

int renderDmxSetupPage(char *output, size_t capacity, const char *csrf) {
  return snprintf(output, capacity, R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>DMX Wi-Fi setup</title><style>
  *{box-sizing:border-box}body{margin:0;background:#10161d;color:#eef3f6;font:16px system-ui,sans-serif}
  main{max-width:29rem;margin:10vh auto;padding:1.5rem}
  h1{font-size:1.75rem}label{display:block;margin:1rem 0 .35rem}
  input,button{width:100%%;padding:.7rem;border:1px solid #687683;border-radius:.4rem;font:inherit}
  input{background:#18222d;color:inherit}button{margin-top:1.2rem;background:#b3e9d7;color:#102720;cursor:pointer}
</style><main><h1>Connect to Wi-Fi</h1>
<form method="post" action="/setup">
<input type="hidden" name="csrf" value="%s">
<label for="ssid">Network name (SSID)</label><input id="ssid" name="ssid" maxlength="32" required>
<label for="password">Wi-Fi password</label><input id="password" name="password" type="password" maxlength="63">
<button type="submit">Connect</button></form>
<p>The setup network closes once the controller joins Wi-Fi. Its new IP address appears on the OLED.</p>
</main></html>)HTML", csrf);
}

bool parseDmxSetupForm(const uint8_t *data, size_t length, const char *csrf,
                       char (&ssid)[33], char (&password)[65]) {
  uint8_t fields = 0;
  while (length) {
    const auto *separator = static_cast<const uint8_t *>(memchr(data, '&', length));
    const size_t fieldLength = separator ? static_cast<size_t>(separator - data) : length;
    const auto *value = static_cast<const uint8_t *>(memchr(data, '=', fieldLength));
    if (!value) {
      return false;
    }
    const size_t nameLength = value - data;
    const size_t valueLength = fieldLength - nameLength - 1;
    ++value;
    if (nameLength == 4 && memcmp(data, "ssid", 4) == 0 && !(fields & 1)) {
      if (!decode(value, valueLength, ssid, sizeof(ssid)) || !*ssid) {
        return false;
      }
      fields |= 1;
    } else if (nameLength == 8 && memcmp(data, "password", 8) == 0 && !(fields & 2)) {
      if (!decode(value, valueLength, password, sizeof(password))) {
        return false;
      }
      fields |= 2;
    } else if (nameLength == 4 && memcmp(data, "csrf", 4) == 0 && !(fields & 4)) {
      char submitted[33];
      if (!*csrf || !decode(value, valueLength, submitted, sizeof(submitted)) ||
          strcmp(submitted, csrf) != 0) {
        return false;
      }
      fields |= 4;
    } else {
      return false;
    }
    if (!separator) {
      return fields == 7;
    }
    data = separator + 1;
    length -= fieldLength + 1;
  }
  return false;
}
#endif
