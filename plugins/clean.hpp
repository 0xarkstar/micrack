#pragma once

#include "params.hpp"
#include <complex>

namespace rackfx {

class Clean {
public:
    inline static constexpr Param params[] = {
        {"Reduce", "%", 0, 100, 80, 1},
        {"Sense", "%", 0, 100, 50, 1},
        {"Hold", "ms", 0, 500, 150, 1}
    };

    void reset(double sampleRate) noexcept {
        n = sampleRate > 60000 ? 1024 : 512;
        half = n / 2;
        hopsPerMs = float(sampleRate / (half * 1000));
        voiceEnd = std::clamp(int(3800 * n / sampleRate), 2, half - 1);
        hissEnd = std::clamp(int(8500 * n / sampleRate), voiceEnd + 1, half);
        pos = hold = 0;
        gate = 1;
        attackRef = 1;
        bass = fundamental = 0;
        std::fill_n(input, n, Complex{});
        std::fill_n(output, n, Complex{});
        std::fill_n(bins, half + 1, Bin{});
        if (tablesFor == n) return;
        tablesFor = n;
        constexpr double pi = 3.141592653589793;
        for (int i = 0; i < n; ++i) {
            window[i] = float(std::sin(pi * (i + .5) / n));
            if (i < half) roots[i] = std::polar(1.f, float(-2 * pi * i / n));
        }
    }

    int latency() const noexcept { return n; }

    void process(const float* left, const float* right, float* outL, float* outR,
                 int frames, const float* p) noexcept {
        for (int i = 0; i < frames; ++i) {
            input[pos + half] = {left[i], right[i]};
            outL[i] = output[pos].real();
            outR[i] = output[pos].imag();
            if (++pos == half) {
                frame(p);
                pos = 0;
            }
        }
    }

private:
    using Complex = std::complex<float>;
    static constexpr int size = 1024;
    struct Bin {
        float noise = 0, level = 0, gain = 1;
    };
    int n = 512, half = 256, voiceEnd = 0, hissEnd = 0, pos = 0, hold = 0, tablesFor = 0;
    float hopsPerMs = 0, gate = 1, bass = 0, fundamental = 0, attackRef = 1;
    Complex input[size], output[size], spectrum[size], roots[size / 2];
    float window[size], power[size / 2 + 1];
    Bin bins[size / 2 + 1];

    // In-place radix-2 FFT. The inverse uses conjugation around the same transform.
    void fft() noexcept {
        for (int i = 1, j = 0; i < n; ++i) {
            int bit = half;
            while (j & bit) {
                j ^= bit;
                bit >>= 1;
            }
            j |= bit;
            if (i < j) std::swap(spectrum[i], spectrum[j]);
        }
        for (int span = 2; span <= n; span *= 2) {
            for (int base = 0; base < n; base += span) {
                for (int j = 0; j < span / 2; ++j) {
                    Complex& a = spectrum[base + j];
                    Complex& b = spectrum[base + j + span / 2];
                    const Complex t = b * roots[j * (n / span)];
                    b = a - t;
                    a += t;
                }
            }
        }
    }

