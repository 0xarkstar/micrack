#include "vst2.hpp"
#include <cstdlib>

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif
// A stereo effect with an optional stereo key input and a mono output.
static vst::Dispatch host;
static bool powered = false, active = false;
static int rate = 0, block = 0;

static intptr_t receive(vst::Effect*, int op, int, intptr_t value, void*, float arg) {
    switch (op) {
    case vst::sampleRate: rate = static_cast<int>(arg); break;
    case vst::blockSize: block = static_cast<int>(value); break;
    case vst::power: powered = value != 0; break;
    case vst::start: active = true; break;
    case vst::stop: active = false; break;
    case vst::close: if (powered || active) std::abort(); break;
    }
    return 0;
}

static void render(vst::Effect* e, float** in, float** out, int frames) {
    if (!active || !powered || rate != 48000 || frames > block ||
        host(e, vst::getBlock, 0, 0, nullptr, 0) != block ||
        host(e, vst::getRate, 0, 0, nullptr, 0) != rate ||
        host(e, vst::level, 0, 0, nullptr, 0) != 2 ||
        host(e, vst::pinConnected, 2, 0, nullptr, 0) != 1) std::abort();
    for (int i = 0; i < frames; ++i) {
        if (in[2][i] != 0 || in[3][i] != 0) std::abort();
        out[0][i] = in[0][i] - in[1][i];
    }
}

extern "C" EXPORT vst::Effect* VSTPluginMain(vst::Dispatch callback) {
    host = callback;
    static vst::Effect effect{};
    effect.magic = vst::magic;
    effect.inputs = 4;
    effect.outputs = 1;
    effect.flags = vst::canReplace;
    effect.dispatch = receive;
    effect.replace = render;
    return &effect;
}
