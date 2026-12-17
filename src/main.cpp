#include <Arduino.h>

#include "button_power.h"
#include "cable_tester.h"
#include "config.h"
#include "display_ui.h"
#include "pins.h"
#include "poe_sense.h"
#include "state_machine.h"

// Earliest user-code point on ESP32 Arduino: close the power latch before setup().
void initVariant() { powerHoldAssert(); }

static StateMachine g_sm;
static bool g_jack_raw = false;
static bool g_jack_stable = false;
static uint32_t g_jack_changed_ms = 0;
static bool g_jack_event_pending = false;
static bool g_jack_event_present = false;

static bool g_arming = false;
static uint32_t g_arm_deadline_ms = 0;
static uint32_t g_last_draw_ms = 0;
static bool g_dirty = true;

static bool jackRawPresent() {
  const int level = digitalRead(PIN_JACK_DETECT);
  return JACK_ACTIVE_LOW ? (level == LOW) : (level == HIGH);
}

static uint32_t sendBackoffMs() {
  const uint64_t mac = ESP.getEfuseMac();
  const uint32_t mix = (uint32_t)(mac ^ (mac >> 32));
  return (mix % (SEND_BACKOFF_SPAN_MS + 1));
}

static SmEvent makeEvent(SmEventType type, uint32_t now_ms) {
  SmEvent event;
  event.type = type;
  event.now_ms = now_ms;
  event.jack_present = g_jack_stable;
  event.poe = poeSenseRead();
  clearTestResult(event.result);
  return event;
}

static void applyActions(const SmActions &actions, uint32_t now_ms) {
  if (actions.wake_screen) {
    displayWake();
  }
  if (actions.sleep_screen) {
    displaySleep();
  }
  if (actions.lock_drives) {
    cableTesterLockout();
  }
  if (actions.abort_scan) {
    cableTesterAbort(now_ms);
  }
  if (actions.release_drives_to_listen && !cableTesterDrivesLocked()) {
    cableTesterListenSafe();
  }
  if (actions.begin_arming) {
    // Confirm PoE is absent before any continuity pin is driven.
    const PoeReading poe = poeSenseRead();
    if (poe.live) {
      cableTesterLockout();
      g_arming = false;
    } else {
      cableTesterListenSafe();
      g_arming = true;
      g_arm_deadline_ms = now_ms + LISTEN_BEFORE_SEND_MS + sendBackoffMs();
    }
  }
  if (actions.begin_receiver) {
    g_arming = false;
    cableTesterStartReceiver(now_ms);
  }
  if (actions.begin_sender_scan) {
    g_arming = false;
    const PoeReading poe = poeSenseRead();
    if (poe.live) {
      cableTesterLockout();
    } else {
      cableTesterStartSender(now_ms);
    }
  }
  if (actions.shutdown_now) {
    g_arming = false;
    cableTesterLockout();
    displayWake();
    displayShutdown();
  }
  if (actions.cut_power) {
    cableTesterLockout();
    buttonPowerRequestOff();
  }
  if (actions.refresh_display || actions.latch_result || actions.wake_screen) {
    g_dirty = true;
  }
}

static void dispatch(const SmEvent &event) {
  const SmActions actions = smHandle(g_sm, event);
  applyActions(actions, event.now_ms);
}

static void pollJack(uint32_t now_ms) {
  const bool raw = jackRawPresent();
  if (raw != g_jack_raw) {
    g_jack_raw = raw;
    g_jack_changed_ms = now_ms;
  }
  if (raw != g_jack_stable && (now_ms - g_jack_changed_ms) >= CABLE_SETTLE_MS) {
    g_jack_stable = raw;
    g_jack_event_pending = true;
    g_jack_event_present = raw;
  }
}

static void drawNow(uint32_t now_ms) {
  if (!displayIsAwake() && g_sm.mode != TesterMode::Shutdown) {
    return;
  }

  switch (g_sm.mode) {
    case TesterMode::BootHold:
      break;
    case TesterMode::Listening:
      displayListening(g_sm.screen_awake, g_sm.result_latched, g_sm.jack_present, g_sm.poe,
                       g_sm.latched);
      break;
    case TesterMode::Arming: {
      const uint32_t remain =
          (now_ms >= g_arm_deadline_ms) ? 0 : (g_arm_deadline_ms - now_ms);
      displayArming(remain);
      break;
    }
    case TesterMode::Testing: {
      const uint32_t elapsed = now_ms - g_sm.mode_started_ms;
      const uint32_t remain = elapsed >= TEST_WINDOW_MS ? 0 : (TEST_WINDOW_MS - elapsed);
      if (g_sm.result_latched && !cableTesterBusy()) {
        displayResult(g_sm.latched, true);
      } else {
        displayTesting(cableTesterActivePin(), remain, cableTesterObservation().remote_seen);
      }
      break;
    }
    case TesterMode::Receiving:
      displayReceiving(cableTesterActivePin());
      break;
    case TesterMode::PoeAlert:
      displayPoeLive(g_sm.poe);
      break;
    case TesterMode::Shutdown:
      displayShutdown();
      break;
  }
  g_last_draw_ms = now_ms;
  g_dirty = false;
}

