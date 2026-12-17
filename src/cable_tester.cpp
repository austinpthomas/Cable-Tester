#include "cable_tester.h"

#include <Arduino.h>

#include "config.h"
#include "fault_eval.h"
#include "pins.h"

enum class SenderPhase : uint8_t {
  Idle,
  StartPulse,
  StartGap,
  Drive,
  Turnaround,
  EchoWait,
  StepGap,
  SplitPair,
  Done
};

enum class ReceiverPhase : uint8_t {
  Idle,
  InStart,
  WaitStep,
  InDrive,
  Turnaround,
  Echo,
  Done
};

static CableRole role = CableRole::IdleListen;
static bool locked = false;
static bool result_ready = false;
static TestResult finished;
static WireObservation observation;
static uint8_t active_pin = 0;
static bool incoming_recent = false;
static uint32_t incoming_seen_ms = 0;

static SenderPhase sender_phase = SenderPhase::Idle;
static ReceiverPhase receiver_phase = ReceiverPhase::Idle;
static uint32_t phase_started_ms = 0;
static uint8_t step_index = 0;
static uint8_t echo_slot = 0;
static uint8_t observed_mask = 0;
static uint8_t receiver_hits[WIRE_COUNT];

static void allInputs(bool pulldown) {
  for (int i = 0; i < PIN_RJ45_COUNT; ++i) {
    pinMode(PIN_RJ45[i], pulldown ? INPUT_PULLDOWN : INPUT);
  }
}

static uint8_t readMask() {
  uint8_t mask = 0;
  for (int i = 0; i < PIN_RJ45_COUNT; ++i) {
    if (digitalRead(PIN_RJ45[i]) == HIGH) {
      mask |= (uint8_t)(1u << i);
    }
  }
  return mask;
}

static bool anyHigh() { return readMask() != 0; }

static void driveOnly(uint8_t index, int level) {
  allInputs(true);
  pinMode(PIN_RJ45[index], OUTPUT);
  digitalWrite(PIN_RJ45[index], level);
}

static void driveMask(uint8_t mask, int level) {
  allInputs(true);
  for (int i = 0; i < PIN_RJ45_COUNT; ++i) {
    if (mask & (uint8_t)(1u << i)) {
      pinMode(PIN_RJ45[i], OUTPUT);
      digitalWrite(PIN_RJ45[i], level);
    }
  }
}

static void noteShortsFromDrive(uint8_t driven_index, uint8_t seen_mask) {
  for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
    if (i == driven_index) {
      continue;
    }
    if (seen_mask & (uint8_t)(1u << i)) {
      observation.short_adj[driven_index] |= (uint8_t)(1u << i);
      observation.short_adj[i] |= (uint8_t)(1u << driven_index);
    }
  }
}

static void publishResult(bool from_remote) {
  finished = evaluateWireMap(observation, from_remote);
  result_ready = true;
  role = CableRole::IdleListen;
  sender_phase = SenderPhase::Idle;
  receiver_phase = ReceiverPhase::Idle;
  active_pin = 0;
  if (!locked) {
    allInputs(true);
  }
}

static uint32_t measureDischargeUs(uint8_t index) {
  driveOnly(index, HIGH);
  delayMicroseconds(40);
  pinMode(PIN_RJ45[index], INPUT);
  const uint32_t start = micros();
  while ((micros() - start) < SPLIT_PAIR_TIMEOUT_US) {
    if (digitalRead(PIN_RJ45[index]) == LOW) {
      const uint32_t elapsed = micros() - start;
      pinMode(PIN_RJ45[index], INPUT_PULLDOWN);
      return elapsed == 0 ? 1 : elapsed;
    }
  }
  pinMode(PIN_RJ45[index], INPUT_PULLDOWN);
  return SPLIT_PAIR_TIMEOUT_US;
}

