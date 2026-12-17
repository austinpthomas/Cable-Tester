#include "fault_eval.h"

#include <stdio.h>
#include <string.h>

static void copyLine(char *dst, const char *src) {
  strncpy(dst, src, 21);
  dst[21] = '\0';
}

static void appendPin(char *dst, uint8_t pin) {
  char bit[4];
  snprintf(bit, sizeof(bit), "%u", (unsigned)pin);
  size_t used = strlen(dst);
  if (used + strlen(bit) + 1 < 21) {
    if (used > 0 && dst[used - 1] != ' ') {
      dst[used++] = ' ';
      dst[used] = '\0';
    }
    strncat(dst, bit, 21 - strlen(dst) - 1);
  }
}

bool straightMap(const uint8_t far_of_local[WIRE_COUNT]) {
  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    if (far_of_local[i] != (uint8_t)(i + 1)) {
      return false;
    }
  }
  return true;
}

bool crossoverMap(const uint8_t far_of_local[WIRE_COUNT]) {
  // 100BASE-TX crossover: 1-3, 2-6, 3-1, 6-2. Other pins straight.
  static const uint8_t kCross[WIRE_COUNT] = {3, 6, 1, 4, 5, 2, 7, 8};
  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    if (far_of_local[i] != kCross[i]) {
      return false;
    }
  }
  return true;
}

const char *faultKindLabel(FaultKind kind) {
  switch (kind) {
    case FaultKind::PassStraight:
      return "PASS STRAIGHT";
    case FaultKind::PassCrossover:
      return "PASS CROSS";
    case FaultKind::Open:
      return "OPEN";
    case FaultKind::Short:
      return "SHORT";
    case FaultKind::Swap:
      return "SWAPPED";
    case FaultKind::SplitPair:
      return "SPLIT PAIR";
    case FaultKind::NoRemote:
      return "NO REMOTE";
    case FaultKind::PoeLive:
      return "POE LIVE";
    case FaultKind::Collision:
      return "COLLISION";
    case FaultKind::None:
    default:
      return "NO RESULT";
  }
}

TestResult evaluateWireMap(const WireObservation &obs, bool from_remote) {
  TestResult result;
  clearTestResult(result);
  result.valid = true;
  result.from_remote = from_remote;
  result.split_pair = obs.split_pair;

  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    result.far_of_local[i] = obs.far_of_local[i];
    if (obs.far_of_local[i] == 0) {
      result.open_mask |= (uint8_t)(1u << i);
    }
    if (obs.short_adj[i] != 0 || obs.far_of_local[i] == 0xFF) {
      result.short_mask |= (uint8_t)(1u << i);
    }
  }

  if (obs.collision) {
    result.primary = FaultKind::Collision;
    result.pass = false;
    copyLine(result.line_a, "BOTH ENDS SENT");
    copyLine(result.line_b, "RETRY THE SCAN");
    return result;
  }

  if (!obs.remote_seen) {
    result.primary = FaultKind::NoRemote;
    result.pass = false;
    copyLine(result.line_a, "NO FAR-END REPLY");
    copyLine(result.line_b, "CHECK REMOTE PWR");
    return result;
  }

  if (result.short_mask != 0) {
    result.primary = FaultKind::Short;
    result.pass = false;
    copyLine(result.line_a, "SHORT ON PINS");
    result.line_b[0] = '\0';
    for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
      if (result.short_mask & (uint8_t)(1u << i)) {
        appendPin(result.line_b, (uint8_t)(i + 1));
      }
    }
    return result;
  }

  if (result.open_mask != 0) {
    result.primary = FaultKind::Open;
    result.pass = false;
    copyLine(result.line_a, "OPEN ON PINS");
    result.line_b[0] = '\0';
    for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
      if (result.open_mask & (uint8_t)(1u << i)) {
        appendPin(result.line_b, (uint8_t)(i + 1));
      }
    }
    return result;
  }

  const bool straight = straightMap(obs.far_of_local);
  const bool crossed = crossoverMap(obs.far_of_local);
  if (!straight && !crossed) {
    result.primary = FaultKind::Swap;
    result.pass = false;
    copyLine(result.line_a, "MAP NOT 1:1");
    // One character per pin keeps the swap line inside the 21-column OLED.
    char *out = result.line_b;
    for (uint8_t i = 0; i < 4; ++i) {
      if (i > 0) {
        *out++ = ' ';
      }
      *out++ = (char)('1' + i);
      *out++ = '-';
      const uint8_t far_pin = obs.far_of_local[i];
      *out++ = (far_pin <= 9) ? (char)('0' + far_pin) : '*';
    }
    *out = '\0';
    return result;
  }

  if (obs.split_pair) {
    result.primary = FaultKind::SplitPair;
    result.pass = false;
    copyLine(result.line_a, "DC MAP OK");
    copyLine(result.line_b, "PAIR BALANCE BAD");
    return result;
  }

  result.pass = true;
  result.primary = straight ? FaultKind::PassStraight : FaultKind::PassCrossover;
  copyLine(result.line_a, faultKindLabel(result.primary));
  copyLine(result.line_b, straight ? "1-1 THROUGH 8-8" : "1-3 2-6 3-1 6-2");
  return result;
}
