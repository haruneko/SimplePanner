#include "doctest.h"
#include "spn/params.h"

#include <clocale>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

#include "alloc_counter.h"

using namespace spn;

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

constexpr ParamId kGains[] = {ParamId::LGain, ParamId::RGain};
constexpr ParamId kPans[] = {ParamId::LPan, ParamId::RPan};
constexpr ParamId kDelays[] = {ParamId::LDelay, ParamId::RDelay};

struct Expected {
    std::uint32_t id;
    const char* name;
    ParamKind kind;
    double min, max, def;
    int steps;
};

// 実装の表を写さず DESIGN §3.1 から書き起こした値。うっかり変更を検出する。
const Expected kExpected[] = {
    {100, "L Gain", ParamKind::Gain, -60, 6, 0, 0},
    {101, "L Pan", ParamKind::Pan, -100, 100, -100, 200},
    {102, "L Delay", ParamKind::Delay, 0, 50, 0, 0},
    {200, "R Gain", ParamKind::Gain, -60, 6, 0, 0},
    {201, "R Pan", ParamKind::Pan, -100, 100, 100, 200},
    {202, "R Delay", ParamKind::Delay, 0, 50, 0, 0},
};

bool near(double a, double b, double tolerance = 1e-9) { return std::fabs(a - b) <= tolerance; }

constexpr double kUnread = 12345.0;  // 読めなかった時に、渡した値が変わらないことを見る

double read(ParamId id, const std::string& text, double current = 0.0) {
    double plain = kUnread;
    const bool ok = textToPlain(id, text, current, plain);
    CHECK(ok == (plain != kUnread));
    return plain;
}

}  // namespace

TEST_CASE("params: 表が設計の固定値と一致する") {
    REQUIRE(paramTable().size() == sizeof(kExpected) / sizeof(kExpected[0]));
    std::size_t i = 0;
    for (const Expected& e : kExpected) {
        CAPTURE(e.id);
        const ParamInfo& p = paramTable()[i++];
        CHECK(static_cast<std::uint32_t>(p.id) == e.id);
        CHECK(std::string(p.name) == e.name);
        CHECK(p.kind == e.kind);
        CHECK(p.minPlain == e.min);
        CHECK(p.maxPlain == e.max);
        CHECK(p.defaultPlain == e.def);
        CHECK(p.stepCount == e.steps);
        CHECK(findParam(e.id) == &p);
    }
}

TEST_CASE("params: 未知の ID") {
    for (std::uint32_t id : {0u, 99u, 103u, 203u, 300u, 0xffffffffu}) {
        CAPTURE(id);
        CHECK(findParam(id) == nullptr);
        const ParamId unknown = static_cast<ParamId>(id);
        double plain = 7.0;
        CHECK(clampPlain(unknown, 1.0) == 0.0);
        CHECK(normalizedToPlain(unknown, 1.0) == 0.0);
        CHECK(plainToNormalized(unknown, 1.0) == 0.0);
        CHECK(plainToText(unknown, 1.0).empty());
        CHECK_FALSE(textToPlain(unknown, "1", 0.0, plain));
        CHECK(plain == 7.0);
    }
}

TEST_CASE("params: 範囲外は丸め、非数は初期値") {
    for (const ParamInfo& p : paramTable()) {
        CAPTURE(p.name);
        CHECK(clampPlain(p.id, -kInf) == p.minPlain);
        CHECK(clampPlain(p.id, p.minPlain - 1) == p.minPlain);
        CHECK(clampPlain(p.id, p.maxPlain + 1) == p.maxPlain);
        CHECK(clampPlain(p.id, kInf) == p.maxPlain);
        CHECK(clampPlain(p.id, kNan) == p.defaultPlain);
        CHECK(normalizedToPlain(p.id, -0.5) == p.minPlain);
        CHECK(normalizedToPlain(p.id, 0.0) == p.minPlain);
        CHECK(normalizedToPlain(p.id, 1.0) == p.maxPlain);
        CHECK(normalizedToPlain(p.id, 1.5) == p.maxPlain);
        CHECK(normalizedToPlain(p.id, kNan) == p.defaultPlain);
        CHECK(plainToNormalized(p.id, p.minPlain) == 0.0);
        CHECK(plainToNormalized(p.id, p.maxPlain) == 1.0);
        CHECK(plainToNormalized(p.id, p.minPlain - 1) == 0.0);
        CHECK(plainToNormalized(p.id, p.maxPlain + 1) == 1.0);
    }
}

