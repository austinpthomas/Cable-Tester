#pragma once

#include "types.h"

void displayBegin();
void displayWake();
void displaySleep();
bool displayIsAwake();

void displayBootHold(uint32_t held_ms, uint32_t need_ms);
void displayListening(bool screen_awake, bool result_latched, bool jack_present,
                      const PoeReading &poe, const TestResult &latched);
void displayArming(uint32_t remain_ms);
void displayTesting(uint8_t active_pin, uint32_t remain_ms, bool remote_pass);
void displayReceiving(uint8_t step_pin);
void displayResult(const TestResult &result, bool latched);
void displayPoeLive(const PoeReading &poe);
void displayShutdown();
void displayMessage(const char *line_a, const char *line_b);
