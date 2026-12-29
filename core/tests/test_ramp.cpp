#include "doctest.h"
#include "ramp.h"

#include <cmath>
#include <initializer_list>
#include <vector>

using namespace spn;

namespace {

std::vector<double> run(Ramp& ramp, int samples) {
    std::vector<double> out;
    for (int i = 0; i < samples; ++i) out.push_back(ramp.next());
    return out;
}

Ramp rampAt(double value, int length) {
    Ramp ramp;
    ramp.setLength(length);
    ramp.setTarget(value);
    ramp.snap();
    return ramp;
}

}  // namespace

TEST_CASE("ramp: ちょうど N サンプルで、目標と厳密に一致する") {
    // 0.1 や 1/3 は足し算の誤差が残る値
    for (int length : {1, 7, 882, 960, 1920}) {
        for (double target : {0.0, 0.1, 1.0 / 3.0, 1.9952623149688795}) {
            CAPTURE(length);
            CAPTURE(target);
            Ramp ramp = rampAt(0.7, length);
            ramp.setTarget(target);
            const std::vector<double> out = run(ramp, length + 10);
            const auto n = static_cast<std::size_t>(length);
            if (n > 1) CHECK(out[n - 2] != target);
            for (std::size_t i = n - 1; i < out.size(); ++i) CHECK(out[i] == target);
        }
    }
}

TEST_CASE("ramp: 1 サンプルの変化が、変化量 ÷ N を超えない") {
    Ramp ramp = rampAt(1.0, 960);
    ramp.setTarget(0.0);
    double previous = 1.0;
    for (double v : run(ramp, 1000)) {
        CHECK(std::fabs(v - previous) <= 1.0 / 960 + 1e-12);
        CHECK(v <= previous);
        previous = v;
    }
}

TEST_CASE("ramp: 途中で目標が変わったら、今の値からまた N サンプルで向かう") {
    Ramp ramp = rampAt(0.0, 100);
    ramp.setTarget(1.0);
    const double middle = run(ramp, 30).back();
    CHECK(middle == doctest::Approx(0.3));
    ramp.setTarget(-0.1);
    const std::vector<double> out = run(ramp, 100);
    CHECK(out[0] == doctest::Approx(middle - 0.4 / 100));
    CHECK(out[98] != -0.1);
    CHECK(out[99] == -0.1);
}

TEST_CASE("ramp: 同じ目標をもう一度渡しても、かかる長さは延びない") {
    Ramp ramp = rampAt(0.0, 100);
    ramp.setTarget(1.0);
    run(ramp, 50);
    ramp.setTarget(1.0);
    CHECK(run(ramp, 50).back() == 1.0);
}

TEST_CASE("ramp: snap ですぐ目標になる") {
    Ramp ramp = rampAt(0.0, 100);
    ramp.setTarget(0.3);
    run(ramp, 10);
    ramp.snap();
    CHECK(ramp.next() == 0.3);
    CHECK(ramp.next() == 0.3);
}
