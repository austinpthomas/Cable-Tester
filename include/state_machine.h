#pragma once

#include "types.h"

enum class SmEventType : uint8_t {
  Tick = 0,
  ShortClick,
  StartRequest,
  PowerOff,
  JackSettled,
  JackRemoved,
  PoeSample,
  IncomingStart,
  ArmingDone,
  TestComplete,
  ReceiveComplete,
  BootQualified,
  BootReleasedEarly
};

struct SmEvent {
  SmEventType type;
  uint32_t now_ms;
  bool jack_present;
  PoeReading poe;
  TestResult result;
};

struct SmActions {
  bool wake_screen;
  bool sleep_screen;
  bool refresh_display;
  bool begin_arming;
  bool begin_sender_scan;
  bool begin_receiver;
  bool abort_scan;
  bool lock_drives;
  bool release_drives_to_listen;
  bool latch_result;
  bool shutdown_now;
  bool cut_power;
};

struct StateMachine {
  TesterMode mode;
  bool screen_awake;
  bool result_latched;
  bool jack_present;
  bool boot_qualified;
  PoeReading poe;
  TestResult latched;
  uint32_t mode_started_ms;
  uint32_t last_wake_ms;
};

void smInit(StateMachine &sm, uint32_t now_ms);
SmActions smHandle(StateMachine &sm, const SmEvent &event);
bool smScreenShouldStayOn(const StateMachine &sm);
