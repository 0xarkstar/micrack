#pragma once

#include "params.hpp"

namespace rackfx {
namespace space {
constexpr int maxRate = 192000;

inline float slew(float current, float target, float step) noexcept {
    if (current < target - step) return current + step;
    if (current > target + step) return current - step;
    return target;
}

inline float quiet(float sample) noexcept {
    return std::abs(sample) < 1e-20f ? 0 : sample;
}

// Crossfade fixed taps rather than moving the read head and bending pitch.
// Finish an active fade before switching to the latest requested delay.
template<int maxMs>
struct StereoDelay {
    static constexpr int length = maxRate * maxMs / 1000 + 1;
    float l[length], r[length];
    int pos, from, to, remaining, duration, filled;
    double rate;
    float step;

    void reset(double sampleRate) noexcept {
        rate = std::clamp(sampleRate, 8000., double(maxRate));
        duration = int(rate * .015);
        step = 1.f / duration;
        // Reset in constant time. Never read taps from before this reset.
        pos = from = to = remaining = filled = 0;
    }

    int samples(float ms) const noexcept {
        return int(std::lround(ms * rate / 1000.));
    }

    int index(int delay) const noexcept {
        return pos >= delay ? pos - delay : pos + length - delay;
    }

    void read(int delay, float& left, float& right) noexcept {
        if (to == 0) to = delay;
        if (!remaining && delay != to) {
            from = to;
            to = delay;
            remaining = duration;
        }
        int i = index(to);
        left = to <= filled ? l[i] : 0.f;
        right = to <= filled ? r[i] : 0.f;
        if (remaining) {
            float blend = remaining-- * step;
            int old = index(from);
            left += blend * ((from <= filled ? l[old] : 0.f) - left);
            right += blend * ((from <= filled ? r[old] : 0.f) - right);
        }
    }

    void write(float left, float right) noexcept {
        l[pos] = quiet(left);
        r[pos] = quiet(right);
        if (filled < length) ++filled;
        if (++pos == length) pos = 0;
    }
};
} // namespace space

class Echo {
    inline static constexpr const char* modes[] = {"Off", "On"};
    space::StereoDelay<1500> delay;
    float feedback, mix, ping;

public:
    inline static constexpr Param params[] = {
        {"Time", "ms", 10, 1500, 280, 1},
        {"Feedbck", "%", 0, 90, 32},
        {"Mix", "%", 0, 100, 20},
        {"Ping", "", 0, 1, 0, 1, modes}
    };

    int latency() const noexcept { return 0; }

    void reset(double sampleRate) noexcept {
        delay.reset(sampleRate);
        feedback = mix = ping = 0;
    }

    void process(const float* left, const float* right, float* outL, float* outR,
                 int frames, const float* p) noexcept {
        int samples = delay.samples(p[0]);
        for (int i = 0; i < frames; ++i) {
            float step = delay.to ? delay.step : 1.f;
            feedback = space::slew(feedback, p[1] * .01f, step);
            mix = space::slew(mix, p[2] * .01f, step);
            ping = space::slew(ping, p[3], step);
            float l = left[i], r = right[i], a, b;
            delay.read(samples, a, b);
            // In ping-pong mode launch the mid signal on the left, then
            // swap the returns. Each feedback row sums to at most 0.9.
            float sendL = l + .5f * ping * (r - l);
            delay.write(sendL + feedback * ((1 - ping) * a + ping * b),
                        (1 - ping) * r + feedback * ((1 - ping) * b + ping * a));
            outL[i] = (1 - mix) * l + mix * a;
            outR[i] = (1 - mix) * r + mix * b;
        }
    }
};

class Space {
    template<int maxMs>
    struct Line {
        float data[space::maxRate * maxMs / 1000];
        int pos, length;

        void reset(int samples) noexcept {
            length = samples;
            pos = 0;
            std::fill_n(data, length, 0.f);
        }

        void write(float sample) noexcept {
            data[pos] = space::quiet(sample);
            if (++pos == length) pos = 0;
        }

