#pragma once

#if defined(DMX_ENABLE_NETWORK_API)
bool mountPairingStore();
bool loadOrCreatePairingCode(const char *ssid, char (&code)[7]);
#endif
