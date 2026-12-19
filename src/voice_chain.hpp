#pragma once

#include "rack.hpp"
#include <initializer_list>

namespace mic {
struct VoiceSlot {
    const char* effect;
    bool bypass;
};

enum class VoicePreset { full, game, cafe };
inline constexpr std::initializer_list<VoiceSlot> gameChain{
    {"Gate", false}, {"Limit", false}
};
inline constexpr std::initializer_list<VoiceSlot> cafeChain{
    {"Clean", false}, {"Gate", false}, {"Limit", false}
};
inline constexpr std::initializer_list<VoiceSlot> voiceChain{
    {"Limit", false}, {"Clean", false}, {"Gate", false},
    {"Tune", true}, {"Echo", true}, {"Space", true}, {"Limit", false}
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
