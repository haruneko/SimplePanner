#include "spn/params.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>

namespace spn {

namespace {

constexpr std::array<ParamInfo, kParamCount> kTable{{
    // ID, 種類, 名前, 最小, 最大, 初期値, 段階
    {ParamId::LGain, ParamKind::Gain, "L Gain", -60, 6, 0, 0},
    {ParamId::LPan, ParamKind::Pan, "L Pan", -100, 100, -100, 200},
    {ParamId::LDelay, ParamKind::Delay, "L Delay", 0, 50, 0, 0},
    {ParamId::RGain, ParamKind::Gain, "R Gain", -60, 6, 0, 0},
    {ParamId::RPan, ParamKind::Pan, "R Pan", -100, 100, 100, 200},
    {ParamId::RDelay, ParamKind::Delay, "R Delay", 0, 50, 0, 0},
}};

// Gain のつまみの位置は、振幅の 3 乗根に比例する(DESIGN §3.2)。
double cubeRootOfAmplitude(double db) noexcept { return std::pow(10.0, db / 60.0); }

double clampTo(const ParamInfo& p, double plain) noexcept {
    if (std::isnan(plain)) return p.defaultPlain;
    const double v = std::clamp(plain, p.minPlain, p.maxPlain);
    return (p.stepCount > 0 ? std::round(v) : v) + 0.0;  // -0 を 0 にする
}

const char* unitOf(ParamKind kind) noexcept {
    switch (kind) {
        case ParamKind::Gain: return "dB";
        case ParamKind::Delay: return "ms";
        case ParamKind::Pan: break;
    }
    return "";
}

// 小数 1 桁に四捨五入する。ホストのロケールで小数点が変わらないよう、printf は使わない。
std::string formatTenths(double value) {
    std::array<char, 32> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                                      std::round(value * 10.0) / 10.0 + 0.0,
                                      std::chars_format::fixed, 1);
    return std::string(buffer.data(), result.ptr);
}

bool isContinuation(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

// 全角とマイナスに見える文字を半角に揃え、空白を捨て、英字を小文字にする。
// 揃える対象でない文字(∞ や、壊れた UTF-8)はそのまま残す。
std::string simplify(std::string_view utf8) {
    std::string out;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        char c = utf8[i];
        // 揃える対象は、どれも 3 バイトの文字
        if ((static_cast<unsigned char>(c) & 0xF0) == 0xE0 && i + 2 < utf8.size() &&
            isContinuation(utf8[i + 1]) && isContinuation(utf8[i + 2])) {
            const int code = (c & 0x0F) << 12 | (utf8[i + 1] & 0x3F) << 6 | (utf8[i + 2] & 0x3F);
            if (code >= 0xFF01 && code <= 0xFF5E) {
                c = static_cast<char>(code - 0xFEE0);
            } else if (code == 0x2212 || code == 0x30FC || code == 0x2010 || code == 0x2013 ||
                       code == 0x2014) {
                c = '-';
            } else if (code == 0x3000) {
                c = ' ';
            } else {
                out += utf8.substr(i, 3);
                i += 2;
                continue;
            }
            i += 2;
        }
        if (c == ' ' || c == '\t') continue;
        out += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return out;
}

// 符号なしの 12、12.5、12.、.5 だけを読む。
bool parseUnsigned(std::string_view text, double& value) noexcept {
    const std::size_t point = std::min(text.find('.'), text.size());
    const std::string_view whole = text.substr(0, point);
    const std::string_view fraction = text.substr(std::min(point + 1, text.size()));
    const auto isDigits = [](std::string_view s) {
        return s.find_first_not_of("0123456789") == std::string_view::npos;
    };
    if ((whole.empty() && fraction.empty()) || !isDigits(whole) || !isDigits(fraction)) return false;
    double v = 0.0;
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), v, std::chars_format::fixed);
    if (result.ec == std::errc::result_out_of_range) {
        // 型からはみ出すのは、大きすぎる時と、0 に近すぎる時
        const bool isHuge = whole.find_first_not_of('0') != std::string_view::npos;
        v = isHuge ? std::numeric_limits<double>::infinity() : 0.0;
    }
    value = v;
    return true;
}

}  // namespace

