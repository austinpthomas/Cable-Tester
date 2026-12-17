#include "poe_sense.h"

#include <Arduino.h>
#include <stdio.h>

#include "config.h"
#include "pins.h"

static float readDividedVolts(int pin) {
  uint32_t sum = 0;
  for (int i = 0; i < POE_ADC_SAMPLES; ++i) {
    sum += (uint32_t)analogRead(pin);
  }
  const float raw = (float)sum / (float)POE_ADC_SAMPLES;
  const float vadc = (raw / (float)ADC_MAX_COUNTS) * ADC_REF_V;
  return vadc * DIVIDER_RATIO;
}

void poeSenseBegin() {
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_POE_MODE_A, ADC_11db);
  analogSetPinAttenuation(PIN_POE_MODE_B, ADC_11db);
  pinMode(PIN_POE_MODE_A, INPUT);
  pinMode(PIN_POE_MODE_B, INPUT);
}

PoeReading poeSenseRead() {
  PoeReading reading;
  reading.mode_a_v = readDividedVolts(PIN_POE_MODE_A);
  reading.mode_b_v = readDividedVolts(PIN_POE_MODE_B);
  reading.mode_a_live = reading.mode_a_v >= POE_THRESHOLD_V;
  reading.mode_b_live = reading.mode_b_v >= POE_THRESHOLD_V;
  reading.live = reading.mode_a_live || reading.mode_b_live;
  reading.four_pair = reading.mode_a_live && reading.mode_b_live;
  return reading;
}

void poeSenseFormat(const PoeReading &reading, char *mode_line, char *volt_line) {
  if (reading.four_pair) {
    snprintf(mode_line, 22, "4-PAIR POE");
  } else if (reading.mode_a_live) {
    snprintf(mode_line, 22, "MODE A  1-2 / 3-6");
  } else if (reading.mode_b_live) {
    snprintf(mode_line, 22, "MODE B  4-5 / 7-8");
  } else {
    snprintf(mode_line, 22, "POE CLEAR");
  }
  snprintf(volt_line, 22, "A %4.1fV  B %4.1fV", reading.mode_a_v, reading.mode_b_v);
}
