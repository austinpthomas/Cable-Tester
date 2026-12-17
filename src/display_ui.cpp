#include "display_ui.h"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <stdio.h>

#include "config.h"
#include "fault_eval.h"
#include "pins.h"
#include "poe_sense.h"

static Adafruit_SSD1306 display(128, 64, &Wire, -1);
static bool awake = false;
static bool present = false;

static void beginFrame(const char *title) {
  if (!present) {
    return;
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println(title);
  display.drawLine(0, 9, 127, 9, SSD1306_WHITE);
  display.setCursor(0, 12);
}

static void endFrame() {
  if (present && awake) {
    display.display();
  }
}

void displayBegin() {
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  present = display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR);
  awake = present;
  if (!present) {
    return;
  }
  display.clearDisplay();
  display.display();
  display.ssd1306_command(SSD1306_DISPLAYON);
}

void displayWake() {
  if (!present) {
    return;
  }
  display.ssd1306_command(SSD1306_DISPLAYON);
  awake = true;
}

void displaySleep() {
  if (!present) {
    return;
  }
  display.ssd1306_command(SSD1306_DISPLAYOFF);
  awake = false;
}

bool displayIsAwake() { return awake; }

void displayBootHold(uint32_t held_ms, uint32_t need_ms) {
  beginFrame("HOLD TO POWER ON");
  display.println("Keep button held");
  display.printf("%lu / %lu ms\n", (unsigned long)held_ms, (unsigned long)need_ms);
  display.println("Release = no latch");
  const int width = need_ms == 0 ? 0 : (int)((held_ms * 120UL) / need_ms);
  display.drawRect(0, 52, 124, 8, SSD1306_WHITE);
  display.fillRect(2, 54, width > 120 ? 120 : width, 4, SSD1306_WHITE);
  endFrame();
}

static void printMapRow(const TestResult &result, uint8_t first_pin) {
  char row[22];
  char *out = row;
  for (uint8_t i = 0; i < 4; ++i) {
    const uint8_t local_pin = (uint8_t)(first_pin + i);
    const uint8_t far_pin = result.far_of_local[local_pin - 1];
    if (i > 0) {
      *out++ = ' ';
    }
    *out++ = (char)('0' + local_pin);
    *out++ = '-';
    *out++ = (far_pin <= 9) ? (char)('0' + far_pin) : '*';
  }
  *out = '\0';
  display.println(row);
}

void displayResult(const TestResult &result, bool latched) {
  beginFrame(result.pass ? "PASS" : "FAULT");
  display.println(faultKindLabel(result.primary));
  display.println(result.line_a);
  display.println(result.line_b);
  if (result.valid && result.primary != FaultKind::NoRemote &&
      result.primary != FaultKind::Collision) {
    printMapRow(result, 1);
    printMapRow(result, 5);
  }
  display.println(latched ? "RESULT LATCHED" : "RESULT LIVE");
  if (result.from_remote) {
    display.println("SOURCE FAR END");
  }
  endFrame();
}

void displayListening(bool screen_awake, bool result_latched, bool jack_present,
                      const PoeReading &poe, const TestResult &latched) {
  beginFrame("LISTENING");
  display.println(screen_awake ? "OLED AWAKE" : "OLED SLEEP");
  display.println(result_latched ? "RESULT LATCHED" : "RESULT NONE");
  display.println(jack_present ? "JACK SEATED" : "JACK OPEN");
  if (result_latched && latched.valid) {
    display.println(faultKindLabel(latched.primary));
    display.println(latched.line_b);
  } else {
    display.println(poe.live ? "POE LIVE" : "POE CLEAR");
    display.println("CLICK WAKE / HOLD TEST");
  }
  display.println("3S HOLD POWERS OFF");
  endFrame();
}

void displayArming(uint32_t remain_ms) {
  beginFrame("POE CHECK");
  display.println("DRIVES HELD SAFE");
  display.println("LISTEN FOR PEER");
  display.printf("SEND IN %lu ms\n", (unsigned long)remain_ms);
  endFrame();
}

void displayTesting(uint8_t active_pin, uint32_t remain_ms, bool remote_pass) {
  beginFrame("TESTING...");
  display.println("ACTIVE SENDER");
  if (active_pin == 0) {
    display.println("SYNC / PAIR CHECK");
  } else {
    display.printf("PIN %u OF 8\n", (unsigned)active_pin);
  }
  display.printf("WINDOW %lu ms\n", (unsigned long)remain_ms);
  display.println(remote_pass ? "FAR END SEEN" : "WAITING ECHO");
  display.println("POE CHECK OK");
  endFrame();
}

void displayReceiving(uint8_t step_pin) {
  beginFrame("TESTING...");
  display.println("FAR-END RECEIVER");
  display.println("ECHOING PULSES");
  if (step_pin == 0) {
    display.println("WAIT FOR STEP");
  } else {
    display.printf("SENDER PIN %u\n", (unsigned)step_pin);
  }
  display.println("LOCAL DRIVE IDLE");
  endFrame();
}

void displayPoeLive(const PoeReading &poe) {
  char mode_line[22];
  char volt_line[22];
  poeSenseFormat(poe, mode_line, volt_line);
  beginFrame("*** POE LIVE ***");
  display.println(mode_line);
  display.println(volt_line);
  display.println(poe.four_pair ? "PAIRS 4-PAIR" : "PAIRS SEE MODE");
  display.println("DRIVE LOCKED");
  display.println("NO CONTINUITY TX");
  display.println("REMOVE POE FIRST");
  endFrame();
}

void displayShutdown() {
  beginFrame("POWER OFF");
  display.println("DRIVES DISABLED");
  display.println("LATCH RELEASING");
  display.println("SAFE TO RELEASE");
  endFrame();
}

void displayMessage(const char *line_a, const char *line_b) {
  beginFrame("CABLE TESTER");
  display.println(line_a);
  display.println(line_b);
  endFrame();
}
