#include "state.h"

#include <cstddef>
#include <cstring>

#include "base/source/fstreamer.h"

using namespace Steinberg;

namespace spn {

namespace {

constexpr char kMagic[4] = {'S', 'P', 'N', 'R'};
constexpr int32 kVersion = 1;

}  // namespace

bool writeState(IBStream* stream, const PlainValues& values) {
    if (!stream) return false;
    IBStreamer s(stream, kLittleEndian);
    if (s.writeRaw(kMagic, sizeof kMagic) != static_cast<TSize>(sizeof kMagic)) return false;
    if (!s.writeInt32(kVersion) || !s.writeInt32(kParamCount)) return false;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto id = static_cast<uint32>(paramTable()[i].id);
        if (!s.writeInt32u(id) || !s.writeDouble(values[i])) return false;
    }
    return true;
}

bool readState(IBStream* stream, PlainValues& values) {
    if (!stream) return false;
    IBStreamer s(stream, kLittleEndian);
    char magic[4] = {};
    int32 version = 0;
    int32 count = 0;
    if (s.readRaw(magic, sizeof magic) != static_cast<TSize>(sizeof magic)) return false;
    if (std::memcmp(magic, kMagic, sizeof magic) != 0) return false;
    // 新しい版も同じ読み方で読む
    if (!s.readInt32(version) || version < 1) return false;
    if (!s.readInt32(count) || count < 0) return false;

    PlainValues read{};
    for (std::size_t i = 0; i < read.size(); ++i) read[i] = paramTable()[i].defaultPlain;
    for (int32 n = 0; n < count; ++n) {
        uint32 id = 0;
        double plain = 0.0;
        if (!s.readInt32u(id) || !s.readDouble(plain)) return false;
        const ParamInfo* p = findParam(id);
        if (!p) continue;
        read[static_cast<std::size_t>(p - paramTable().data())] = clampPlain(p->id, plain);
    }
    values = read;
    return true;
}

}  // namespace spn
