#include "vst2.hpp"

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif
// Some old plug-ins install a stub without advertising replacing support.
extern "C" EXPORT vst::Effect* VSTPluginMain(vst::Dispatch) {
    static vst::Effect effect{};
    effect.magic = vst::magic;
    effect.inputs = effect.outputs = 2;
    effect.dispatch = [](vst::Effect*, int32_t, int32_t, intptr_t, void*, float) -> intptr_t { return 0; };
    effect.replace = [](vst::Effect*, float**, float**, int32_t) {};
    return &effect;
}
