#include "DmxOutput.h"

#include <esp8266_peri.h>
#include <interrupts.h>

namespace {

constexpr uint8_t directionPin = 4;
constexpr uint8_t fifoTarget = 96;
constexpr uint16_t breakUs = 120;
constexpr uint16_t markAfterBreakUs = 16;
constexpr uint16_t refillIntervalUs = 1000;
constexpr uint16_t slotTimeUs = 44;
constexpr uint8_t timerTicksPerUs = 5;

enum class State : uint8_t { Break, MarkAfterBreak, Send, Drain };
State state;
uint16_t nextSlot;
uint8_t levels[2][DmxOutput::slotCount + 1]{};
volatile uint8_t activeBuffer;
volatile bool updatePending;
volatile uint32_t frameCount;

void IRAM_ATTR schedule(uint32_t microseconds) {
  timer1_write(microseconds * timerTicksPerUs);
}

uint8_t IRAM_ATTR queuedSlots() {
  return (USS(UART1) >> USTXC) & 0xff;
}

void IRAM_ATTR beginBreak() {
  if (updatePending) {
    activeBuffer ^= 1;
    updatePending = false;
  }
  USC0(UART1) |= 1 << UCBRK;
  state = State::Break;
  schedule(breakUs);
}

void IRAM_ATTR serviceDmx() {
  switch (state) {
    case State::Break:
      USC0(UART1) &= ~(1 << UCBRK);
      state = State::MarkAfterBreak;
      schedule(markAfterBreakUs);
      break;

    case State::MarkAfterBreak:
    case State::Send: {
      uint8_t queued = queuedSlots();
      while (queued < fifoTarget && nextSlot <= DmxOutput::slotCount) {
        USF(UART1) = levels[activeBuffer][nextSlot++];
        ++queued;
      }
      if (nextSlot <= DmxOutput::slotCount) {
        state = State::Send;
        schedule(refillIntervalUs);
      } else {
        // The FIFO count excludes the byte still in the shift register.
        state = State::Drain;
        schedule((queued + 2) * slotTimeUs);
      }
      break;
    }

    case State::Drain:
      if (const uint8_t queued = queuedSlots()) {
        schedule((queued + 2) * slotTimeUs);
      } else {
        ++frameCount;
        nextSlot = 0;
        beginBreak();
      }
      break;
  }
}

}  // namespace

namespace DmxOutput {

void holdDisabled() {
  digitalWrite(directionPin, LOW);
  pinMode(directionPin, OUTPUT);
}

bool begin() {
  Serial1.begin(250000, SERIAL_8N2, SERIAL_TX_ONLY);
  if (!Serial1) {
    return false;
  }
  nextSlot = 0;
  timer1_attachInterrupt(serviceDmx);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE);
  digitalWrite(directionPin, HIGH);
  beginBreak();
  return true;
}

bool setSlot(uint16_t channel, uint8_t level) {
  if (channel == 0 || channel > slotCount) {
    return false;
  }
  esp8266::InterruptLock lock;
  const uint8_t next = activeBuffer ^ 1;
  if (!updatePending) {
    memcpy(levels[next] + 1, levels[activeBuffer] + 1, slotCount);
  }
  levels[next][channel] = level;
  updatePending = true;
  return true;
}

void replaceUniverse(const uint8_t (&slots)[slotCount]) {
  esp8266::InterruptLock lock;
  memcpy(levels[activeBuffer ^ 1] + 1, slots, slotCount);
  updatePending = true;
}

void copyUniverse(uint8_t (&slots)[slotCount]) {
  esp8266::InterruptLock lock;
  memcpy(slots, levels[activeBuffer ^ static_cast<uint8_t>(updatePending)] + 1, slotCount);
}
uint32_t completedFrames() {
  return frameCount;
}

#if defined(DMX_USB_SLOT_TEST)
bool driverEnabled() {
  return digitalRead(directionPin) == HIGH;
}
#endif

}  // namespace DmxOutput