void setup() {
  powerHoldAssert();
  Serial.begin(115200);
  buttonPowerBegin();
  pinMode(PIN_JACK_DETECT, JACK_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);

  // Continuity pins stay non-driving until a scan is explicitly allowed.
  cableTesterBegin();
  poeSenseBegin();
  displayBegin();

  smInit(g_sm, millis());
  displayBootHold(0, POWER_ON_HOLD_MS);

  const bool qualified = buttonPowerQualifyBoot([](uint32_t held_ms) {
    static uint32_t last_draw = 0;
    if ((millis() - last_draw) >= BOOT_SCREEN_REFRESH_MS) {
      last_draw = millis();
      displayBootHold(held_ms, POWER_ON_HOLD_MS);
    }
  });

  SmEvent boot = makeEvent(qualified ? SmEventType::BootQualified : SmEventType::BootReleasedEarly,
                           millis());
  dispatch(boot);

  if (!qualified) {
    displayMessage("POWER HOLD OFF", "RELEASED TOO SOON");
    cableTesterLockout();
    powerHoldRelease();
    while (true) {
      delay(100);
    }
  }

  g_jack_raw = jackRawPresent();
  g_jack_stable = g_jack_raw;
  g_jack_changed_ms = millis();
  g_dirty = true;

  Serial.println("Cable tester listening");
}

void loop() {
  const uint32_t now = millis();

  const ButtonEvent button = buttonPowerUpdate(now);
  if (button == ButtonEvent::PowerOff) {
    dispatch(makeEvent(SmEventType::PowerOff, now));
  } else if (button == ButtonEvent::ShortClick) {
    dispatch(makeEvent(SmEventType::ShortClick, now));
  } else if (button == ButtonEvent::StartRequest) {
    dispatch(makeEvent(SmEventType::StartRequest, now));
  }

  pollJack(now);
  if (g_jack_event_pending) {
    g_jack_event_pending = false;
    SmEvent jack = makeEvent(g_jack_event_present ? SmEventType::JackSettled : SmEventType::JackRemoved,
                             now);
    // Plug-in always carries a fresh PoE sample taken after the settle delay.
    jack.poe = poeSenseRead();
    jack.jack_present = g_jack_event_present;
    dispatch(jack);
  }

  SmEvent poe_event = makeEvent(SmEventType::PoeSample, now);
  dispatch(poe_event);

  if (g_arming && g_sm.mode == TesterMode::Arming) {
    if (cableTesterSawIncoming(now)) {
      dispatch(makeEvent(SmEventType::IncomingStart, now));
    } else if (now >= g_arm_deadline_ms) {
      SmEvent done = makeEvent(SmEventType::ArmingDone, now);
      done.poe = poeSenseRead();
      if (done.poe.live) {
        dispatch(makeEvent(SmEventType::PoeSample, now));
      } else {
        dispatch(done);
      }
    }
  } else if (g_sm.mode == TesterMode::Listening && cableTesterSawIncoming(now)) {
    dispatch(makeEvent(SmEventType::IncomingStart, now));
  }

  const PoeReading live_poe = g_sm.poe;
  cableTesterUpdate(now, live_poe);

  TestResult result;
  if (cableTesterTakeResult(result)) {
    SmEvent done = makeEvent(g_sm.mode == TesterMode::Receiving ? SmEventType::ReceiveComplete
                                                                : SmEventType::TestComplete,
                             now);
    done.result = result;
    dispatch(done);
  }

  dispatch(makeEvent(SmEventType::Tick, now));

  // OLED I2C frames are slow. Keep them out of the pulse windows.
  const bool timing_critical = cableTesterBusy();
  if (!timing_critical && displayIsAwake() &&
      (g_dirty || (now - g_last_draw_ms) >= 250)) {
    drawNow(now);
  }
}