TEST_CASE("params: 正規化値と実際の値の往復") {
    for (const ParamInfo& p : paramTable()) {
        CAPTURE(p.name);
        double previous = -1.0;
        for (int i = 0; i <= 1000; ++i) {
            const double plain = clampPlain(p.id, p.minPlain + (p.maxPlain - p.minPlain) * i / 1000);
            const double n = plainToNormalized(p.id, plain);
            CAPTURE(plain);
            CHECK(n >= previous);  // 値が増えればつまみも進む
            previous = n;
            if (p.stepCount > 0) CHECK(normalizedToPlain(p.id, n) == plain);
            else CHECK(near(normalizedToPlain(p.id, n), plain));
        }
    }
}

TEST_CASE("params: Gain のカーブ") {
    // DESIGN §3.2 の表。上半分が約 -10〜+6 dB
    const struct { double n, db, tolerance; } points[] = {
        {0.1, -39.945, 0.001}, {0.25, -24.6, 0.05}, {0.5, -10.1, 0.05},
        {0.75, -0.8, 0.05}, {0.777, 0.0, 0.05},  {0.9, 3.5, 0.05},
    };
    for (ParamId id : kGains) {
        for (const auto& p : points) {
            CAPTURE(p.n);
            CHECK(near(normalizedToPlain(id, p.n), p.db, p.tolerance));
        }
        CHECK(near(plainToNormalized(id, 0.0), 0.776582, 1e-6));
    }
}

TEST_CASE("params: Pan は最も近い整数、Delay は直線") {
    for (ParamId id : kPans) {
        for (int pan = -100; pan <= 100; ++pan) {
            CHECK(plainToNormalized(id, pan) == doctest::Approx((pan + 100) / 200.0));
            CHECK(normalizedToPlain(id, (pan + 100 + 0.4) / 200.0) == pan);
            CHECK(normalizedToPlain(id, (pan + 100 - 0.4) / 200.0) == pan);
        }
        // 半端は左右とも外側へ(四捨五入)
        CHECK(clampPlain(id, 30.5) == 31.0);
        CHECK(clampPlain(id, -30.5) == -31.0);
        CHECK(clampPlain(id, 30.4) == 30.0);
        CHECK_FALSE(std::signbit(clampPlain(id, -0.3)));
    }
    for (ParamId id : kDelays) CHECK(near(normalizedToPlain(id, 0.25), 12.5));
}

TEST_CASE("params: 値 → 文字") {
    const struct { double plain; const char* text; const char* unit; } gains[] = {
        {-60, "-inf", " dB"},    {-200, "-inf", " dB"},  {-59.9, "-59.9", " dB"},
        {-3.5, "-3.5", " dB"},   {-0.04, "0.0", " dB"},  {0, "0.0", " dB"},
        {-0.0, "0.0", " dB"},    {0.04, "0.0", " dB"},   {0.06, "+0.1", " dB"},
        {-0.06, "-0.1", " dB"},  {3, "+3.0", " dB"},     {6, "+6.0", " dB"},
        {100, "+6.0", " dB"},    {-0.25, "-0.3", " dB"}, {-12.345, "-12.3", " dB"},
    };
    for (ParamId id : kGains) {
        for (const auto& c : gains) {
            CAPTURE(c.plain);
            CHECK(plainToText(id, c.plain) == std::string(c.text) + c.unit);
            CHECK(plainToText(id, c.plain, false) == c.text);
        }
    }
    const struct { double plain; const char* text; } pans[] = {
        {-100, "L100"}, {-30, "L30"}, {-1, "L1"}, {0, "C"}, {1, "R1"}, {30, "R30"}, {100, "R100"},
        {-0.4, "C"},    {250, "R100"},
    };
    for (ParamId id : kPans) {
        for (const auto& c : pans) {
            CAPTURE(c.plain);
            CHECK(plainToText(id, c.plain) == c.text);
            CHECK(plainToText(id, c.plain, false) == c.text);
        }
    }
    const struct { double plain; const char* text; } delays[] = {
        {0, "0.0"}, {-0.0, "0.0"}, {0.04, "0.0"}, {12.5, "12.5"}, {12.25, "12.3"}, {50, "50.0"}, {99, "50.0"},
    };
    for (ParamId id : kDelays) {
        for (const auto& c : delays) {
            CAPTURE(c.plain);
            CHECK(plainToText(id, c.plain) == std::string(c.text) + " ms");
            CHECK(plainToText(id, c.plain, false) == c.text);
        }
    }
}

