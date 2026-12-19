#pragma once
#include "params.hpp"

namespace rackfx {

inline float amplitude(float dB) { return std::pow(10.f, dB * .05f); }

// A sample-peak limiter. Link the channels to keep the stereo image fixed.
class Limit {
    float ms = 48, reduction = 1;
public:
    inline static constexpr Param params[] = {
        {"Thresh", "dB", -42, 0, -6},
        {"Ceiling", "dB", -12, 0, -1},
        {"Release", "ms", 5, 800, 100}
    };
    void reset(double rate) noexcept { ms = float(rate * .001); reduction = 1; }
    int latency() const noexcept { return 0; }
    void process(const float* l, const float* r, float* a, float* b, int n, const float* p) noexcept {
        float ceiling = amplitude(p[1]), gain = ceiling / amplitude(p[0]);
        float recover = -std::expm1(-1.f / (ms * p[2]));
        for (int i = 0; i < n; ++i) {
            float x = l[i] * gain, y = r[i] * gain;
            float peak = std::max(std::abs(x), std::abs(y));
            reduction += (1 - reduction) * recover;
            if (peak * reduction > ceiling) reduction = ceiling / peak;
            a[i] = x * reduction;
            b[i] = y * reduction;
        }
    }
};

// Downward expander. The detector holds through syllable gaps, then the gain
// follows a continuous curve below threshold instead of switching on and off.
class Gate {
    float ms = 48, gain = 0, envelope = 0;
    int hold = 0;
public:
    inline static constexpr Param params[] = {
        {"Thresh", "dB", -80, -10, -44},
        {"Slope", ":1", 1, 10, 2.5f},
        {"Attack", "ms", .25f, 50, 2},
        {"Hold", "ms", 0, 500, 95},
        {"Release", "ms", 5, 1500, 105},
        {"Range", "dB", 0, 90, 45}
    };
    void reset(double rate) noexcept {
        ms = float(rate * .001);
        gain = envelope = 0;
        hold = 0;
    }
    int latency() const noexcept { return 0; }
    void process(const float* l, const float* r, float* a, float* b, int n, const float* p) noexcept {
        float threshold = amplitude(p[0]), floor = amplitude(-p[5]);
        float attack = -std::expm1(-1.f / (ms * p[2]));
        float release = -std::expm1(-1.f / (ms * p[4]));
        float decay = std::exp(-1.f / (ms * 8));
        for (int i = 0; i < n; ++i) {
            float peak = std::max(std::abs(l[i]), std::abs(r[i]));
            envelope = std::max(peak, envelope > 1e-15f ? envelope * decay : 0.f);
            float target = 1;
            if (envelope >= threshold) hold = int(ms * p[3]);
            else if (hold > 0) --hold;
            else if (p[1] > 1) target = std::max(floor, std::pow(envelope / threshold, p[1] - 1));
            gain += (target - gain) * (target > gain ? attack : release);
            a[i] = l[i] * gain;
            b[i] = r[i] * gain;
        }
    }
};

} // namespace rackfx
