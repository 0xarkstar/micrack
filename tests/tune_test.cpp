#undef NDEBUG
#include "tune.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <vector>

using rackfx::Tune;
using Samples = std::vector<float>;
using Controls = std::array<float, std::size(Tune::params)>;
static constexpr double tau = 6.283185307179586;
static constexpr Controls hard = {0, 0, 100, 0, -55, 440, 100, 0, 5};

static Samples tone(int rate, double hz) {
    Samples x(rate);
    for (int i = 0; i < rate; ++i) x[i] = 0.3f * std::sin(tau * hz * i / rate);
    return x;
}

static Samples render(int rate, const Samples& x, const Controls& p) {
    Tune tune;
    tune.reset(rate);
    Samples left = x, right = x;
    for (float& v : right) v = -v;
    int sizes[] = {1, 47, 256, 5, 1024, 13};
    int n = static_cast<int>(x.size());
    for (int i = 0, block = 0; i < n; ++block) {
        int frames = std::min(sizes[block % std::size(sizes)], n - i);
        tune.process(&left[i], &right[i], &left[i], &right[i], frames, p.data());
        i += frames;
    }
    // Reset after a full stream. Check deterministic output across arbitrary
    // block boundaries and separate buffers, including both stereo channels.
    tune.reset(rate);
    Samples a(n), b(n), inverted = x;
    for (float& v : inverted) v = -v;
    tune.process(x.data(), inverted.data(), a.data(), b.data(), n, p.data());
    assert(a == left && b == right);
    for (int i = 0; i < n; ++i) {
        assert(std::isfinite(a[i]));
        assert(a[i] == -b[i]);
    }
    return a;
}

static double hz(const Samples& x, int rate, double from = 0.5, double to = 1) {
    double first = 0, last = 0;
    int count = 0;
    for (int i = static_cast<int>(from * rate); i < to * rate; ++i) {
        if (i && x[i] > 0 && x[i - 1] <= 0) {
            last = i - x[i] / (x[i] - x[i - 1]);
            if (!count) first = last;
            ++count;
        }
    }
    assert(count >= 2);
    return (count - 1) * rate / (last - first);
}

static void checkTone(int rate, double in, double target, const Controls& p = hard) {
    auto y = render(rate, tone(rate, in), p);
    double measured = hz(y, rate);
    std::printf("%d Hz: %.2f -> %.3f (target %.3f)\n", rate, in, measured, target);
    assert(std::abs(measured - target) < 0.15);
    double energy = 0;
    for (float v : y) energy += v * v;
    assert(energy / rate > 0.04);
}

static void checkDry(const Samples& x, const Controls& p) {
    Tune tune;
    tune.reset(48000);
    auto y = render(48000, x, p);
    for (int i = 0; i < 48000; ++i)
        assert(y[i] == (i < tune.latency() ? 0 : x[i - tune.latency()]));
}

int main() {
    for (int rate : {44100, 48000, 96000, 192000}) {
        Tune tune;
        tune.reset(rate);
        assert(tune.latency() == std::lround(rate * 0.014));
        checkTone(rate, 450, 440);
        checkTone(rate, 430, 440);
        checkTone(rate, 84, 82.4069);
        checkTone(rate, 780, 783.991);
    }
    checkTone(48000, 308, 293.665, {0, 1, 100, 0, -55, 440, 100, 0, 5});
    checkTone(48000, 308, 311.127, {0, 2, 100, 0, -55, 440, 100, 0, 5});
    checkTone(48000, 308, 311.127, {1, 1, 100, 0, -55, 440, 100, 0, 5});
    checkTone(48000, 450, std::sqrt(440. * 450), {0, 0, 50, 0, -55, 440, 100, 0, 5});
    checkTone(48000, 450, 442, {0, 0, 100, 0, -55, 442, 100, 0, 5});

    // D# is exactly between two permitted notes. Tiny estimation errors
    // must not alternate the destination every time the detector runs.
    double boundary = hz(render(48000, tone(48000, 311.12698),
                                {0, 1, 100, 0, -55, 440, 100, 0, 5}), 48000);
    assert(std::abs(boundary - 293.665) < 0.15 || std::abs(boundary - 329.628) < 0.15);

    // B3 in C major has a third harmonic near F#5, outside the scale.
    // Detecting the louder harmonic instead would send it to F5.
    auto harmonic = tone(48000, 720);
    auto fundamental = tone(48000, 240);
    for (int i = 0; i < 48000; ++i) harmonic[i] += 0.6f * fundamental[i];
    auto corrected = render(48000, harmonic, {0, 1, 100, 0, -55, 440, 100, 0, 5});
    assert(std::abs(hz(corrected, 48000) - 3 * 246.942) < 0.2);

    auto x = tone(48000, 450);
    auto p = hard;
    p[3] = 250;
    auto gradual = render(48000, x, p);
    assert(hz(gradual, 48000, 0.05, 0.10) > 446);
    assert(hz(gradual, 48000, 0.9, 1) < 441);
    p = hard;
    p[7] = 60;
    p[8] = 4;
    auto vibrato = render(48000, x, p);
    double lo = 500, hi = 0;
    for (int i = 0; i < 10; ++i) {
        double f = hz(vibrato, 48000, 0.5 + 0.04 * i, 0.54 + 0.04 * i);
        lo = std::min(lo, f);
        hi = std::max(hi, f);
    }
    assert(lo < 429 && hi > 451);

    checkDry(x, {0, 0, 100, 0, -12, 440, 100, 0, 5});
    checkDry(x, {0, 0, 0, 0, -55, 440, 100, 0, 5});
    checkDry(x, {0, 0, 100, 0, -55, 440, 0, 0, 5});
    Samples transient(48000);
    transient[0] = 1;
    transient[15000] = -0.8f;
    checkDry(transient, hard);
    checkDry(tone(48000, 1100), hard);
    uint32_t seed = 27;
    Samples noise(48000);
    for (float& v : noise) {
        seed = seed * 1664525u + 1013904223u;
        v = (float(seed >> 8) / 8388608.f - 1.f) * 0.1f;
    }
    checkDry(noise, hard);

    // The active input switches from voice to noise to a different note.
    // The other channel stays silent throughout.
    Tune tune;
    tune.reset(48000);
    Samples silent(48000), low = tone(48000, 216);
    std::copy(noise.begin() + 16000, noise.begin() + 32000, x.begin() + 16000);
    std::copy(low.begin() + 32000, low.end(), x.begin() + 32000);
    tune.process(silent.data(), x.data(), silent.data(), x.data(), 48000, hard.data());
    for (float v : silent) assert(v == 0);
    assert(std::abs(hz(x, 48000, 0.15, 0.3) - 440) < 0.15);
    for (int i = 19000; i < 31000; ++i) assert(x[i] == noise[i - tune.latency()]);
    assert(std::abs(hz(x, 48000, 0.8, 1) - 220) < 0.15);
    std::puts("PASS: Tune pitch, scales, tracking, vibrato, gate, latency and stereo reset");
}
