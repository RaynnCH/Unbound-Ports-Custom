#include "StreamedMusic.h"

#include <unordered_set>

namespace {

std::unordered_set<uint16_t> sStreamedSequences;

} // namespace

extern "C" void SOH_StreamedMusic_SetStreamed(uint16_t seqId, bool isStreamed) {
    if (isStreamed) {
        sStreamedSequences.insert(seqId);
    } else {
        sStreamedSequences.erase(seqId);
    }
}

extern "C" bool SOH_StreamedMusic_IsStreamed(uint16_t seqId) {
    return sStreamedSequences.contains(seqId);
}
