#include "spn/panner.h"

namespace spn {

void Panner::process(const float* inL, const float* inR, float* outL, float* outR, int numSamples) {
    for (int i = 0; i < numSamples; ++i) {
        // 先に両方を読む。出力が入力と同じ場所でも壊れないように(DESIGN §2.1)
        const float l = inL ? inL[i] : 0.0f;
        const float r = inR ? inR[i] : 0.0f;
        outL[i] = l;
        outR[i] = r;
    }
}

}  // namespace spn