static void runSplitPairCheck() {
  if (!SPLIT_PAIR_CHECK_ENABLE || locked) {
    return;
  }
  static const uint8_t pairs[4][2] = {{0, 1}, {2, 5}, {3, 4}, {6, 7}};
  for (uint8_t p = 0; p < 4; ++p) {
    const uint32_t a = measureDischargeUs(pairs[p][0]);
    const uint32_t b = measureDischargeUs(pairs[p][1]);
    const uint32_t hi = a > b ? a : b;
    const uint32_t lo = a > b ? b : a;
    if (lo > 0 && ((float)hi / (float)lo) >= SPLIT_PAIR_RATIO) {
      observation.split_pair = true;
    }
  }
  allInputs(true);
}

void cableTesterBegin() {
  locked = false;
  role = CableRole::IdleListen;
  result_ready = false;
  clearWireObservation(observation);
  clearTestResult(finished);
  allInputs(true);
}

void cableTesterListenSafe() {
  locked = false;
  role = CableRole::IdleListen;
  sender_phase = SenderPhase::Idle;
  receiver_phase = ReceiverPhase::Idle;
  active_pin = 0;
  allInputs(true);
}

void cableTesterLockout() {
  locked = true;
  role = CableRole::IdleListen;
  sender_phase = SenderPhase::Idle;
  receiver_phase = ReceiverPhase::Idle;
  active_pin = 0;
  // High impedance, no pulldown, while PoE may be present on the pairs.
  allInputs(false);
}

bool cableTesterDrivesLocked() { return locked; }

void cableTesterStartSender(uint32_t now_ms) {
  if (locked) {
    return;
  }
  clearWireObservation(observation);
  result_ready = false;
  role = CableRole::Sender;
  sender_phase = SenderPhase::StartPulse;
  phase_started_ms = now_ms;
  step_index = 0;
  echo_slot = 0;
  active_pin = 0;
  driveMask(0xFF, HIGH);
}

void cableTesterStartReceiver(uint32_t now_ms) {
  if (locked) {
    return;
  }
  clearWireObservation(observation);
  result_ready = false;
  role = CableRole::Receiver;
  receiver_phase = ReceiverPhase::InStart;
  phase_started_ms = now_ms;
  step_index = 0;
  echo_slot = 0;
  observed_mask = 0;
  active_pin = 0;
  allInputs(true);
}

void cableTesterAbort(uint32_t now_ms) {
  (void)now_ms;
  role = CableRole::IdleListen;
  sender_phase = SenderPhase::Idle;
  receiver_phase = ReceiverPhase::Idle;
  active_pin = 0;
  if (locked) {
    allInputs(false);
  } else {
    allInputs(true);
  }
}

