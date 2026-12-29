#include "doctest.h"
#include "mix.h"

#include <cmath>
#include <initializer_list>

using namespace spn;

namespace {

const double kHalfPower = std::sqrt(0.5);

// 音量と定位を合わせた係数。Panner が掛けるのと同じ形。
MixGains mixGains(double gainDb, double pan) {
    const double g = amplitudeOf(gainDb);
    const MixGains p = panGains(pan);
    return {g * p.left, g * p.right};
}

bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; }

}  // namespace

TEST_CASE("mix: 端では反対側が厳密に 0、同じ側は元の大きさ") {
    CHECK(mixGains(0.0, -100.0).left == 1.0);
    CHECK(mixGains(0.0, -100.0).right == 0.0);
    CHECK(mixGains(0.0, 100.0).left == 0.0);
    CHECK(mixGains(0.0, 100.0).right == 1.0);
}

TEST_CASE("mix: 中央では左右が厳密に等しく、約 -3 dB") {
    for (double db : {0.0, 6.0, -13.7}) {
        const MixGains g = mixGains(db, 0.0);
        CHECK(g.left == g.right);
        CHECK(near(g.left, std::pow(10.0, db / 20.0) * kHalfPower, 1e-12));
    }
}

TEST_CASE("mix: どの段でもパワーの合計が変わらず、左から右へ順に移る") {
    MixGains previous{2.0, -1.0};
    for (int pan = -100; pan <= 100; ++pan) {
        CAPTURE(pan);
        const MixGains g = mixGains(0.0, pan);
        CHECK(near(g.left * g.left + g.right * g.right, 1.0, 1e-12));
        CHECK(g.left < previous.left);
        CHECK(g.right > previous.right);
        previous = g;
        const MixGains mirrored = mixGains(0.0, -pan);
        CHECK(near(g.left, mirrored.right, 1e-12));
        CHECK(near(g.right, mirrored.left, 1e-12));
    }
}

TEST_CASE("mix: 音量") {
    CHECK(near(mixGains(-6.0, -100.0).left, 0.5012, 5e-5));
    CHECK(near(mixGains(6.0, -100.0).left, 1.9953, 5e-5));
    CHECK(mixGains(-59.9, -100.0).left > 0.0);
    for (int pan : {-100, -37, 0, 37, 100}) {
        CHECK(mixGains(-60.0, pan).left == 0.0);
        CHECK(mixGains(-60.0, pan).right == 0.0);
    }
}

TEST_CASE("mix: 代表的な段の係数(公開後に変えない)") {
    const struct { double pan, left, right; } fixed[] = {
        {-100, 1.0, 0.0},
        {-50, 0.9238795325112867, 0.3826834323650898},
        {0, 0.7071067811865476, 0.7071067811865476},
        {30, 0.5224985647159489, 0.8526401643540922},
        {100, 0.0, 1.0},
    };
    for (const auto& f : fixed) {
        CAPTURE(f.pan);
        CHECK(near(mixGains(0.0, f.pan).left, f.left, 1e-14));
        CHECK(near(mixGains(0.0, f.pan).right, f.right, 1e-14));
    }
}
