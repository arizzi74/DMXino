#pragma once

#include <Arduino.h>

namespace DmxOutput {
constexpr uint16_t slotCount = 512;

void holdDisabled();
bool begin();
bool setSlot(uint16_t channel, uint8_t level);
void replaceUniverse(const uint8_t (&slots)[slotCount]);
void copyUniverse(uint8_t (&slots)[slotCount]);
uint32_t completedFrames();
#if defined(DMX_USB_SLOT_TEST)
bool driverEnabled();
#endif
}