    void frame(const float* p) noexcept {
        // The two real channels occupy one complex transform. The pair of
        // mirrored bins measures total energy even for opposite polarities.
        for (int i = 0; i < n; ++i) spectrum[i] = input[i] * window[i];
        fft();
        float hiss = 0, mid = 0;
        for (int k = 0; k <= half; ++k) {
            power[k] = (std::norm(spectrum[k]) + std::norm(spectrum[(n - k) % n])) / (2 * n);
            if (k > voiceEnd && k <= hissEnd) hiss += power[k];
            if (k > voiceEnd / 2 && k <= voiceEnd) mid += power[k];
        }
        hiss /= hissEnd - voiceEnd;
        mid /= voiceEnd - voiceEnd / 2;

        // Compare smoothed energy in the near-DC bin with the first three
        // pitched bins. Fan rumble and mains hum can dominate near DC.
        bass += .04f * (power[0] - bass);
        fundamental += .04f * (power[1] + power[2] + power[3] - fundamental);
        const bool rumble = bass > .5f * fundamental;

        // Bootstrap from the upper band so an initial voiced vowel doesn't
        // become the noise reference. Track persistent energy, updating
        // slowly under peaks and quickly when the background gets quieter.
        float speech = 0, background = 0, highBackground = 0;
        float upper = 0, upperBackground = 0;
        for (int k = 0; k <= half; ++k) {
            Bin& b = bins[k];
            if (b.noise < 1e-14f) b.noise = hiss;
            b.level += .32f * (power[k] - b.level);
            const float delta = b.level - b.noise;
            // A sustained broadband rise can advance the estimate faster
            // than a narrow peak, which could be a held vowel.
            float ref = k <= voiceEnd ? std::max(hiss, mid) : hiss;
            if (rumble && k <= voiceEnd / 2) {
                // Let the lowest bins follow the rumble. Above them, a
                // one-pole (1/f² power) envelope limits learning pitched peaks.
                const float ceiling = mid * (.5f * voiceEnd * voiceEnd) / std::max(1, k * k);
                ref = std::max(ref, k <= 1 ? bass : std::min(bass, ceiling));
            }
            const float rise = .00025f * b.noise + .05f * std::max(ref - b.noise, 0.f);
            b.noise += delta < 0 ? .08f * delta : std::min(.05f * delta, rise);
            if (k > 0 && k <= voiceEnd) {
                speech += rumble ? b.level : power[k];
                background += b.noise;
                if (k > 2) {
                    upper += b.level;
                    upperBackground += b.noise;
                }
            } else if (k > voiceEnd && k <= hissEnd) highBackground += b.noise;
        }

        // Weight each low harmonic equally so the fan-dominated bins
        // cannot hide a simultaneous rise across the rest of the spectrum.
        const bool bassHeavy = background > 1.5f * upperBackground;
        float attack = 0;
        for (int k = 2; k <= voiceEnd / 2; ++k) {
            const float level = .25f * power[k] + .75f * bins[k].level;
            attack += std::min(5.f, level / (bins[k].noise + 1e-12f));
        }
        attack /= voiceEnd / 2 - 1;
        attackRef += .04f * (std::max(1.f, attack) - attackRef);
        const float threshold = std::pow(10.f, .91f - .0061f * p[1]);
        const float minimum = std::pow(10.f, -.015f * p[0]);
        // Test the upper harmonics separately so a loud fan cannot mask
        // them. Include a little leakage from the low bins in that test.
        if (speech > threshold * (background + 1e-12f) ||
            upper > threshold * .8f * (upperBackground + .01f * background + 1e-12f) ||
            hiss * (hissEnd - voiceEnd) > threshold * (highBackground + 1e-12f))
            hold = int(std::ceil(p[2] * hopsPerMs)) + 1;
        if (hold > 0) {
            --hold;
            gate = 1;
        } else {
            gate += .12f * (minimum - gate);
            // A leading edge can open the gate before the sustained voice
            // test triggers. Only confirmed speech starts the hold period.
            if (bassHeavy) {
                const float onset = (attack / attackRef - 1.38f) * 20.f / threshold;
                gate = std::max(gate, std::min(1.f, onset));
            }
        }

        // Reduce subtraction across low harmonics when a note emerges
        // over a learned bass-heavy background.
        for (int k = 0; k <= half; ++k) {
            Bin& b = bins[k];
            const float nearby = power[std::max(0, k - 1)] + power[std::min(half, k + 1)];
            const float level = .5f * b.level + .35f * power[k] + .075f * nearby;
            const float depth = bassHeavy && k >= 1 ? .023f - .015f * gate : .023f;
            const float target = std::max(minimum, 1 - depth * p[0] * b.noise / (level + 1e-15f));
            b.gain += (target > b.gain ? .85f : .25f) * (target - b.gain);
            const float scale = p[0] == 0 ? 1 : b.gain * gate;
            spectrum[k] = std::conj(spectrum[k]) * scale;
            if (k > 0 && k < half) spectrum[n - k] = std::conj(spectrum[n - k]) * scale;
        }
        fft();

        // Sine windows a half-frame apart have complementary squared weights.
        for (int i = 0; i < half; ++i) {
            input[i] = input[i + half];
            output[i] = output[i + half] + std::conj(spectrum[i]) * (window[i] / n);
            output[i + half] = std::conj(spectrum[i + half]) * (window[i + half] / n);
        }
    }
};

} // namespace rackfx
