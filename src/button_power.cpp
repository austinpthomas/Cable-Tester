#include "button_power.h"

#include <Arduino.h>

#include "config.h"
#include "pins.h"

static bool stable_pressed = false;
static bool last_raw_pressed = false;
static uint32_t last_raw_change_ms = 0;
static bool tracking_press = false;
static uint32_t press_started_ms = 0;
static bool power_off_latched = false;

static int holdLevel(bool closed) {
  if (POWER_HOLD_ACTIVE_HIGH) {
    return closed ? HIGH : LOW;
  }
  return closed ? LOW : HIGH;
}

void powerHoldAssert() {
  pinMode(PIN_POWER_HOLD, OUTPUT);
  digitalWrite(PIN_POWER_HOLD, holdLevel(true));
}

void powerHoldRelease() {
  pinMode(PIN_POWER_HOLD, OUTPUT);
  digitalWrite(PIN_POWER_HOLD, holdLevel(false));
}

void buttonPowerBegin() {
  powerHoldAssert();
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  stable_pressed = digitalRead(PIN_BUTTON) == LOW;
  last_raw_pressed = stable_pressed;
  last_raw_change_ms = millis();
  tracking_press = false;
  power_off_latched = false;
}

bool buttonIsPressed() {
  return digitalRead(PIN_BUTTON) == LOW;
}

bool buttonPowerQualifyBoot(void (*onProgress)(uint32_t held_ms)) {
  const uint32_t started = millis();
  uint32_t released_since = 0;
  bool released = false;

  while ((millis() - started) < POWER_ON_HOLD_MS) {
    const uint32_t held = millis() - started;
    if (onProgress) {
      onProgress(held);
    }
    if (!buttonIsPressed()) {
      if (!released) {
        released = true;
        released_since = millis();
      } else if ((millis() - released_since) >= DEBOUNCE_MS) {
        return false;
      }
    } else {
      released = false;
    }
    delay(10);
  }
  return buttonIsPressed();
}

ButtonEvent buttonPowerUpdate(uint32_t now_ms) {
  const bool raw = buttonIsPressed();
  if (raw != last_raw_pressed) {
    last_raw_pressed = raw;
    last_raw_change_ms = now_ms;
  }

  if ((now_ms - last_raw_change_ms) >= DEBOUNCE_MS && raw != stable_pressed) {
    stable_pressed = raw;
    if (stable_pressed) {
      tracking_press = true;
      press_started_ms = now_ms;
      power_off_latched = false;
    } else if (tracking_press) {
      tracking_press = false;
      const uint32_t held = now_ms - press_started_ms;
      if (power_off_latched || held >= POWER_OFF_HOLD_MS) {
        return ButtonEvent::None;
      }
      if (held < SHORT_CLICK_MS) {
        return ButtonEvent::ShortClick;
      }
      return ButtonEvent::StartRequest;
    }
  }

  if (tracking_press && stable_pressed && !power_off_latched &&
      (now_ms - press_started_ms) >= POWER_OFF_HOLD_MS) {
    power_off_latched = true;
    tracking_press = false;
    return ButtonEvent::PowerOff;
  }

  return ButtonEvent::None;
}

void buttonPowerRequestOff() {
  powerHoldRelease();
}
