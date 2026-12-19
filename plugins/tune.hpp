#pragma once

#include "params.hpp"
#include <array>

namespace rackfx {

class Tune {
    inline static constexpr const char* roots[] =
        {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    inline static constexpr const char* scales[] = {"Chrom.", "Major", "Minor"};

    // At 192 kHz both pitch taps and the full analysis window fit in 8192 samples.
    using Channel = std::array<float, 8192>;
    Channel left{}, right{};
    static constexpr int mask = 8191;
    int head = 0, delay = 0, hop = 0, countdown = 0;
    double rate = 0;
    double period = 0, offset = 0, shift = 0, target = 0, phase = 0, wet = 0;
    int destination = 0;
    bool voiced = false;

    // Compare a recent 14 ms waveform with older copies. Use the louder
    // channel to keep the detector working even for opposite polarities.
    double detect(double gate) const noexcept {
        int stride = static_cast<int>(std::ceil(rate / 12000));
        double hz = rate / stride;
        int window = static_cast<int>(std::round(hz * 0.014));
        int last = static_cast<int>(std::ceil(hz / 80)) + 1;
        // At most 12 kHz after decimation, so window <= 168 and last <= 151.
        double x[320], y[320], score[152];
        double l2 = 0, r2 = 0;
        for (int i = 0; i < window + last; ++i) {
            double l = 0, r = 0;
            for (int j = 0; j < stride; ++j) {
                int pos = (head - i * stride - j) & mask;
                l += left[pos];
                r += right[pos];
            }
            x[i] = l / stride;
            y[i] = r / stride;
            if (i < window) {
                l2 += x[i] * x[i];
                r2 += y[i] * y[i];
            }
        }

        const double* s = l2 >= r2 ? x : y;
        double sum = 0;
        for (int i = 0; i < window; ++i) sum += s[i];
        double energy = std::max(l2, r2) - sum * sum / window;
        if (energy < window * gate) return 0;

        // Mean-free correlation, penalizing large energy differences at
        // attacks and releases. A local peak near the best match beats
        // its multiples, which would otherwise produce octave errors.
        double best = 0;
        score[0] = 1;
        for (int lag = 1; lag <= last; ++lag) {
            double dot = 0, sumB = 0, energyB = 0;
            for (int i = 0; i < window; ++i) {
                double b = s[i + lag];
                dot += s[i] * b;
                sumB += b;
                energyB += b * b;
            }
            score[lag] = 2 * (dot - sum * sumB / window) /
                         (energy + energyB - sumB * sumB / window);
            if (lag >= 3 && score[lag - 1] > score[lag] && score[lag - 1] >= score[lag - 2])
                best = std::max(best, score[lag - 1]);
        }
        if (best < 0.85) return 0;
        for (int lag = 2; lag < last; ++lag) {
            double a = score[lag - 1], b = score[lag], c = score[lag + 1];
            if (b < best - 0.04 || b < a || b <= c) continue;
            double refined = lag + 0.5 * (a - c) / (a + c - 2 * b);
            double f = hz / refined;
            return f >= 79.5 && f <= 801 ? refined * stride : 0;
        }
        return 0;
    }

    int nearest(double note, int root, int scale) const noexcept {
        // Allowed semitones above the tonic, starting at C for root 0.
        constexpr int allowed[] = {0xfff, 0xab5, 0x5ad};
        int n = static_cast<int>(std::round(note));
        auto inScale = [&](int key) { return allowed[scale] & (1 << ((key + 12 - root) % 12)); };
        if (!inScale(n)) n += note < n ? -1 : 1;
        // Hold the chosen note until we are four cents past the midpoint.
        if (wet && inScale(destination) && std::abs(note - destination) < std::abs(note - n) + 0.08)
            return destination;
        return n;
    }

    float read(const Channel& ch, double lag) const noexcept {
        int i = static_cast<int>(lag);
        float frac = static_cast<float>(lag - i);
        float a = ch[(head - i) & mask], b = ch[(head - i - 1) & mask];
        return a + frac * (b - a);
    }

    float sample(const Channel& ch, float mix) const noexcept {
        float dry = ch[(head - delay) & mask];
        if (!wet || !mix) return dry;
        // Taps travel together, separated by one input cycle. Crossfade
        // through the wrap so the tap that jumps always has zero weight.
        float t = static_cast<float>(offset / period);
        float blend = t * t * (3 - 2 * t);
        float a = read(ch, delay + offset);
        float b = read(ch, delay + offset - period);
        return dry + static_cast<float>(wet) * mix * ((a + blend * (b - a)) - dry);
    }

public:
    inline static constexpr Param params[] = {
        {"Root", "", 0, 11, 0, 1, roots},
        {"Scale", "", 0, 2, 0, 1, scales},
        {"Amount", "%", 0, 100, 100},
        {"Speed", "ms", 0, 250, 35},
        {"Gate", "dB", -90, -12, -55},
        {"Ref", "Hz", 415, 466, 440},
        {"Mix", "%", 0, 100, 100},
        {"Vibrato", "ct", 0, 100, 0},
        {"VibRate", "Hz", 1, 10, 5}
    };

    void reset(double sampleRate) noexcept {
        rate = std::clamp(sampleRate, 8000., 192000.);
        delay = static_cast<int>(std::round(rate * 0.014));
        hop = static_cast<int>(std::round(rate * 0.004));
        countdown = 2 * delay;
        left.fill(0);
        right.fill(0);
        head = 0;
        period = offset = shift = target = phase = wet = 0;
        destination = 0;
        voiced = false;
    }

    int latency() const noexcept { return delay; }

    void process(const float* inL, const float* inR, float* outL, float* outR,
                 int frames, const float* p) noexcept {
        double follow = p[3] > 0 ? 1 - std::exp(-1000 / (p[3] * rate)) : 1;
        double gate = std::pow(10., p[4] / 10.);
        double fade = 1 / (0.003 * rate);
        for (int i = 0; i < frames; ++i) {
            left[head] = inL[i];
            right[head] = inR[i];
            if (--countdown == 0) {
                countdown = hop;
                double found = detect(gate);
                // Release to dry before retuning the taps on large jumps.
                voiced = found && (p[2] || p[7]) && (!wet || std::abs(found - period) < period * 0.15);
                if (voiced) {
                    period = found;
                    double note = 69 + 12 * std::log2(rate / (period * p[5]));
                    destination = nearest(note, static_cast<int>(p[0]), static_cast<int>(p[1]));
                    target = (destination - note) * p[2] / 100.;
                }
            }
            wet = std::clamp(wet + (voiced ? fade : -fade), 0., 1.);
            if (wet) {
                shift += follow * (target - shift);
                double vib = p[7] ? p[7] * std::sin(6.283185307179586 * phase) / 100 : 0;
                offset += 1 - std::exp2((shift + vib) / 12);
                if (offset < 0) offset += period;
                if (offset >= period) offset -= period;
            } else {
                shift = offset = 0;
            }
            phase += p[8] / rate;
            if (phase >= 1) phase -= 1;
            outL[i] = sample(left, p[6] / 100);
            outR[i] = sample(right, p[6] / 100);
            head = (head + 1) & mask;
        }
    }
};

} // namespace rackfx
