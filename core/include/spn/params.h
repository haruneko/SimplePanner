#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace spn {

// ID・範囲・カーブ・段階は公開後に変えない(既存の曲が開けなくなる)。
// 百の位が側(1 = 左の音、2 = 右の音)、下 2 桁が種類。
enum class ParamId : std::uint32_t {
    LGain = 100,
    LPan = 101,
    LDelay = 102,
    RGain = 200,
    RPan = 201,
    RDelay = 202,
};

// 正規化のカーブ、単位、文字の読み方は種類で決まる。
enum class ParamKind { Gain, Pan, Delay };

struct ParamInfo {
    ParamId id;
    ParamKind kind;
    const char* name;
    double minPlain;  // Gain は dB(最小は無音)、Pan は負が左、Delay は ms
    double maxPlain;
    double defaultPlain;
    int stepCount;    // VST3 と同じ数え方: 0 = 連続、n = n + 1 個の値
};

inline constexpr int kParamCount = 6;

const std::array<ParamInfo, kParamCount>& paramTable() noexcept;

// 未知の ID なら nullptr。ホストや保存データの生の値をそのまま渡せる。
const ParamInfo* findParam(std::uint32_t id) noexcept;
inline const ParamInfo* findParam(ParamId id) noexcept {
    return findParam(static_cast<std::uint32_t>(id));
}

// ここから 3 つはオーディオスレッドから呼べる。未知の ID には 0 を返す。
// 範囲外は丸め、Pan は四捨五入して整数にする。非数は初期値にする。
double clampPlain(ParamId id, double plain) noexcept;
double normalizedToPlain(ParamId id, double normalized) noexcept;
double plainToNormalized(ParamId id, double plain) noexcept;

// 以下はメモリを確保しうるので、オーディオスレッドから呼ばない。
std::string plainToText(ParamId id, double plain, bool withUnit = true);
// 読み方は REQUIREMENTS「文字の読み方」。読めなければ false を返し plain を変えない。
// current は今の値。Pan で、符号も L / R も無い数を今いる側に置くのに使う。
bool textToPlain(ParamId id, std::string_view utf8, double current, double& plain);

}  // namespace spn
