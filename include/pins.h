#pragma once

// Pin map for the 38-pin ESP-WROOM-32 board used on both tester ends.
// Strapping pins (GPIO 0, 2, 5, 12), USB serial (GPIO 1, 3), and
// input-only pins (GPIO 34-39) are kept off the RJ45 drive nets.

// 0.96" SSD1306 OLED, I2C address 0x3C.
static const int PIN_OLED_SDA = 21;
static const int PIN_OLED_SCL = 22;
static const uint8_t OLED_I2C_ADDR = 0x3C;

// PoE sense on ADC1. Input-only pins, fed by high-resistance dividers.
// Mode A: RJ45 pairs 1-2 and 3-6. Mode B: pairs 4-5 and 7-8.
static const int PIN_POE_MODE_A = 34;
static const int PIN_POE_MODE_B = 35;

// Single control button to GND. Firmware enables the internal pull-up.
static const int PIN_BUTTON = 23;

// High-side power-latch hold. Driven immediately in initVariant().
// GPIO 32 is not a strapping pin and is unused by the cable nets.
static const int PIN_POWER_HOLD = 32;

// RJ45 jack-detect switch. Active level is set in config.h.
static const int PIN_JACK_DETECT = 33;

// RJ45 conductors 1..8. All are bidirectional outputs when a scan is safe.
static const int PIN_RJ45_COUNT = 8;
static const int PIN_RJ45[PIN_RJ45_COUNT] = {
    13,  // pin 1
    14,  // pin 2
    27,  // pin 3
    26,  // pin 4
    25,  // pin 5
    4,   // pin 6
    18,  // pin 7
    19   // pin 8
};

// GPIO 16 (RX2) and GPIO 17 (TX2) are left free for optional bench debug.
