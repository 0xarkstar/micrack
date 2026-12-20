#pragma once

#include "clean.hpp"
#include "rnnoise.hpp"
#include "dynamics.hpp"
#include "space.hpp"
#include "tune.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <type_traits>

namespace rackfx {
#define NAME_IMPL(x) #x
#define NAME(x) NAME_IMPL(x)
using Engine = MR_EFFECT;
inline constexpr char name[] = NAME(MR_EFFECT);
inline constexpr char product[] = "MicRack " NAME(MR_EFFECT);
inline constexpr char controller[] = "MicRack " NAME(MR_EFFECT) " Controller";
#undef NAME
#undef NAME_IMPL

// Two fixed letters per effect keep the VST2 ID and VST3 IDs stable across builds.
inline constexpr int uid = 0x4d520000 | (int(name[0]) << 8) | int(name[1]);
inline constexpr auto& specs = Engine::params;
inline constexpr int count = int(std::size(specs));

inline void format(int i, float x, char* dst, size_t bytes) {
    const Param& p = specs[i];
    float v = p.plain(x);
    if (p.labels) std::snprintf(dst, bytes, "%s", p.labels[int(v)]);
    else std::snprintf(dst, bytes, p.step >= 1 ? "%.0f" : "%.2f", double(v));
}

struct Controls {
    std::atomic<float> values[count];
    Controls() {
        for (int i = 0; i < count; ++i) values[i] = specs[i].normalized(specs[i].initial);
    }
    float get(int i) const { return i >= 0 && i < count ? values[i].load() : 0.f; }
    void set(int i, float x) {
        if (i >= 0 && i < count && std::isfinite(x))
            values[i] = specs[i].normalized(specs[i].plain(x));
    }
};

struct Audio : Controls {
    Engine engine;
    double rate = 48000;
    Audio() { engine.reset(rate); }
    static bool supports(double hz) { return hz >= 8000 && hz <= 192000; }
    void prepare(double hz) {
        rate = hz;
        engine.reset(rate);
    }
    int tail() const {
        if constexpr (std::is_same_v<Engine, Echo>) return int(135 * rate);
        if constexpr (std::is_same_v<Engine, Space>) return int(8 * rate);
        if constexpr (std::is_same_v<Engine, Clean>) return 2 * engine.latency();
        return engine.latency();
    }
    // A packed stereo FFT can sum 1024 complex samples before squaring
    // and adding a pair of bins. Reject upstream overflow before it can
    // poison the spectral estimate or a delay line (float exponent < 128).
    static float sample(float x) { return std::abs(x) <= 0x1p51f ? x : 0.f; }
    // Copy small blocks so mono, in-place buffers and silent inputs all follow
    // the same path. Never let non-finite input reach the delay lines.
    void render(float** in, float** out, int channels, int offset, int frames, uint64_t silence = 0) {
        float p[count];
        for (int i = 0; i < count; ++i) p[i] = specs[i].plain(get(i));
        float l[512], r[512];
        while (frames > 0) {
            int n = std::min(512, frames);
            for (int i = 0; i < n; ++i) {
                float a = silence & 1 ? 0.f : in[0][offset + i];
                float b = channels == 1 ? a : (silence & 2 ? 0.f : in[1][offset + i]);
                l[i] = sample(a);
                r[i] = sample(b);
            }
            engine.process(l, r, l, r, n, p);
            for (int i = 0; i < n; ++i) {
                if (channels == 1) out[0][offset+i] = .5f * (l[i] + r[i]);
                else {
                    out[0][offset+i] = l[i];
                    out[1][offset+i] = r[i];
                }
            }
            frames -= n;
            offset += n;
        }
    }
};
} // namespace rackfx
