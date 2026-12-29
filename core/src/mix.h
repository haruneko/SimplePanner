#pragma once

namespace spn {

// 1 つの音を、出力の左右へどれだけ出すか。
struct MixGains {
    double left;
    double right;
};

// 音量(dB。-60 以下は無音)を倍率にする(DESIGN §2.2)。
double amplitudeOf(double gainDb) noexcept;

// 定位(-100〜+100。負が左)から決める、一定パワーの振り分け。公開後は変えない。
MixGains panGains(double pan) noexcept;

}  // namespace spn
