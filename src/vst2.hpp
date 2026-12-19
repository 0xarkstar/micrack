#pragma once

#include <cstddef>
#include <cstdint>

// VST 2.4 binary interface for 64-bit audio effects.
namespace vst {
struct Effect;
using Dispatch = intptr_t (*)(Effect*, int32_t, int32_t, intptr_t, void*, float);
using Entry = Effect* (*)(Dispatch);
using Process = void (*)(Effect*, float**, float**, int32_t);

struct Effect {
    int32_t magic;
    Dispatch dispatch;
    Process accumulate;
    void (*set)(Effect*, int32_t, float);
    float (*get)(Effect*, int32_t);
    int32_t programs, parameters, inputs, outputs, flags;
    intptr_t reserved[2];
    int32_t latency, quality[2];
    float ioRatio;
    void *object, *user;
    int32_t id, version;
    Process replace;
    void (*replaceDouble)(Effect*, double**, double**, int32_t);
    char future[56];
};

static_assert(sizeof(Effect) == 192 && offsetof(Effect, replace) == 120);
constexpr int32_t magic = 0x56737450;
constexpr int hasEditor = 1, canReplace = 16, isSynth = 256;
struct Rect { int16_t top, left, bottom, right; };

enum PluginCall {
    open = 0, close = 1, paramUnit = 6, paramDisplay = 7, paramName = 8,
    sampleRate = 10, blockSize = 11, power = 12, editorRect = 13,
    editorOpen = 14, editorClose = 15, editorIdle = 19, effectName = 45,
    vendor = 47, product = 48, pluginVersion = 49, vstVersion = 58,
    start = 71, stop = 72
};
enum HostCall {
    version = 1, pinConnected = 4, resize = 15, getRate = 16,
    getBlock = 17, replacing = 22, level = 23, hostVendor = 32,
    hostName = 33, hostVersion = 34, canDo = 37, language = 38
};
} // namespace vst
