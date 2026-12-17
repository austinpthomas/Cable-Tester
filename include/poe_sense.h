#pragma once

#include "types.h"

void poeSenseBegin();
PoeReading poeSenseRead();
void poeSenseFormat(const PoeReading &reading, char *mode_line, char *volt_line);
