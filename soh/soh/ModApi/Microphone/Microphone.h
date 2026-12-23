#ifndef SOH_MOD_API_MICROPHONE_H
#define SOH_MOD_API_MICROPHONE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SOH_MICROPHONE_OPEN,
    SOH_MICROPHONE_PENDING,
    SOH_MICROPHONE_DENIED,
    SOH_MICROPHONE_UNAVAILABLE,
} SOHMicrophoneStatus;

/* Capture is poll-based; the platform (Android) shows its own microphone
 * indicator while it is open -- the host draws no custom indicator. The
 * owner must keep calling Microphone_Read (or Microphone_Open again) while
 * it wants audio: after ~2 s without a read the host closes the device, so
 * capture never outlives its actual use. Open again when capture is next
 * needed. */
SOHMicrophoneStatus Microphone_Open(uint32_t sampleRate);
uint32_t Microphone_Read(float* samples, uint32_t capacity);
void Microphone_Close(void);

#ifdef __cplusplus
}

void Microphone_Init();
#endif

#endif
