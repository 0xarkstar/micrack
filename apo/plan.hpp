#pragma once

#include "channel.hpp"
#include "rack.hpp"

namespace micapo {
inline Program plan(mic::Rack& rack) {
    Program p;
    p.gain = rack.gain.load();
    unsigned n = 0;
    for (auto& fx : rack.plugins) {
        // Only effects instantiated by the built-in preset loader have a
        // known DSP and parameter layout. A manually loaded file is external.
        if (n == 7 || !fx->presetId || fx->count() > 9) {
            p.route = Route::stream;
            p.streamDelay = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, rack.latencySamples()));
            return p;
        }
        auto& slot = p.slot[n++];
        slot.id = static_cast<VoiceFx>(fx->presetId);
        slot.bypass = rack.dry.load() || fx->bypass.load();
        for (int j = 0; j < fx->count(); ++j) slot.values[j] = fx->get(j);
    }
    return p;
}
} // namespace micapo
