#pragma once

#include <stdint.h>

enum class ButtonEvent : uint8_t {
  None = 0,
  ShortClick,
  StartRequest,
  PowerOff
};

void powerHoldAssert();
void powerHoldRelease();
void buttonPowerBegin();
bool buttonIsPressed();

// Blocking boot qualification. Returns true when the hold reached POWER_ON_HOLD_MS.
// onProgress is optional and may be null. held_ms is the continuous hold so far.
bool buttonPowerQualifyBoot(void (*onProgress)(uint32_t held_ms));

ButtonEvent buttonPowerUpdate(uint32_t now_ms);
void buttonPowerRequestOff();