static void senderUpdate(uint32_t now_ms, const PoeReading &poe) {
  if (poe.live) {
    cableTesterLockout();
    return;
  }

  const uint32_t elapsed = now_ms - phase_started_ms;
  switch (sender_phase) {
    case SenderPhase::StartPulse:
      if (elapsed >= START_PULSE_MS) {
        allInputs(true);
        sender_phase = SenderPhase::StartGap;
        phase_started_ms = now_ms;
      }
      break;

    case SenderPhase::StartGap:
      if (anyHigh()) {
        // Another driver is still on the cable.
        observation.collision = true;
        observation.remote_seen = true;
        publishResult(false);
        break;
      }
      if (elapsed >= START_GAP_MS) {
        step_index = 0;
        sender_phase = SenderPhase::Drive;
        phase_started_ms = now_ms;
        active_pin = 1;
        driveOnly(0, HIGH);
      }
      break;

    case SenderPhase::Drive:
      if (elapsed >= DRIVE_MS) {
        const uint8_t seen = readMask();
        noteShortsFromDrive(step_index, seen);
        allInputs(true);
        sender_phase = SenderPhase::Turnaround;
        phase_started_ms = now_ms;
      }
      break;

    case SenderPhase::Turnaround:
      if (elapsed >= TURNAROUND_MS) {
        echo_slot = 0;
        sender_phase = SenderPhase::EchoWait;
        phase_started_ms = now_ms;
      }
      break;

    case SenderPhase::EchoWait: {
      const uint8_t seen = readMask();
      if (seen != 0) {
        observation.remote_seen = true;
        if (seen & (uint8_t)(1u << step_index)) {
          const uint8_t far_pin = (uint8_t)(echo_slot + 1);
          if (observation.far_of_local[step_index] == 0) {
            observation.far_of_local[step_index] = far_pin;
          } else if (observation.far_of_local[step_index] != far_pin) {
            observation.far_of_local[step_index] = 0xFF;
          }
        }
        // Echo energy on a pin we did not drive is a short or a crossed short.
        for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
          if (i != step_index && (seen & (uint8_t)(1u << i))) {
            observation.short_adj[step_index] |= (uint8_t)(1u << i);
            observation.short_adj[i] |= (uint8_t)(1u << step_index);
          }
        }
      }
      if (elapsed >= ECHO_SLOT_MS) {
        echo_slot++;
        phase_started_ms = now_ms;
        if (echo_slot >= WIRE_COUNT) {
          sender_phase = SenderPhase::StepGap;
        }
      }
      break;
    }

    case SenderPhase::StepGap:
      if (elapsed >= STEP_GAP_MS) {
        step_index++;
        if (step_index >= WIRE_COUNT) {
          sender_phase = SenderPhase::SplitPair;
          phase_started_ms = now_ms;
          active_pin = 0;
        } else {
          sender_phase = SenderPhase::Drive;
          phase_started_ms = now_ms;
          active_pin = (uint8_t)(step_index + 1);
          driveOnly(step_index, HIGH);
        }
      }
      break;

    case SenderPhase::SplitPair:
      runSplitPairCheck();
      publishResult(false);
      sender_phase = SenderPhase::Done;
      break;

    case SenderPhase::Done:
    case SenderPhase::Idle:
    default:
      break;
  }
}

static void receiverFinish() {
  // Invert the per-step observations into this end's local-to-far map.
  // Step i is the sender driving its pin i+1.
  clearWireObservation(observation);
  observation.remote_seen = true;
  for (uint8_t local = 0; local < WIRE_COUNT; ++local) {
    uint8_t hits = 0;
    uint8_t far_pin = 0;
    for (uint8_t step = 0; step < WIRE_COUNT; ++step) {
      if (receiver_hits[step] & (uint8_t)(1u << local)) {
        hits++;
        far_pin = (uint8_t)(step + 1);
      }
    }
    if (hits == 1) {
      observation.far_of_local[local] = far_pin;
    } else if (hits > 1) {
      observation.far_of_local[local] = 0xFF;
      observation.short_adj[local] = 0xFF;
    }
  }
  for (uint8_t step = 0; step < WIRE_COUNT; ++step) {
    uint8_t count = 0;
    uint8_t first = 0;
    for (uint8_t local = 0; local < WIRE_COUNT; ++local) {
      if (receiver_hits[step] & (uint8_t)(1u << local)) {
        if (count == 0) {
          first = local;
        }
        count++;
      }
    }
    if (count > 1) {
      for (uint8_t local = 0; local < WIRE_COUNT; ++local) {
        if (receiver_hits[step] & (uint8_t)(1u << local)) {
          observation.short_adj[local] |= receiver_hits[step];
          observation.short_adj[first] |= (uint8_t)(1u << local);
        }
      }
    }
  }
  publishResult(true);
}

