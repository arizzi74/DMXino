#pragma once

#if defined(DMX_ENABLE_NETWORK_API)
#include <stddef.h>
#include <stdint.h>

int renderDmxSetupPage(char *output, size_t capacity, const char *csrf);
bool parseDmxSetupForm(const uint8_t *data, size_t length, const char *csrf,
                       char (&ssid)[33], char (&password)[65]);
#endif
