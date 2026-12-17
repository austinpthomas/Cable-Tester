#include "state_machine.h"

#include "config.h"

static SmActions noActions() {
  SmActions actions;
  actions.wake_screen = false;
  actions.sleep_screen = false;
  actions.refresh_display = false;
  actions.begin_arming = false;
  actions.begin_sender_scan = false;
  actions.begin_receiver = false;
  actions.abort_scan = false;
  actions.lock_drives = false;
  actions.release_drives_to_listen = false;
  actions.latch_result = false;
  actions.shutdown_now = false;
  actions.cut_power = false;
  return actions;
}

static void wake(StateMachine &sm, SmActions &actions, uint32_t now_ms) {
  sm.screen_awake = true;
  sm.last_wake_ms = now_ms;
  actions.wake_screen = true;
  actions.refresh_display = true;
}

static void enterMode(StateMachine &sm, TesterMode mode, uint32_t now_ms) {
  sm.mode = mode;
  sm.mode_started_ms = now_ms;
}

static void enterPoeAlert(StateMachine &sm, SmActions &actions, uint32_t now_ms) {
  enterMode(sm, TesterMode::PoeAlert, now_ms);
  actions.abort_scan = true;
  actions.lock_drives = true;
  wake(sm, actions, now_ms);
}

static void enterListening(StateMachine &sm, SmActions &actions, uint32_t now_ms) {
  enterMode(sm, TesterMode::Listening, now_ms);
  actions.release_drives_to_listen = true;
  actions.refresh_display = true;
}

void smInit(StateMachine &sm, uint32_t now_ms) {
  sm.mode = TesterMode::BootHold;
  sm.screen_awake = true;
  sm.result_latched = false;
  sm.jack_present = false;
  sm.boot_qualified = false;
  sm.poe.mode_a_v = 0;
  sm.poe.mode_b_v = 0;
  sm.poe.mode_a_live = false;
  sm.poe.mode_b_live = false;
  sm.poe.live = false;
  sm.poe.four_pair = false;
  clearTestResult(sm.latched);
  sm.mode_started_ms = now_ms;
  sm.last_wake_ms = now_ms;
}

bool smScreenShouldStayOn(const StateMachine &sm) {
  return sm.mode == TesterMode::BootHold || sm.mode == TesterMode::Arming ||
         sm.mode == TesterMode::Testing || sm.mode == TesterMode::Receiving ||
         sm.mode == TesterMode::PoeAlert || sm.mode == TesterMode::Shutdown;
}

