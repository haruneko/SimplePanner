#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

#include "doctest.h"
#include "host.h"
#include "public.sdk/source/common/memorystream.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using spn::ParamId;

namespace {

// 状態のバイト列。ホストの CPU に関係なくリトルエンディアンで組む(DESIGN §4.4)。
struct Bytes {
    std::vector<char> data;
    Bytes& text(const char* s) {
        data.insert(data.end(), s, s + std::strlen(s));
        return *this;
    }
    Bytes& bits(std::uint64_t v, int size) {
        for (int i = 0; i < size; ++i) data.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
        return *this;
    }
    Bytes& i32(int v) { return bits(static_cast<std::uint32_t>(v), 4); }
    Bytes& item(std::uint32_t id, double v) {
        std::uint64_t u = 0;
        std::memcpy(&u, &v, sizeof u);
        return bits(id, 4).bits(u, 8);
    }
    static Bytes header(int version, int count) {
        return Bytes().text("SPNR").i32(version).i32(count);
    }
};

tresult load(spn::Plugin& plugin, std::vector<char> bytes) {
    MemoryStream stream(bytes.data(), static_cast<TSize>(bytes.size()));
    return plugin.setState(&stream);
}
tresult load(spn::Plugin& plugin, const Bytes& b) { return load(plugin, b.data); }

std::vector<char> save(spn::Plugin& plugin) {
    MemoryStream stream;
    REQUIRE(plugin.getState(&stream) == kResultOk);
    return {stream.getData(), stream.getData() + stream.getSize()};
}

void set(spn::Plugin& plugin, ParamId id, double plain) {
    plugin.setParamNormalized(tag(id), spn::plainToNormalized(id, plain));
}

double plainOf(spn::Plugin& plugin, ParamId id) {
    return spn::normalizedToPlain(id, plugin.getParamNormalized(tag(id)));
}

const std::pair<ParamId, double> kValues[] = {
    {ParamId::LGain, -4.0}, {ParamId::LPan, -30.0}, {ParamId::LDelay, 3.0},
    {ParamId::RGain, 2.5},  {ParamId::RPan, 40.0},  {ParamId::RDelay, 7.7}};

Bytes stateOf(const std::pair<ParamId, double> (&values)[6]) {
    Bytes b = Bytes::header(1, 6);
    for (const auto& [id, plain] : values) b.item(tag(id), plain);
    return b;
}

// 値をそのまま中核に渡した時の音。
Stereo directly(const std::pair<ParamId, double> (&values)[6], const Signal& l, const Signal& r) {
    Reference ref;
    for (const auto& [id, plain] : values) ref.panner.setParam(id, plain);
    return ref.run(l, r);
}

}  // namespace

TEST_CASE("状態: 書き出しの形式") {
    Host h;
    // 正規化値から戻しても端数が出ない値を選ぶ
    const std::pair<ParamId, double> values[] = {
        {ParamId::LGain, -60.0}, {ParamId::LPan, 0.0},   {ParamId::LDelay, 12.5},
        {ParamId::RGain, 6.0},   {ParamId::RPan, -30.0}, {ParamId::RDelay, 50.0}};
    for (const auto& [id, plain] : values) set(*h.plugin, id, plain);
    CHECK((save(*h.plugin) == stateOf(values).data));
}

TEST_CASE("状態: 書き出して別のものに読み込むと、値と、最初のサンプルからの音が一致する") {
    const Signal l = noise(31), r = noise(32);
    Host a, b;
    for (const auto& [id, plain] : kValues) set(*a.plugin, id, plain);
    const std::vector<char> saved = save(*a.plugin);
    Stereo out;
    SUBCASE("動いているものに読み込む") {
        REQUIRE(load(*b.plugin, saved) == kResultOk);
        out = b.run(l, r);
    }
    SUBCASE("setActive の前に読み込む") {
        b.plugin->setActive(false);
        REQUIRE(load(*b.plugin, saved) == kResultOk);
        b.plugin->setActive(true);
        b.plugin->setProcessing(true);
        out = b.run(l, r);
    }
    SUBCASE("setProcessing の後、パラメータだけの呼び出しが先に来る") {
        b.plugin->setProcessing(true);
        REQUIRE(load(*b.plugin, saved) == kResultOk);
        b.flush();
        out = b.run(l, r);
    }
    for (const auto& [id, plain] : kValues) {
        CAPTURE(tag(id));
        CHECK(plainOf(*b.plugin, id) == doctest::Approx(plain).epsilon(1e-12));
    }
    const Stereo expected = directly(kValues, l, r);
    for (std::size_t i = 0; i < l.size(); ++i) {
        REQUIRE(std::fabs(out.left[i] - expected.left[i]) <= 1e-6f);
        REQUIRE(std::fabs(out.right[i] - expected.right[i]) <= 1e-6f);
    }
}

TEST_CASE("状態: 初期状態を何度保存して開き直しても、音は入力のまま") {
    const Signal l = noise(33, 48000), r = noise(34, 48000);
    std::vector<char> saved;
    for (int i = 0; i < 20; ++i) {
        Host h;
        if (!saved.empty()) REQUIRE(load(*h.plugin, saved) == kResultOk);
        saved = save(*h.plugin);
        CHECK((h.run(l, r) == Stereo{l, r}));
    }
}

