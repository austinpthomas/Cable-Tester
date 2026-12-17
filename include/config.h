#pragma once

#include <stdint.h>

// Central timing, threshold, and behavior constants.
// Pin numbers live in pins.h.

// PoE lockout. IEEE 802.3af operating voltage is about 37-57 V.
// 12 V is above residual noise and below a live PSE feed.
static const float POE_THRESHOLD_V = 12.0f;

// Vpoe = Vadc * DIVIDER_RATIO.
// Example divider: 180 kOhm top, 10 kOhm bottom => ratio 19.0.
// 57 V then lands near 3.0 V, inside the ESP32 3.3 V ADC limit.
static const float DIVIDER_RATIO = 19.0f;
static const float ADC_REF_V = 3.3f;
static const int ADC_MAX_COUNTS = 4095;
static const int POE_ADC_SAMPLES = 8;

// Active-sender window. The scan itself finishes sooner; the unit stays
// the sender until this timer expires, then returns to Listening.
static const uint32_t TEST_WINDOW_MS = 3000;

static const uint32_t DEBOUNCE_MS = 40;
static const uint32_t SHORT_CLICK_MS = 500;
static const uint32_t POWER_ON_HOLD_MS = 2000;
static const uint32_t POWER_OFF_HOLD_MS = 3000;

// OLED stays lit this long after the last wake, scan, or alert.
static const uint32_t SCREEN_WAKE_MS = 15000;

// Jack-detect settle after the switch changes state.
static const uint32_t CABLE_SETTLE_MS = 35;

// Jack switch pulls the detect pin to GND when a plug is seated.
static const bool JACK_ACTIVE_LOW = true;

// Power-hold GPIO level that keeps the high-side latch closed.
static const bool POWER_HOLD_ACTIVE_HIGH = true;

// Listen this long after a trigger before claiming the sender role.
// A MAC-derived extra delay separates two ends that start together.
static const uint32_t LISTEN_BEFORE_SEND_MS = 180;
static const uint32_t SEND_BACKOFF_SPAN_MS = 120;

// Wired pulse protocol. Times are sized so one 8-pin scan fits in TEST_WINDOW_MS.
static const uint32_t START_PULSE_MS = 24;
static const uint32_t START_GAP_MS = 12;
static const uint32_t DRIVE_MS = 10;
static const uint32_t TURNAROUND_MS = 6;
static const uint32_t ECHO_SLOT_MS = 8;
static const uint32_t STEP_GAP_MS = 8;
static const uint32_t RECEIVE_IDLE_TIMEOUT_MS = 80;

// Best-effort split-pair check using pair discharge time.
// A ratio above this between the two wires of a pair flags SPLIT PAIR.
static const bool SPLIT_PAIR_CHECK_ENABLE = true;
static const float SPLIT_PAIR_RATIO = 2.8f;
static const uint32_t SPLIT_PAIR_TIMEOUT_US = 2500;

static const uint32_t SHUTDOWN_SCREEN_MS = 900;
static const uint32_t BOOT_SCREEN_REFRESH_MS = 100;
