#include <unity.h>

#include "config.h"
#include "state_machine.h"

void setUp() {}
void tearDown() {}

static PoeReading clearPoe() {
  PoeReading poe;
  poe.mode_a_v = 0.2f;
  poe.mode_b_v = 0.1f;
  poe.mode_a_live = false;
  poe.mode_b_live = false;
  poe.live = false;
  poe.four_pair = false;
  return poe;
}

static PoeReading liveModeA() {
  PoeReading poe = clearPoe();
  poe.mode_a_v = 48.0f;
  poe.mode_a_live = true;
  poe.live = true;
  return poe;
}

static SmEvent eventOf(SmEventType type, uint32_t now_ms) {
  SmEvent event;
  event.type = type;
  event.now_ms = now_ms;
  event.jack_present = false;
  event.poe = clearPoe();
  clearTestResult(event.result);
  return event;
}

static void bootToListening(StateMachine &sm) {
  smInit(sm, 0);
  SmEvent boot = eventOf(SmEventType::BootQualified, 10);
  smHandle(sm, boot);
}

void test_early_release_cuts_power() {
  StateMachine sm;
  smInit(sm, 0);
  const SmActions actions = smHandle(sm, eventOf(SmEventType::BootReleasedEarly, 400));
  TEST_ASSERT_TRUE(actions.cut_power);
  TEST_ASSERT_EQUAL(TesterMode::BootHold, sm.mode);
}

void test_boot_hold_enters_listening() {
  StateMachine sm;
  bootToListening(sm);
  TEST_ASSERT_EQUAL(TesterMode::Listening, sm.mode);
  TEST_ASSERT_TRUE(sm.boot_qualified);
}

void test_short_click_does_not_start_scan() {
  StateMachine sm;
  bootToListening(sm);
  sm.screen_awake = false;
  const SmActions actions = smHandle(sm, eventOf(SmEventType::ShortClick, 1000));
  TEST_ASSERT_EQUAL(TesterMode::Listening, sm.mode);
  TEST_ASSERT_TRUE(actions.wake_screen);
  TEST_ASSERT_TRUE(actions.refresh_display);
  TEST_ASSERT_FALSE(actions.begin_arming);
  TEST_ASSERT_FALSE(actions.begin_sender_scan);
}

void test_start_request_arms_when_poe_clear() {
  StateMachine sm;
  bootToListening(sm);
  const SmActions actions = smHandle(sm, eventOf(SmEventType::StartRequest, 1200));
  TEST_ASSERT_EQUAL(TesterMode::Arming, sm.mode);
  TEST_ASSERT_TRUE(actions.begin_arming);
}

void test_live_poe_locks_out_before_scan() {
  StateMachine sm;
  bootToListening(sm);
  SmEvent start = eventOf(SmEventType::StartRequest, 1500);
  start.poe = liveModeA();
  const SmActions actions = smHandle(sm, start);
  TEST_ASSERT_EQUAL(TesterMode::PoeAlert, sm.mode);
  TEST_ASSERT_TRUE(actions.lock_drives);
  TEST_ASSERT_FALSE(actions.begin_sender_scan);
}

void test_jack_insert_with_poe_alerts() {
  StateMachine sm;
  bootToListening(sm);
  SmEvent jack = eventOf(SmEventType::JackSettled, 2000);
  jack.jack_present = true;
  jack.poe = liveModeA();
  const SmActions actions = smHandle(sm, jack);
  TEST_ASSERT_EQUAL(TesterMode::PoeAlert, sm.mode);
  TEST_ASSERT_TRUE(actions.lock_drives);
}

void test_sender_window_returns_to_listening_and_keeps_latch() {
  StateMachine sm;
  bootToListening(sm);
  smHandle(sm, eventOf(SmEventType::StartRequest, 100));
  smHandle(sm, eventOf(SmEventType::ArmingDone, 400));
  TEST_ASSERT_EQUAL(TesterMode::Testing, sm.mode);

  SmEvent done = eventOf(SmEventType::TestComplete, 900);
  done.result.valid = true;
  done.result.pass = true;
  done.result.primary = FaultKind::PassStraight;
  smHandle(sm, done);
  TEST_ASSERT_TRUE(sm.result_latched);

  smHandle(sm, eventOf(SmEventType::Tick, 400 + TEST_WINDOW_MS));
  TEST_ASSERT_EQUAL(TesterMode::Listening, sm.mode);
  TEST_ASSERT_TRUE(sm.result_latched);
  TEST_ASSERT_TRUE(sm.latched.pass);
}

void test_power_off_hold_enters_shutdown() {
  StateMachine sm;
  bootToListening(sm);
  const SmActions actions = smHandle(sm, eventOf(SmEventType::PowerOff, 5000));
  TEST_ASSERT_EQUAL(TesterMode::Shutdown, sm.mode);
  TEST_ASSERT_TRUE(actions.shutdown_now);
  TEST_ASSERT_TRUE(actions.lock_drives);

  const SmActions later = smHandle(sm, eventOf(SmEventType::Tick, 5000 + SHUTDOWN_SCREEN_MS));
  TEST_ASSERT_TRUE(later.cut_power);
}

void test_incoming_pulse_becomes_receiver() {
  StateMachine sm;
  bootToListening(sm);
  const SmActions actions = smHandle(sm, eventOf(SmEventType::IncomingStart, 3000));
  TEST_ASSERT_EQUAL(TesterMode::Receiving, sm.mode);
  TEST_ASSERT_TRUE(actions.begin_receiver);
}

void test_screen_sleeps_only_while_listening() {
  StateMachine sm;
  bootToListening(sm);
  sm.last_wake_ms = 0;
  sm.screen_awake = true;
  const SmActions actions = smHandle(sm, eventOf(SmEventType::Tick, SCREEN_WAKE_MS));
  TEST_ASSERT_FALSE(sm.screen_awake);
  TEST_ASSERT_TRUE(actions.sleep_screen);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_early_release_cuts_power);
  RUN_TEST(test_boot_hold_enters_listening);
  RUN_TEST(test_short_click_does_not_start_scan);
  RUN_TEST(test_start_request_arms_when_poe_clear);
  RUN_TEST(test_live_poe_locks_out_before_scan);
  RUN_TEST(test_jack_insert_with_poe_alerts);
  RUN_TEST(test_sender_window_returns_to_listening_and_keeps_latch);
  RUN_TEST(test_power_off_hold_enters_shutdown);
  RUN_TEST(test_incoming_pulse_becomes_receiver);
  RUN_TEST(test_screen_sleeps_only_while_listening);
  return UNITY_END();
}