TEST_CASE("状態: 鳴らしている途中で読み込むと、滑らかに変わる") {
    const Signal l = noise(35), r = noise(36);
    Host h;
    Reference ref;
    CHECK((h.run(l, r) == ref.run(l, r)));
    REQUIRE(load(*h.plugin, stateOf(kValues)) == kResultOk);
    for (const auto& [id, plain] : kValues) ref.panner.setParam(id, plain);
    CHECK((h.run(l, r) == ref.run(l, r)));
}

TEST_CASE("状態: 同じブロックのパラメータ変更は、読み込んだ値より後に効く") {
    const Signal l = noise(37), r = noise(38);
    Host h;
    REQUIRE(load(*h.plugin, Bytes::header(1, 1).item(100, -60.0)) == kResultOk);
    h.param(0, ParamId::LGain, 0.0);
    CHECK((h.run(l, r) == Stereo{l, r}));
}

TEST_CASE("状態: 知らない ID は飛ばし、無い ID は初期値、範囲外は丸める") {
    Host h;
    spn::Plugin& p = *h.plugin;
    for (const auto& [id, plain] : kValues) set(p, id, plain);
    const Bytes b = Bytes::header(1, 6)
                        .item(12345, 3.0)
                        .item(100, -999.0)
                        .item(101, 29.6)
                        .item(102, 1e9)
                        .item(200, std::numeric_limits<double>::quiet_NaN())
                        .item(201, -std::numeric_limits<double>::infinity());
    REQUIRE(load(p, b) == kResultOk);
    CHECK(plainOf(p, ParamId::LGain) == -60.0);
    CHECK(plainOf(p, ParamId::LPan) == 30.0);
    CHECK(plainOf(p, ParamId::LDelay) == 50.0);
    CHECK(plainOf(p, ParamId::RGain) == doctest::Approx(0.0).epsilon(1e-12));
    CHECK(plainOf(p, ParamId::RPan) == -100.0);
    CHECK(plainOf(p, ParamId::RDelay) == 0.0);
    const std::pair<ParamId, double> expected[] = {
        {ParamId::LGain, -60.0}, {ParamId::LPan, 30.0},   {ParamId::LDelay, 50.0},
        {ParamId::RGain, 0.0},   {ParamId::RPan, -100.0}, {ParamId::RDelay, 0.0}};
    const Signal l = noise(39), r = noise(40);
    CHECK((h.run(l, r) == directly(expected, l, r)));
}

TEST_CASE("状態: 版が新しくても、後ろに続きがあっても読む") {
    Host h;
    CHECK(load(*h.plugin, Bytes::header(2, 1).item(102, 25.0).text("extra")) == kResultOk);
    CHECK(plainOf(*h.plugin, ParamId::LDelay) == 25.0);
}

TEST_CASE("状態: 壊れていれば失敗を返し、何も変えない") {
    Host h;
    spn::Plugin& p = *h.plugin;
    set(p, ParamId::LPan, 40.0);
    const auto before = save(p);
    Bytes truncated = Bytes::header(1, 2).item(100, 1.0).item(102, 1.0);
    truncated.data.pop_back();
    const std::vector<char> broken[] = {
        {},
        Bytes().text("SPN").data,
        Bytes().text("RPBS").i32(1).i32(1).item(100, 1.0).data,
        Bytes().text("SPNR").i32(1).data,
        Bytes::header(0, 1).item(100, 1.0).data,
        Bytes::header(1, -1).item(100, 1.0).data,
        Bytes::header(1, 2000000000).item(100, 1.0).data,
        truncated.data,
    };
    for (const auto& bytes : broken) {
        CAPTURE(bytes.size());
        CHECK(load(p, bytes) != kResultOk);
        CHECK((save(p) == before));
    }
    CHECK(p.setState(nullptr) != kResultOk);
    CHECK(p.getState(nullptr) != kResultOk);
    // 音の側にも何も渡っていない
    const Signal l = noise(41), r = noise(42);
    CHECK((h.run(l, r) == Stereo{l, r}));
}

TEST_CASE("状態: 鳴らしながら別のスレッドで読み込んでも、最後の値に落ち着く") {
    const Signal l = noise(43, 64), r = noise(44, 64);
    const std::pair<ParamId, double> other[] = {
        {ParamId::LGain, 6.0},  {ParamId::LPan, 100.0},  {ParamId::LDelay, 50.0},
        {ParamId::RGain, -9.0}, {ParamId::RPan, -100.0}, {ParamId::RDelay, 1.0}};
    Host h;
    std::atomic<bool> isDone{false};
    bool isOk = true;
    std::thread loader([&] {
        for (int i = 0; i < 2000; ++i) {
            isOk = load(*h.plugin, stateOf(other)) == kResultOk && isOk;
            isOk = load(*h.plugin, stateOf(kValues)) == kResultOk && isOk;
        }
        isDone = true;
    });
    while (!isDone) h.run(l, r);
    loader.join();
    CHECK(isOk);
    h.run(l, r);
    h.plugin->setProcessing(true);
    const Signal longL = noise(45), longR = noise(46);
    CHECK((h.run(longL, longR) == directly(kValues, longL, longR)));
}