SmActions smHandle(StateMachine &sm, const SmEvent &event) {
  SmActions actions = noActions();

  if (event.type == SmEventType::PowerOff && sm.mode != TesterMode::BootHold &&
      sm.mode != TesterMode::Shutdown) {
    enterMode(sm, TesterMode::Shutdown, event.now_ms);
    actions.abort_scan = true;
    actions.lock_drives = true;
    actions.shutdown_now = true;
    wake(sm, actions, event.now_ms);
    return actions;
  }

  if (event.type == SmEventType::PoeSample) {
    sm.poe = event.poe;
  }
  if (event.type == SmEventType::JackSettled) {
    sm.jack_present = event.jack_present;
  }
  if (event.type == SmEventType::JackRemoved) {
    sm.jack_present = false;
  }

  switch (sm.mode) {
    case TesterMode::BootHold:
      if (event.type == SmEventType::BootReleasedEarly) {
        actions.cut_power = true;
        actions.lock_drives = true;
      } else if (event.type == SmEventType::BootQualified) {
        sm.boot_qualified = true;
        enterListening(sm, actions, event.now_ms);
        wake(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::Tick) {
        actions.refresh_display = true;
      }
      break;

    case TesterMode::Listening:
      if (event.type == SmEventType::ShortClick) {
        // Wake and redraw the latched status. Do not start a continuity scan.
        wake(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::StartRequest ||
                 (event.type == SmEventType::JackSettled && event.jack_present)) {
        if (event.poe.live || sm.poe.live) {
          sm.poe = event.poe.live ? event.poe : sm.poe;
          enterPoeAlert(sm, actions, event.now_ms);
        } else {
          enterMode(sm, TesterMode::Arming, event.now_ms);
          actions.begin_arming = true;
          actions.lock_drives = false;
          wake(sm, actions, event.now_ms);
        }
      } else if (event.type == SmEventType::IncomingStart) {
        if (sm.poe.live) {
          enterPoeAlert(sm, actions, event.now_ms);
        } else {
          enterMode(sm, TesterMode::Receiving, event.now_ms);
          actions.begin_receiver = true;
          wake(sm, actions, event.now_ms);
        }
      } else if ((event.type == SmEventType::PoeSample || event.type == SmEventType::JackSettled) &&
                 sm.poe.live && sm.jack_present) {
        enterPoeAlert(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::Tick) {
        if (!smScreenShouldStayOn(sm) && sm.screen_awake &&
            (event.now_ms - sm.last_wake_ms) >= SCREEN_WAKE_MS) {
          sm.screen_awake = false;
          actions.sleep_screen = true;
        }
      }
      break;

    case TesterMode::Arming:
      if (event.type == SmEventType::PoeSample && event.poe.live) {
        enterPoeAlert(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::IncomingStart) {
        // Far end claimed the cable first. Become the responder.
        enterMode(sm, TesterMode::Receiving, event.now_ms);
        actions.begin_receiver = true;
        wake(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::ArmingDone) {
        if (sm.poe.live) {
          enterPoeAlert(sm, actions, event.now_ms);
        } else {
          enterMode(sm, TesterMode::Testing, event.now_ms);
          actions.begin_sender_scan = true;
          wake(sm, actions, event.now_ms);
        }
      } else if (event.type == SmEventType::ShortClick) {
        wake(sm, actions, event.now_ms);
      }
      break;

    case TesterMode::Testing:
      if (event.type == SmEventType::PoeSample && event.poe.live) {
        enterPoeAlert(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::TestComplete) {
        sm.latched = event.result;
        sm.result_latched = event.result.valid;
        actions.latch_result = true;
        actions.refresh_display = true;
      } else if (event.type == SmEventType::Tick &&
                 (event.now_ms - sm.mode_started_ms) >= TEST_WINDOW_MS) {
        enterListening(sm, actions, event.now_ms);
        wake(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::ShortClick) {
        // Refresh only. The active window keeps running.
        wake(sm, actions, event.now_ms);
      }
      break;

    case TesterMode::Receiving:
      if (event.type == SmEventType::PoeSample && event.poe.live) {
        enterPoeAlert(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::ReceiveComplete) {
        sm.latched = event.result;
        sm.result_latched = event.result.valid;
        actions.latch_result = true;
        enterListening(sm, actions, event.now_ms);
        wake(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::Tick &&
                 (event.now_ms - sm.mode_started_ms) >= (TEST_WINDOW_MS + 500)) {
        // Sender window plus a small margin. Drop back to Listening if the
        // far-end frame never finishes.
        enterListening(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::ShortClick) {
        wake(sm, actions, event.now_ms);
      }
      break;

    case TesterMode::PoeAlert:
      if (event.type == SmEventType::PoeSample) {
        sm.poe = event.poe;
        if (!event.poe.live) {
          enterListening(sm, actions, event.now_ms);
          wake(sm, actions, event.now_ms);
        } else {
          actions.lock_drives = true;
          actions.refresh_display = true;
        }
      } else if (event.type == SmEventType::ShortClick) {
        wake(sm, actions, event.now_ms);
      } else if (event.type == SmEventType::StartRequest ||
                 event.type == SmEventType::IncomingStart) {
        // Stay locked out while the sample still says live.
        actions.lock_drives = true;
        wake(sm, actions, event.now_ms);
      }
      break;

    case TesterMode::Shutdown:
      if (event.type == SmEventType::Tick &&
          (event.now_ms - sm.mode_started_ms) >= SHUTDOWN_SCREEN_MS) {
        actions.cut_power = true;
      }
      break;
  }

  return actions;
}
