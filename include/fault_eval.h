#pragma once

#include "types.h"

// Pure wiremap classifier. No Arduino headers, safe for native tests.
TestResult evaluateWireMap(const WireObservation &obs, bool from_remote);

const char *faultKindLabel(FaultKind kind);
bool crossoverMap(const uint8_t far_of_local[WIRE_COUNT]);
bool straightMap(const uint8_t far_of_local[WIRE_COUNT]);
