#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Registry of streamed sequences (one held note for the whole song), recorded
// by the audio loader as sequences are assigned their ids. The BGM channel
// split asks VB_AUDIO_SPLIT_BGM_CHANNELS with this flag, so a mod can keep a
// streamed track's channel from being stopped for good.
void SOH_StreamedMusic_SetStreamed(uint16_t seqId, bool isStreamed);
bool SOH_StreamedMusic_IsStreamed(uint16_t seqId);

#ifdef __cplusplus
}
#endif
