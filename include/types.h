#pragma once

#include <stdint.h>

static const uint8_t WIRE_COUNT = 8;

enum class FaultKind : uint8_t {
  None = 0,
  PassStraight,
  PassCrossover,
  Open,
  Short,
  Swap,
  SplitPair,
  NoRemote,
  PoeLive,
  Collision
};

enum class TesterMode : uint8_t {
  BootHold = 0,
  Listening,
  Arming,
  Testing,
  Receiving,
  PoeAlert,
  Shutdown
};

struct PoeReading {
  float mode_a_v;
  float mode_b_v;
  bool mode_a_live;
  bool mode_b_live;
  bool live;
  bool four_pair;
};

struct WireObservation {
  // far_of_local[i] is the far-end pin (1..8) seen for local pin i+1.
  // 0 means open. 0xFF means more than one far pin answered.
  uint8_t far_of_local[WIRE_COUNT];
  // Bit j set in short_adj[i] means local pin i+1 was seen shorted to pin j+1.
  uint8_t short_adj[WIRE_COUNT];
  bool remote_seen;
  bool split_pair;
  bool collision;
};

struct TestResult {
  bool valid;
  bool pass;
  bool from_remote;
  FaultKind primary;
  uint8_t open_mask;
  uint8_t short_mask;
  uint8_t far_of_local[WIRE_COUNT];
  bool split_pair;
  char line_a[22];
  char line_b[22];
};

inline void clearWireObservation(WireObservation &obs) {
  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    obs.far_of_local[i] = 0;
    obs.short_adj[i] = 0;
  }
  obs.remote_seen = false;
  obs.split_pair = false;
  obs.collision = false;
}

inline void clearTestResult(TestResult &result) {
  result.valid = false;
  result.pass = false;
  result.from_remote = false;
  result.primary = FaultKind::None;
  result.open_mask = 0;
  result.short_mask = 0;
  result.split_pair = false;
  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    result.far_of_local[i] = 0;
  }
  result.line_a[0] = '\0';
  result.line_b[0] = '\0';
}
