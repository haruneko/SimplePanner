#include <cstddef>
#include <random>
#include <vector>

#include "doctest.h"
#include "spn/panner.h"

using spn::Panner;

namespace {

using Signal = std::vector<float>;

Signal noise(unsigned seed, std::size_t n = 4096) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    Signal s(n);
    for (float& x : s) x = dist(rng);
    return s;
}

int size(const Signal& s) { return static_cast<int>(s.size()); }

}  // namespace

TEST_CASE("初期状態では何も変えない") {
    const Signal l = noise(1), r = noise(2);
    Signal outL(l.size(), 99.0f), outR(l.size(), 99.0f);
    Panner{}.process(l.data(), r.data(), outL.data(), outR.data(), size(l));
    CHECK((outL == l));
    CHECK((outR == r));
}

TEST_CASE("初期状態では何も変えない: 入力と出力が同じ場所") {
    const Signal l = noise(1), r = noise(2);
    Signal a = l, b = r;
    SUBCASE("そのまま") {
        Panner{}.process(a.data(), b.data(), a.data(), b.data(), size(a));
        CHECK((a == l));
        CHECK((b == r));
    }
    SUBCASE("左右が入れ違い") {
        Panner{}.process(a.data(), b.data(), b.data(), a.data(), size(a));
        CHECK((b == l));
        CHECK((a == r));
    }
}

TEST_CASE("モノラルの入力: 出力の左右それぞれが入力と一致する") {
    const Signal in = noise(3);
    Signal a = in, b(in.size(), 99.0f);
    SUBCASE("出力の左が入力と同じ場所") {
        Panner{}.process(a.data(), a.data(), a.data(), b.data(), size(a));
    }
    SUBCASE("出力の右が入力と同じ場所") {
        Panner{}.process(a.data(), a.data(), b.data(), a.data(), size(a));
    }
    CHECK((a == in));
    CHECK((b == in));
}

TEST_CASE("nullptr の入力は無音として扱い、出力は全部書く") {
    const Signal in = noise(4);
    const Signal silence(in.size(), 0.0f);
    Signal outL(in.size(), 99.0f), outR(in.size(), 99.0f);
    SUBCASE("左だけ無い") {
        Panner{}.process(nullptr, in.data(), outL.data(), outR.data(), size(in));
        CHECK((outL == silence));
        CHECK((outR == in));
    }
    SUBCASE("右だけ無い") {
        Panner{}.process(in.data(), nullptr, outL.data(), outR.data(), size(in));
        CHECK((outL == in));
        CHECK((outR == silence));
    }
    SUBCASE("両方無い") {
        Panner{}.process(nullptr, nullptr, outL.data(), outR.data(), size(in));
        CHECK((outL == silence));
        CHECK((outR == silence));
    }
}
