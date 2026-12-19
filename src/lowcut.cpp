#include "vst2.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace {
struct LowCut {
    vst::Effect effect{};
    std::atomic<float> cutoff{0.25f};
    float rate = 48000;
    float previous[2]{}, filtered[2]{};
};

LowCut& instance(vst::Effect* effect) {
    return *static_cast<LowCut*>(effect->object);
}

intptr_t dispatch(vst::Effect* e, int32_t op, int32_t, intptr_t value, void* data, float opt) {
    LowCut& fx = instance(e);
    char* text = static_cast<char*>(data);
    switch (op) {
    case vst::open: return 1;
    case vst::close: delete &fx; return 1;
    case vst::sampleRate: fx.rate = opt; return 1;
    case vst::power:
        if (value) {
            for (int c = 0; c < 2; ++c) fx.previous[c] = fx.filtered[c] = 0;
        }
        return 1;
    case vst::paramName: std::strcpy(text, "Cutoff"); return 1;
    case vst::paramDisplay: std::snprintf(text, 8, "%.0f", 20 + 240 * fx.cutoff.load()); return 1;
    case vst::paramUnit: std::strcpy(text, "Hz"); return 1;
    case vst::effectName:
    case vst::product: std::strcpy(text, "MicRack Low Cut"); return 1;
    case vst::vendor: std::strcpy(text, "MicRack"); return 1;
    case vst::pluginVersion: return 100;
    case vst::vstVersion: return 2400;
    default: return 0;
    }
}

void process(vst::Effect* e, float** input, float** output, int32_t frames) {
    auto& fx = instance(e);
    const float hz = 20 + 240 * fx.cutoff.load();
    const float pole = std::exp(-6.2831853f * hz / fx.rate);
    for (int c = 0; c < 2; ++c) {
        float last = fx.previous[c], y = fx.filtered[c];
        for (int i = 0; i < frames; ++i) {
            float x = input[c][i];
            y = pole * (y + (x - last));
            last = x;
            output[c][i] = y;
        }
        fx.previous[c] = last;
        fx.filtered[c] = std::fabs(y) < 1e-20f ? 0 : y;
    }
}
} // namespace

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

extern "C" EXPORT vst::Effect* VSTPluginMain(vst::Dispatch host) {
    if (!host || !host(nullptr, vst::version, 0, 0, nullptr, 0)) return nullptr;
    auto* fx = new (std::nothrow) LowCut;
    if (!fx) return nullptr;
    auto& e = fx->effect;
    e.magic = vst::magic;
    e.object = fx;
    e.dispatch = dispatch;
    e.set = [](vst::Effect* self, int32_t, float value) { instance(self).cutoff = value; };
    e.get = [](vst::Effect* self, int32_t) { return instance(self).cutoff.load(); };
    e.inputs = e.outputs = 2;
    e.programs = e.parameters = 1;
    e.flags = vst::canReplace;
    e.id = 0x4d724c43;
    e.version = 100;
    e.replace = process;
    return &e;
}