TEST_CASE("params: 表示した文字を読むと、同じ文字に戻る") {
    for (const ParamInfo& p : paramTable()) {
        for (int i = 0; i <= 1000; ++i) {
            const double plain = normalizedToPlain(p.id, i / 1000.0);
            for (bool unit : {true, false}) {
                const std::string text = plainToText(p.id, plain, unit);
                CAPTURE(text);
                // -60.0 と表示される -59.95 未満は、読み直すと無音になる
                if (text.rfind("-60.0", 0) == 0) continue;
                CHECK(plainToText(p.id, read(p.id, text), unit) == text);
            }
        }
    }
}

TEST_CASE("params: 文字 → 値: 数の形(Gain と Delay)") {
    const struct { const char* text; double value; } readable[] = {
        {"12", 12},      {"12.5", 12.5}, {".5", 0.5},      {"5.", 5},        {"+3", 3},
        {"012.50", 12.5}, {" 12.5 ", 12.5}, {"1 2 . 5", 12.5}, {"\t3\t", 3},
        {"１２．５", 12.5}, {"　１２　", 12}, {"＋３", 3}, {"3ms", 3}, {"3 MS", 3}, {"３ｍｓ", 3}, {"３ＭＳ", 3},
        {"3 m s", 3},
        {"0", 0}, {"-0", 0},
        // 範囲の外は近いほうの端
        {"999", 50}, {"-5", 0}, {"50.01", 50},
    };
    for (ParamId id : kDelays) {
        for (const auto& c : readable) {
            CAPTURE(c.text);
            CHECK(read(id, c.text) == c.value);
        }
        CHECK_FALSE(std::signbit(read(id, "-0")));
        // 桁が多すぎて数の型からはみ出しても、範囲の外として扱う
        CHECK(read(id, std::string(400, '9')) == 50.0);
        CHECK(read(id, "-" + std::string(400, '9')) == 0.0);
        CHECK(read(id, "0." + std::string(400, '0') + "1") == 0.0);
    }
    const char* const unreadable[] = {
        "", " ", "　", ".", "+", "-", "+.", "1e2", "1E2", "0x10", "1,000", "1，5", "1.2.3", "--3", "+-3", "3-",
        "abc", "inf", "nan", "-nan", "3msms", "ms3", "ms", "3m", "∞", "三", "3あ", "3!",
        "\xE3", "\xE3\x83", "3\xFF", "\xE3" "33",  // 途中で切れた UTF-8
    };
    for (const ParamInfo& p : paramTable()) {
        CAPTURE(p.name);
        for (const char* text : unreadable) {
            CAPTURE(text);
            CHECK(read(p.id, text) == kUnread);
        }
        CHECK(read(p.id, std::string("3\0", 2)) == kUnread);
    }
    // ほかの種類の単位や書き方は読まない
    for (ParamId id : kDelays) {
        for (const char* text : {"3dB", "-inf", "-∞", "L30", "C"}) CHECK(read(id, text) == kUnread);
    }
    for (ParamId id : kGains) {
        for (const char* text : {"3ms", "L30", "C", "+inf", "-infinity", "-inf3", "+∞"}) {
            CHECK(read(id, text) == kUnread);
        }
    }
}

