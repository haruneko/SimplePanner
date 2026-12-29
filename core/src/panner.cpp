#include "spn/panner.h"

#include <cmath>
#include <initializer_list>

#include "delay_line.h"
#include "mix.h"
#include "ramp.h"

namespace spn {

namespace {

// 1 つの音の通り道: 遅らせる → 音量と定位の係数を掛ける(DESIGN §2.1)。
class Side {
public:
    Side(ParamId gain, ParamId pan, ParamId delay) noexcept {
        for (ParamId id : {gain, pan, delay}) set(findParam(id)->kind, findParam(id)->defaultPlain);
        snap();
    }

    void prepare(double sampleRate) {
        const int length = static_cast<int>(std::lround(sampleRate * Panner::kSmoothMs / 1000.0));
        gain_.setLength(length);
        pan_.setLength(length);
        delay_.prepare(sampleRate);
        delay_.setDelayMs(delayMs_);
    }

    void clear() noexcept {
        delay_.clear();
        snap();
    }

    void snap() noexcept {
        delay_.snap();
        gain_.snap();
        pan_.snap();
        position_ = panGains(pan_.value());
    }

    void set(ParamKind kind, double plain) noexcept {
        switch (kind) {
            case ParamKind::Gain: gain_.setTarget(amplitudeOf(plain)); break;
            case ParamKind::Pan: pan_.setTarget(plain); break;
            case ParamKind::Delay:
                delayMs_ = plain;
                delay_.setDelayMs(plain);
                break;
        }
    }

    MixGains process(float in) noexcept {
        const double delayed = delay_.process(in);
        // 係数ではなく定位を動かす。途中でも一定パワーのまま(DESIGN §2.4)
        if (pan_.isMoving()) position_ = panGains(pan_.next());
        const double gain = gain_.next();
        return {gain * position_.left * delayed, gain * position_.right * delayed};
    }

private:
    double delayMs_ = 0.0;  // サンプルレートが変わった時に、遅れを指定し直すため
    DelayLine delay_;
    Ramp gain_;  // 倍率
    Ramp pan_;   // -100〜+100
    MixGains position_{};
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

void Panner::startFresh() {
    impl_->left.snap();
    impl_->right.snap();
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
