#pragma once

#include "params.hpp"
#include "../third_party/rnnoise/include/rnnoise.h"
#include <cstddef>

namespace rackfx {

// RNNoise consumes a 10 ms, signed-PCM-scale mono frame and reconstructs
// a signal two frames behind. We collect one more frame across callbacks.
class RNNoise {
    static constexpr int hop = 480, coreHz = 48000;
    // Two Butterworth sections reject ultrasound before downsampling
    // high-rate microphones. The common 48 kHz path stays bit-identical.
    struct Lowpass {
        float b, a1, a2, z1, z2;
        void reset(double rate, double q) noexcept {
            double k = std::tan(3.141592653589793 * 20000. / rate);
            double den = 1 + k/q + k*k;
            b = float(k*k/den);
            a1 = float(2*(k*k - 1)/den);
            a2 = float((1 - k/q + k*k)/den);
            z1 = z2 = 0;
        }
        float filter(float x) noexcept {
            float y = b*x + z1;
            z1 = 2*b*x - a1*y + z2;
            z2 = b*x - a2*y;
            return y;
        }
    };
    struct Channel {
        Lowpass low, high;
        // The opaque state uses the vendored C API's preallocated path.
        // No malloc or file access is allowed on an APO callback or reset.
        alignas(std::max_align_t) std::byte storage[49152];
        DenoiseState* state() { return reinterpret_cast<DenoiseState*>(storage); }
        float input[hop], output[hop], dry[5760], history[8], previous;
    } channels[2];
    int used = 0, cursor = 0, head = 0, delay = 0, hold = 0;
    double hz = coreHz, phase = 0, offset = 0;
    bool ready = false;

    void runFrame(const float* p) noexcept {
        float probability = 0;
        for (auto& c : channels)
            probability = std::max(probability, rnnoise_process_frame(c.state(), c.output, c.input));
        // Link detection across both channels so a quiet ear doesn't cut
        // out by itself. An initial non-speech frame never starts a hold.
        if (probability >= p[0]) hold = int(std::ceil(p[1] / 10.f));
        else if (hold > 0) --hold;
        else for (auto& c : channels) std::fill_n(c.output, hop, 0.f);
        used = 0;
    }
public:
    inline static constexpr Param params[] = {
        {"VAD", "", 0, 1, .4f, .01f},
        {"Hold", "ms", 0, 1000, 300, 10},
        {"Mix", "%", 0, 100, 100, 1}
    };
    static int latencyAt(double rate) noexcept { return int(std::ceil(rate * 3 / 100)); }
    int latency() const noexcept { return delay; }
    void reset(double rate) noexcept {
        hz = std::clamp(rate, 8000., 192000.);
        delay = latencyAt(hz);
        offset = delay * double(coreHz) - 3 * hop * hz;
        used = cursor = head = hold = 0;
        phase = 0;
        ready = rnnoise_get_frame_size() == hop && size_t(rnnoise_get_size()) <= sizeof(channels[0].storage);
        for (auto& c : channels) {
            ready = ready && rnnoise_init(c.state(), nullptr) == 0;
            std::fill_n(c.output, hop, 0.f);
            std::fill_n(c.dry, delay, 0.f);
            std::fill_n(c.history, 8, 0.f);
            if (hz > coreHz) {
                c.low.reset(hz, .5411961001);
                c.high.reset(hz, 1.306562965);
            }
            c.previous = 0;
        }
    }
    void process(const float* left, const float* right, float* a, float* b,
                 int frames, const float* p) noexcept {
        if (!ready) {
            std::fill_n(a, frames, 0.f);
            std::fill_n(b, frames, 0.f);
            return;
        }
        const float mix = .01f * p[2];
        for (int i=0; i<frames; ++i) {
            const float x[2] = {left[i], right[i]};
            float sample[2];
            for (int k = 0; k < 2; ++k)
                sample[k] = std::isfinite(x[k]) ? std::clamp(x[k],-1.f,1.f) : 0.f;
            float filtered[2] = {sample[0], sample[1]};
            if (hz > coreHz) for (int k=0;k<2;++k) {
                auto& c = channels[k];
                filtered[k] = c.high.filter(c.low.filter(sample[k]));
            }
            // Fractional input position is carried across every host block.
            phase += coreHz;
            while (phase >= hz) {
                phase -= hz;
                head = (head+1)&7;
                for (int k=0;k<2;++k) {
                    auto& c = channels[k];
                    float v = filtered[k] + (c.previous - filtered[k]) * float(phase / coreHz);
                    c.input[used] = v * 32767.f;
                    c.history[head] = c.output[used];
                }
                if (++used == hop) runFrame(p);
            }
            // At most six 48 kHz samples compensate the rounded dry delay
            // at the lowest supported host rate. The next output is ready.
            double pos = (phase-offset)/hz;
            int whole = int(std::floor(pos));
            float frac = float(pos-whole);
            for (int k=0;k<2;++k) {
                auto& c = channels[k];
                float v = c.history[(head+whole+8)&7];
                float next = whole < 0 ? c.history[(head+whole+9)&7] : c.output[used];
                float wet = (v + frac*(next-v)) / 32767.f;
                float dry = c.dry[cursor];
                (k ? b : a)[i] = (1.f-mix)*dry + mix*wet;
                c.dry[cursor] = sample[k];
                c.previous = filtered[k];
            }
            if (++cursor == delay) cursor = 0;
        }
    }
};
} // namespace rackfx