TEST_CASE("params: 文字 → 値: Gain") {
    const struct { const char* text; double value; } readable[] = {
        {"-3.5", -3.5}, {"-3.5dB", -3.5}, {"-3.5 db", -3.5}, {"-3.5 DB", -3.5}, {"－３．５ｄＢ", -3.5},
        // マイナスに見える 5 文字: − ー ‐ – —
        {"\u22123", -3}, {"\u30FC3", -3}, {"\u20103", -3}, {"\u20133", -3}, {"\u20143", -3},
        {"-inf", -60}, {"-INF dB", -60}, {" - inf ", -60}, {"－ｉｎｆ", -60}, {"ーｉｎｆ", -60},
        {"-∞", -60}, {"−∞", -60}, {"ー∞ dB", -60},
        {"-60", -60}, {"-200", -60}, {"99", 6}, {"+6", 6},
    };
    for (ParamId id : kGains) {
        for (const auto& c : readable) {
            CAPTURE(c.text);
            CHECK(read(id, c.text) == c.value);
        }
    }
}

TEST_CASE("params: 文字 → 値: Pan") {
    const struct { const char* text; double value; } fixed[] = {
        {"L30", -30}, {"R30", 30}, {"l30", -30}, {"r 30", 30}, {"Ｌ３０", -30}, {"C", 0}, {"c", 0}, {"Ｃ", 0},
        {"-30", -30}, {"+30", 30}, {"ー３０", -30}, {"＋３０", 30},
        {"0", 0}, {"-0", 0}, {"L0", 0}, {"R0", 0},
        {"L30.4", -30}, {"L30.5", -31}, {"R30.5", 31}, {"-30.5", -31}, {"+.5", 1}, {"L.4", 0},
        {"L250", -100}, {"R250", 100}, {"+250", 100}, {"-250", -100},
    };
    for (ParamId id : kPans) {
        CAPTURE(static_cast<std::uint32_t>(id));
        for (double current : {-100.0, -1.0, 0.0, 1.0, 100.0}) {
            CAPTURE(current);
            for (const auto& c : fixed) {
                CAPTURE(c.text);
                const double v = read(id, c.text, current);
                CHECK(v == c.value);
                if (v == 0.0) CHECK_FALSE(std::signbit(v));
            }
            for (const char* text : {"L-5", "R+5", "-L5", "L", "R", "LR", "L R30", "30L", "C0", "CC", "30ms", "30dB", "-inf"}) {
                CAPTURE(text);
                CHECK(read(id, text, current) == kUnread);
            }
        }
        // 符号も L / R も無い数は、今いる側に置く
        CHECK(read(id, "30", -100) == -30);
        CHECK(read(id, "30", -1) == -30);
        CHECK(read(id, "30", 1) == 30);
        CHECK(read(id, "30", 100) == 30);
        CHECK(read(id, "３０．５", -1) == -31);
        CHECK(read(id, "250", -1) == -100);
    }
    // 今が中央なら、その段の側
    CHECK(read(ParamId::LPan, "30", 0) == -30);
    CHECK(read(ParamId::RPan, "30", 0) == 30);
}

TEST_CASE("params: 小数点はロケールに左右されない") {
    const std::string before = std::setlocale(LC_ALL, nullptr);
    std::setlocale(LC_ALL, "de_DE.UTF-8");  // 無い環境では変わらないだけ
    CHECK(plainToText(ParamId::LDelay, 12.5) == "12.5 ms");
    CHECK(read(ParamId::LDelay, "12.5") == 12.5);
    std::setlocale(LC_ALL, before.c_str());
}

TEST_CASE("params: 値の変換は確保しない") {
    const long before = allocationCount();
    double sum = 0.0;
    for (const ParamInfo& p : paramTable()) {
        sum += clampPlain(p.id, 1.0) + normalizedToPlain(p.id, 0.3) + plainToNormalized(p.id, 0.3);
    }
    CHECK(allocationCount() == before);
    CHECK(std::isfinite(sum));
}
