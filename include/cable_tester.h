#pragma once

#include "types.h"

enum class CableRole : uint8_t {
  IdleListen = 0,
  Sender,
  Receiver
};

void cableTesterBegin();
void cableTesterListenSafe();
void cableTesterLockout();
bool cableTesterDrivesLocked();

void cableTesterStartSender(uint32_t now_ms);
void cableTesterStartReceiver(uint32_t now_ms);
void cableTesterAbort(uint32_t now_ms);

// Call every loop. Returns true when a sender or receiver pass has a finished result.
bool cableTesterUpdate(uint32_t now_ms, const PoeReading &poe);

CableRole cableTesterRole();
bool cableTesterBusy();
bool cableTesterSawIncoming(uint32_t now_ms);
uint8_t cableTesterActivePin();
bool cableTesterTakeResult(TestResult &out);

// Latest raw observation, useful for the TESTING screen.
const WireObservation &cableTesterObservation();
