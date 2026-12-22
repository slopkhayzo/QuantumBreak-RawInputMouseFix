#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Internal C/C++ interface. Counters are sampled independently and can
// reset when diagnostics are enabled. No private binary layout is assumed.
typedef struct {
    uint64_t worldUpdates, latches, rawX, rawY;
    int enabled, rawActive;
} RecoilInput;

void ReadRecoilInput(RecoilInput* input);
int StartRecoil(void* module, int toggleKey, int captureKey, int logEnabled);

#ifdef __cplusplus
}
#endif