const std::array<ParamInfo, kParamCount>& paramTable() noexcept { return kTable; }

const ParamInfo* findParam(std::uint32_t id) noexcept {
    for (const ParamInfo& p : kTable) {
        if (static_cast<std::uint32_t>(p.id) == id) return &p;
    }
    return nullptr;
}

double clampPlain(ParamId id, double plain) noexcept {
    const ParamInfo* p = findParam(id);
    return p ? clampTo(*p, plain) : 0.0;
}

double normalizedToPlain(ParamId id, double normalized) noexcept {
    const ParamInfo* p = findParam(id);
    if (!p) return 0.0;
    if (std::isnan(normalized)) return p->defaultPlain;
    if (normalized <= 0.0) return p->minPlain;
    if (normalized >= 1.0) return p->maxPlain;
    if (p->kind == ParamKind::Gain) {
        const double low = cubeRootOfAmplitude(p->minPlain);
        const double high = cubeRootOfAmplitude(p->maxPlain);
        return clampTo(*p, 60.0 * std::log10(low + normalized * (high - low)));
    }
    return clampTo(*p, p->minPlain + normalized * (p->maxPlain - p->minPlain));
}

double plainToNormalized(ParamId id, double plain) noexcept {
    const ParamInfo* p = findParam(id);
    if (!p) return 0.0;
    const double v = clampTo(*p, plain);
    if (p->kind == ParamKind::Gain) {
        const double low = cubeRootOfAmplitude(p->minPlain);
        const double high = cubeRootOfAmplitude(p->maxPlain);
        return (cubeRootOfAmplitude(v) - low) / (high - low);
    }
    return (v - p->minPlain) / (p->maxPlain - p->minPlain);
}

std::string plainToText(ParamId id, double plain, bool withUnit) {
    const ParamInfo* p = findParam(id);
    if (!p) return {};
    const double v = clampTo(*p, plain);
    if (p->kind == ParamKind::Pan) {
        if (v == 0.0) return "C";
        return (v < 0.0 ? "L" : "R") + std::to_string(static_cast<int>(std::fabs(v)));
    }
    std::string text = formatTenths(v);
    if (p->kind == ParamKind::Gain) {
        if (v <= p->minPlain) text = "-inf";
        else if (v > 0.0 && text != "0.0") text.insert(0, "+");
    }
    return withUnit ? text + " " + unitOf(p->kind) : text;
}

bool textToPlain(ParamId id, std::string_view utf8, double current, double& plain) {
    const ParamInfo* p = findParam(id);
    if (!p) return false;
    const std::string simplified = simplify(utf8);
    std::string_view text = simplified;
    const std::string unit = simplify(unitOf(p->kind));
    if (!unit.empty() && text.size() >= unit.size() &&
        text.substr(text.size() - unit.size()) == unit) {
        text.remove_suffix(unit.size());
    }
    if (p->kind == ParamKind::Gain && (text == "-inf" || text == "-\xE2\x88\x9E")) {  // -∞
        plain = p->minPlain;
        return true;
    }
    if (p->kind == ParamKind::Pan && text == "c") {
        plain = 0.0;
        return true;
    }

    double sign = 1.0;
    const char head = text.empty() ? '\0' : text.front();
    if (head == '+' || head == '-') {
        sign = head == '-' ? -1.0 : 1.0;
        text.remove_prefix(1);
    } else if (p->kind == ParamKind::Pan) {
        if (head == 'l' || head == 'r') {
            sign = head == 'l' ? -1.0 : 1.0;
            text.remove_prefix(1);
        } else {
            // 今が中央なら、その段の側(初期値の側)
            sign = (current != 0.0 ? current : p->defaultPlain) < 0.0 ? -1.0 : 1.0;
        }
    }
    double value = 0.0;
    if (!parseUnsigned(text, value)) return false;
    plain = clampTo(*p, sign * value);
    return true;
}

}  // namespace spn