        float allpass(float x) noexcept {
            float y = data[pos] - .59f * x;
            write(x + .59f * y);
            return y;
        }
    };

    space::StereoDelay<32> predelay;
    Line<16> diffuse[2][4];
    Line<50> tank[8];
    float low[8], gain[8], earlyL, earlyR, pole, mix, size;

public:
    inline static constexpr Param params[] = {
        {"Size", "%", 0, 100, 42},
        {"Mix", "%", 0, 100, 18}
    };

    int latency() const noexcept { return 0; }

    void reset(double sampleRate) noexcept {
        predelay.reset(sampleRate);
        constexpr float stages[2][4] = {{2.97f, 5.47f, 8.71f, 13.29f}, {3.59f, 6.19f, 9.73f, 14.87f}};
        constexpr float lengths[] = {19.31f, 22.97f, 26.17f, 29.53f, 33.89f, 38.47f, 42.13f, 47.71f};
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 4; ++k) diffuse[c][k].reset(predelay.samples(stages[c][k]));
        for (int k = 0; k < 8; ++k) {
            tank[k].reset(predelay.samples(lengths[k]));
            low[k] = gain[k] = 0;
        }
        earlyL = earlyR = pole = mix = size = 0;
    }

    void process(const float* left, const float* right, float* outL, float* outR,
                 int frames, const float* p) noexcept {
        float room = p[0] * .01f;
        int samples = predelay.samples(3 + 28 * room);
        double rt60 = .35 + 4.65 * room * room;
        float targetPole = float(std::exp(-6.2831853 * (12000 - 10200 * room) / predelay.rate));
        // Each path loses 60 dB in rt60 seconds at DC. The feedback
        // delays stay fixed so a room change can't disrupt the tail.
        float targetGain[8];
        for (int k = 0; k < 8; ++k)
            targetGain[k] = float(std::exp(-6.90775528 * tank[k].length / (rt60 * predelay.rate)));

        for (int i = 0; i < frames; ++i) {
            float step = predelay.to ? predelay.step : 1.f;
            mix = space::slew(mix, p[1] * .01f, step);
            size = space::slew(size, room, step);
            pole = space::slew(pole, targetPole, step);
            float l = left[i], r = right[i], a, b;
            predelay.read(samples, a, b);
            predelay.write(l, r);
            for (int k = 0; k < 4; ++k) {
                a = diffuse[0][k].allpass(a);
                b = diffuse[1][k].allpass(b);
            }

            float v[8];
            for (int k = 0; k < 8; ++k) {
                float x = tank[k].data[tank[k].pos];
                low[k] = space::quiet(x + pole * (low[k] - x));
                gain[k] = space::slew(gain[k], targetGain[k], step);
                v[k] = low[k] * gain[k];
            }
            float lateL = v[0] + v[1] - v[2] + v[3] + v[4] - v[5] - v[6] - v[7];
            float lateR = v[0] - v[1] + v[2] + v[3] - v[4] - v[5] + v[6] - v[7];

            // Orthonormal Hadamard feedback redistributes the energy
            // among all eight lines without amplifying it.
            for (int stride = 1; stride < 8; stride *= 2) {
                for (int base = 0; base < 8; base += 2 * stride) {
                    for (int j = base; j < base + stride; ++j) {
                        float x = v[j], y = v[j + stride];
                        v[j] = x + y;
                        v[j + stride] = x - y;
                    }
                }
            }
            constexpr float norm = .35355339f;
            float input[] = {a, -b, a, b, -a, b, -a, -b};
            for (int k = 0; k < 8; ++k) tank[k].write(norm * v[k] + .5f * input[k]);
            float level = norm * (.95f - .45f * size);
            earlyL = space::quiet(a + pole * (earlyL - a));
            earlyR = space::quiet(b + pole * (earlyR - b));
            outL[i] = (1 - mix) * l + mix * (.34f * earlyL + level * lateL);
            outR[i] = (1 - mix) * r + mix * (.34f * earlyR + level * lateR);
        }
    }
};
} // namespace rackfx
