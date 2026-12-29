#pragma once

#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

// 中核のテストで使う試し音。
using Signal = std::vector<float>;

inline constexpr double kTwoPi = 6.28318530717958647693;

// 決まった種からの白色雑音(-1〜+1)。
inline Signal noise(unsigned seed, std::size_t n = 4096) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    Signal s(n);
    for (float& x : s) x = dist(rng);
    return s;
}
