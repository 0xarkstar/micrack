#pragma once

#include "rack.hpp"
#include "../apo/channel.hpp"
#include "clean.hpp"
#include "dynamics.hpp"
#include "space.hpp"
#include "tune.hpp"
#include <initializer_list>
#include <iterator>

namespace mic {
struct VoiceSlot {
    micapo::VoiceFx id;
    const char* effect;
    bool bypass;
};

enum class VoicePreset { full, game, cafe };
inline constexpr std::initializer_list<VoiceSlot> gameChain{
    {micapo::VoiceFx::gate, "Gate", false}, {micapo::VoiceFx::limit, "Limit", false}
};
inline constexpr std::initializer_list<VoiceSlot> cafeChain{
    {micapo::VoiceFx::clean, "Clean", false}, {micapo::VoiceFx::gate, "Gate", false}, {micapo::VoiceFx::limit, "Limit", false}
};
inline constexpr std::initializer_list<VoiceSlot> voiceChain{
    {micapo::VoiceFx::limit, "Limit", false}, {micapo::VoiceFx::clean, "Clean", false}, {micapo::VoiceFx::gate, "Gate", false},
    {micapo::VoiceFx::tune, "Tune", true}, {micapo::VoiceFx::echo, "Echo", true}, {micapo::VoiceFx::space, "Space", true}, {micapo::VoiceFx::limit, "Limit", false}
};

// Build off to the side while stopped. Never leave the user's current chain
// half-replaced if a file is missing or a module fails to initialize.
template<class Resolve>
vst3::Path loadVoiceChain(Rack& rack, Resolve resolve, VoicePreset preset = VoicePreset::full) {
    decltype(rack.plugins) next;
    auto slots = preset == VoicePreset::game ? gameChain : preset == VoicePreset::cafe ? cafeChain : voiceChain;
    for (auto slot : slots) {
        auto path = resolve(slot.effect);
        auto fx = std::make_unique<Plugin>();
        if (fx->load(path.c_str()) != Plugin::Error::ok) return path;
        // Match the plug-in's layout with the DSP compiled into the APO.
        constexpr int counts[] = {0, std::size(rackfx::Limit::params), std::size(rackfx::Clean::params),
            std::size(rackfx::Gate::params), std::size(rackfx::Tune::params),
            std::size(rackfx::Echo::params), std::size(rackfx::Space::params)};
        int32_t expected = 0x4d520000 | (slot.effect[0] << 8) | slot.effect[1];
        if (fx->count() != counts[static_cast<unsigned>(slot.id)] ||
            (!fx->vst3Effect() && fx->vst2Id() != expected)) return path;
        fx->presetId = static_cast<unsigned>(slot.id);
        fx->bypass = slot.bypass;
#ifdef _WIN32
        fx->name = path.filename().wstring();
#endif
        next.push_back(std::move(fx));
    }
    rack.plugins.swap(next);
    rack.dry = false;
    return {};
}
} // namespace mic
