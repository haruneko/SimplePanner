#include "spn/panner.h"

#include <cmath>

#include "delay_line.h"
#include "mix.h"
#include "ramp.h"

namespace spn {

namespace {

// 1 つの音の通り道: 遅らせる → 音量と定位の係数を掛ける(DESIGN §2.1)。
class Side {
public:
    Side(ParamId gain, ParamId pan, ParamId delay) noexcept
        : gainDb_(findParam(gain)->defaultPlain),
          pan_(findParam(pan)->defaultPlain),
          delayMs_(findParam(delay)->defaultPlain) {
        update();
        snap();
    }

    void prepare(double sampleRate) {
        const int length = static_cast<int>(std::lround(sampleRate * Panner::kSmoothMs / 1000.0));
        toLeft_.setLength(length);
        toRight_.setLength(length);
        delay_.prepare(sampleRate);
        update();
    }

    void clear() noexcept {
        delay_.clear();
        snap();
    }

    void snap() noexcept {
        delay_.snap();
        toLeft_.snap();
        toRight_.snap();
    }

    void set(ParamKind kind, double plain) noexcept {
        switch (kind) {
            case ParamKind::Gain: gainDb_ = plain; break;
            case ParamKind::Pan: pan_ = plain; break;
            case ParamKind::Delay: delayMs_ = plain; break;
        }
        update();
    }

    MixGains process(float in) noexcept {
        const double delayed = delay_.process(in);
        return {toLeft_.next() * delayed, toRight_.next() * delayed};
    }

private:
    void update() noexcept {
        const MixGains g = mixGains(gainDb_, pan_);
        toLeft_.setTarget(g.left);
        toRight_.setTarget(g.right);
        delay_.setDelayMs(delayMs_);
    }

    double gainDb_;
    double pan_;
    double delayMs_;
    DelayLine delay_;
    Ramp toLeft_;
    Ramp toRight_;
};

}  // namespace

struct Panner::Impl {
    Side left{ParamId::LGain, ParamId::LPan, ParamId::LDelay};
    Side right{ParamId::RGain, ParamId::RPan, ParamId::RDelay};
    bool isFresh = true;  // reset してから、まだ 1 サンプルも処理していない(DESIGN §2.5)
};

int Panner::tailSamplesFor(double sampleRate) noexcept {
    const int maxDelay = DelayLine::maxDelaySamples(sampleRate);
    return maxDelay > 0 ? maxDelay + DelayLine::kHalf : 0;
}

Panner::Panner() : impl_(std::make_unique<Impl>()) {}
Panner::~Panner() = default;

void Panner::prepare(double sampleRate) {
    impl_->left.prepare(sampleRate);
    impl_->right.prepare(sampleRate);
    reset();
}

void Panner::reset() {
    impl_->left.clear();
    impl_->right.clear();
    impl_->isFresh = true;
}

void Panner::setParam(ParamId id, double plain) {
    const ParamInfo* p = findParam(id);
    if (!p) return;
    const bool isLeft = id == ParamId::LGain || id == ParamId::LPan || id == ParamId::LDelay;
    Side& side = isLeft ? impl_->left : impl_->right;
    side.set(p->kind, clampPlain(id, plain));
    if (impl_->isFresh) side.snap();
}

void Panner::process(const float* inL, const float* inR, float* outL, float* outR, int numSamples) {
    if (numSamples <= 0) return;
    impl_->isFresh = false;
    for (int i = 0; i < numSamples; ++i) {
        // 先に両方を読む。出力が入力と同じ場所でも壊れないように(DESIGN §2.1)
        const float l = inL ? inL[i] : 0.0f;
        const float r = inR ? inR[i] : 0.0f;
        const MixGains fromL = impl_->left.process(l);
        const MixGains fromR = impl_->right.process(r);
        outL[i] = static_cast<float>(fromL.left + fromR.left);
        outR[i] = static_cast<float>(fromL.right + fromR.right);
    }
}

}  // namespace spn
