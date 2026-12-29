#include "pluginstate.h"

#include "base/source/fstreamer.h"

#include <cmath>

namespace Steinberg {
namespace SimplePanner {

namespace {
constexpr int32 kStateVersion = 1;
}

//------------------------------------------------------------------------
bool readState(IBStream* stream, ParameterValues& values)
{
    if (!stream)
        return false;

    IBStreamer streamer(stream, kLittleEndian);
    int32 version = 0;
    if (!streamer.readInt32(version) || version != kStateVersion)
        return false;

    ParameterValues loaded{};
    for (double& value : loaded)
    {
        if (!streamer.readDouble(value) || !std::isfinite(value))
            return false;
        value = clampNormalized(value);
    }
    values = loaded;
    return true;
}

//------------------------------------------------------------------------
bool writeState(IBStream* stream, const ParameterValues& values)
{
    if (!stream)
        return false;

    IBStreamer streamer(stream, kLittleEndian);
    if (!streamer.writeInt32(kStateVersion))
        return false;
    for (double value : values)
        if (!streamer.writeDouble(value))
            return false;
    return true;
}

} // namespace SimplePanner
} // namespace Steinberg