static void receiverUpdate(uint32_t now_ms, const PoeReading &poe) {
  if (poe.live) {
    cableTesterLockout();
    return;
  }

  const uint32_t elapsed = now_ms - phase_started_ms;
  switch (receiver_phase) {
    case ReceiverPhase::InStart:
      if (!anyHigh()) {
        receiver_phase = ReceiverPhase::WaitStep;
        phase_started_ms = now_ms;
        step_index = 0;
        for (uint8_t i = 0; i < WIRE_COUNT; ++i) {
          receiver_hits[i] = 0;
        }
      } else if (elapsed > (START_PULSE_MS + START_GAP_MS + 40)) {
        // Start pulse never released. Treat as noise and go idle.
        cableTesterListenSafe();
      }
      break;

    case ReceiverPhase::WaitStep:
      if (anyHigh()) {
        observed_mask = readMask();
        receiver_phase = ReceiverPhase::InDrive;
        phase_started_ms = now_ms;
        active_pin = (uint8_t)(step_index + 1);
      } else if (elapsed > (START_GAP_MS + DRIVE_MS + RECEIVE_IDLE_TIMEOUT_MS) && step_index == 0) {
        observation.remote_seen = false;
        publishResult(true);
      } else if (step_index > 0 &&
                 elapsed > (STEP_GAP_MS + DRIVE_MS + RECEIVE_IDLE_TIMEOUT_MS)) {
        // Remaining steps are opens. Finish with what was seen.
        receiverFinish();
      }
      break;

    case ReceiverPhase::InDrive:
      observed_mask |= readMask();
      if (!anyHigh() || elapsed >= (DRIVE_MS + 6)) {
        receiver_hits[step_index] = observed_mask;
        allInputs(true);
        receiver_phase = ReceiverPhase::Turnaround;
        phase_started_ms = now_ms;
      }
      break;

    case ReceiverPhase::Turnaround:
      if (elapsed >= TURNAROUND_MS) {
        echo_slot = 0;
        receiver_phase = ReceiverPhase::Echo;
        phase_started_ms = now_ms;
      }
      break;

    case ReceiverPhase::Echo: {
      // Echo this end's observed pins in pin-number order so the sender can
      // recover the map even when pairs are swapped.
      const uint8_t slot_bit = (uint8_t)(1u << echo_slot);
      if (observed_mask & slot_bit) {
        driveOnly(echo_slot, HIGH);
      } else {
        allInputs(true);
      }
      if (elapsed >= ECHO_SLOT_MS) {
        echo_slot++;
        phase_started_ms = now_ms;
        allInputs(true);
        if (echo_slot >= WIRE_COUNT) {
          step_index++;
          active_pin = 0;
          if (step_index >= WIRE_COUNT) {
            receiverFinish();
          } else {
            receiver_phase = ReceiverPhase::WaitStep;
          }
        }
      }
      break;
    }

    case ReceiverPhase::Done:
    case ReceiverPhase::Idle:
    default:
      break;
  }
}

bool cableTesterUpdate(uint32_t now_ms, const PoeReading &poe) {
  if (locked) {
    allInputs(false);
    return false;
  }

  if (role == CableRole::IdleListen) {
    if (anyHigh()) {
      incoming_recent = true;
      incoming_seen_ms = now_ms;
    } else if (incoming_recent && (now_ms - incoming_seen_ms) > RECEIVE_IDLE_TIMEOUT_MS) {
      incoming_recent = false;
    }
  }

  if (role == CableRole::Sender) {
    senderUpdate(now_ms, poe);
  } else if (role == CableRole::Receiver) {
    receiverUpdate(now_ms, poe);
  }

  return result_ready;
}

CableRole cableTesterRole() { return role; }

bool cableTesterBusy() { return role != CableRole::IdleListen; }

bool cableTesterSawIncoming(uint32_t now_ms) {
  if (role != CableRole::IdleListen) {
    return false;
  }
  if (!anyHigh()) {
    return false;
  }
  incoming_recent = true;
  incoming_seen_ms = now_ms;
  return true;
}

uint8_t cableTesterActivePin() { return active_pin; }

bool cableTesterTakeResult(TestResult &out) {
  if (!result_ready) {
    return false;
  }
  out = finished;
  result_ready = false;
  return true;
}

const WireObservation &cableTesterObservation() { return observation; }
