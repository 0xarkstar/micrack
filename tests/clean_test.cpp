#undef NDEBUG
#include "clean.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>

using rackfx::Clean;
using Samples = std::vector<float>;

static double energy(const Samples& x, int begin, int end) {
    double sum = 0;
    for (int i = begin; i < end; ++i) sum += x[i] * x[i];
    return sum;
}

static float voicedSample(double t, int rate, double& phase, float& harmonic) {
    float voice = 0;
    phase += (170 + 17 * std::sin(16 * t)) * 6.283185307 / rate;
    // Vary pitch and level, with weak upper harmonics.
    for (int k = 1; k <= 9; ++k) {
        float partial = float((.07 + .03 * std::sin(23 * t)) * std::sin(k * phase) / k);
        voice += partial;
        if (k == 4) harmonic = partial;
    }
    return voice;
}

// Use an independent noise stream on each run. Measure the first 40 ms of
// speech after one second of low-frequency fan noise.
static void fanAttack(int rate) {
    Clean fx;
    const int stop = rate + rate / 25;
    float p[] = {80, 50, 150};
    double minGain = 2, average = 0;
    constexpr int runs = 8;
    for (int run = 0; run < runs; ++run) {
        fx.reset(rate);
        const int n = stop + fx.latency() * 2;
        Samples voice(n), input(n), left(n), right(n);
        uint32_t seed = 73 + run * 1297;
        double phase = 0;
        float fan = 0;
        for (int i = 0; i < n; ++i) {
            seed = 1664525u * seed + 1013904223u;
            float white = (float(seed >> 8) / 8388608.f - 1.f) * .05f;
            fan = .199f * white + .98f * fan;
            float harmonic = 0;
            if (i >= rate) voice[i] = voicedSample(double(i) / rate, rate, phase, harmonic);
            input[i] = fan + voice[i];
        }
        fx.process(input.data(), input.data(), left.data(), right.data(), n, p);
        double gain = 0;
        for (int i = rate; i < stop; ++i) gain += voice[i] * left[i + fx.latency()];
        gain /= energy(voice, rate, stop);
        minGain = std::min(gain, minGain);
        average += gain / runs;
        if (run == 0) std::printf("Clean %d Hz fan onset first %.3f, ", rate, gain);
    }
    std::printf("min %.3f, average %.3f\n", minGain, average);
    assert(minGain > .35 && average > .60);
}

static void check(int rate, bool immediate, bool colored = false) {
    Clean fx;
    fx.reset(rate);
    const int delay = fx.latency();
    assert(delay > 0 && delay <= rate * 0.012);
    const int start = immediate ? 0 : rate;
    const int stop = start + rate * 2;
    const int n = stop + rate + delay;
    Samples input(n), voice(n), harmonic(n), noise(n), left(n), right(n);
    uint32_t seed = 73;
    double phase = 0;
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / rate;
        seed = 1664525u * seed + 1013904223u;
        noise[i] = (float(seed >> 8) / 8388608.f - 1.f) * .05f;
        // A one-pole low pass with unit white-noise power gain.
        if (colored) noise[i] = .6f * noise[i] + (i ? .8f * noise[i - 1] : 0.f);
        if (i >= start && i < stop) {
            voice[i] = voicedSample(t, rate, phase, harmonic[i]);
        }
        input[i] = voice[i] + noise[i];
    }
    float p[] = {Clean::params[0].initial, Clean::params[1].initial, Clean::params[2].initial};
    fx.process(input.data(), input.data(), left.data(), right.data(), n, p);
    for (int i = 0; i < n; ++i) assert(std::abs(left[i] - right[i]) < 1e-6);
    fx.reset(rate);
    Samples a = input, b = input;
    for (int i = 0; i < n;) {
        int count = std::min(n - i, 1 + (i * 17) % 879);
        fx.process(&a[i], &b[i], &a[i], &b[i], count, p);
        i += count;
    }
    assert(a == left && b == right);
    double projection = 0, fourth = 0, error = 0, attack = 0;
    const int first = start + rate / 25;
    for (int i = start; i < stop; ++i) {
        double x = left[i + delay];
        double diff = voice[i] - x;
        projection += voice[i] * x;
        fourth += harmonic[i] * x;
        if (i < first) attack += voice[i] * x;
        error += diff * diff;
    }
    const auto power = energy(voice, start, stop);
    const double before = 10 * std::log10(power / energy(noise, start, stop));
    const double after = 10 * std::log10(power / error);
    const int silence = stop + rate / 2;
    const double reduction = 10 * std::log10(energy(noise, silence, stop + rate) /
                                              energy(left, silence + delay, n));
    const double onset = attack / energy(voice, start, first);
    fourth /= energy(harmonic, start, stop);
    std::printf("Clean %d Hz, %s, lead %d ms: SNR %.2f -> %.2f dB, noise -%.2f dB, "
                "voice %.3f, onset %.3f, fourth %.3f\n", rate, colored ? "lowpass" : "white",
                start ? 1000 : 0, before, after, reduction, projection / power, onset, fourth);
    assert(after > before + (colored ? 3 : 7));
    assert(reduction > 20);
    assert(projection / power > .90 && onset > (colored ? .7 : .8));
    assert(fourth > .6);

    // A muted channel must stay muted even with the stereo FFT packing.
    fx.reset(rate);
    std::fill(right.begin(), right.end(), 0.f);
    fx.process(input.data(), right.data(), left.data(), right.data(), n, p);
    assert(energy(right, 0, n) < 1e-9);
    assert(energy(left, start + delay, stop + delay) > .6 * power);
    // Both overlapping windows must drain before the host may stop rendering.
    Samples zeros(3 * delay);
    fx.process(zeros.data(), zeros.data(), left.data(), right.data(), 3 * delay, p);
    assert(energy(left, 2 * delay, 3 * delay) == 0);
    fx.reset(rate);
    p[0] = 0;
    fx.process(input.data(), noise.data(), left.data(), right.data(), n, p);
    for (int i = 0; i < n; ++i) {
        assert(std::abs(left[i] - (i < delay ? 0 : input[i - delay])) < 1e-6);
        assert(std::abs(right[i] - (i < delay ? 0 : noise[i - delay])) < 1e-6);
    }
}

// Compare the same noise gap after different hold times and check that
// an abrupt rise in broadband fan noise does not keep the gate open.
static void controls() {
    constexpr int rate = 48000;
    Clean fx;
    Samples input(rate * 3), out(input.size());
    uint32_t seed = 768;
    for (int i = 0; i < int(input.size()); ++i) {
        seed = 1664525u * seed + 1013904223u;
        float level = i < rate * 2 ? .005f : .05f;
        input[i] = level * (float(seed >> 8) / 8388608.f - 1.f);
        if (i >= rate / 2 && i < rate)
            input[i] += .03f * std::sin(.04f * i);
        if (i >= rate * 3 / 2 && i < rate * 7 / 4)
            input[i] += .0017f * std::sin(.05f * i);
    }
    auto run = [&](float sense, float hold, int begin, int end) {
        fx.reset(rate);
        float p[] = {80, sense, hold};
        Samples right(input);
        fx.process(input.data(), right.data(), out.data(), right.data(), int(input.size()), p);
        return energy(out, begin + fx.latency(), end + fx.latency());
    };
    const int gap = rate * 5 / 4;
    assert(run(50, 500, gap, gap + 4800) > 10 * run(50, 0, gap, gap + 4800));
    const int quiet = rate * 8 / 5;
    assert(run(100, 0, quiet, quiet + 4800) > 10 * run(0, 0, quiet, quiet + 4800));
    const int loud = rate * 11 / 4;
    assert(energy(input, loud, loud + 4800) > 100 * run(50, 150, loud, loud + 4800));
}

static void steadyNoise(int rate) {
    Clean fx;
    int n = 4 * rate;
    Samples fan(n), hum(n), tone(n), white(n);
    float low = 0;
    uint32_t seed = 73;
    for (int i = 0; i < n; ++i) {
        seed = 1664525u * seed + 1013904223u;
        white[i] = (float(seed >> 8) / 8388608.f - 1.f) * .05f;
        low += .02f * (white[i] - low);
        fan[i] = 9.95f * low;
        const double phase = 6.283185307 * i / rate;
        hum[i] = .04f * std::sin(60 * phase) + .01f * white[i];
        tone[i] = .04f * std::sin(220 * phase) + .02f * std::sin(440 * phase);
    }
    auto reduction = [&](const Samples& input) {
        fx.reset(rate);
        float p[] = {80, 50, 150};
        Samples left(n), right(n);
        fx.process(input.data(), input.data(), left.data(), right.data(), n, p);
        return 10 * std::log10(energy(input, n-rate, n) / energy(left, n-rate, n));
    };
    const double hiss = reduction(white), wind = reduction(fan);
    const double buzz = reduction(hum), note = reduction(tone);
    std::printf("Clean %d Hz: white %.2f, fan %.2f, hum %.2f, note %.2f dB attenuation\n",
                rate, hiss, wind, buzz, note);
    assert(hiss > 20 && wind > 15 && buzz > 15 && std::abs(note) < 1);

    // A sustained musical note over a learned low-frequency background.
    Samples mixture = fan, left(n), right(n);
    for (int i = 2 * rate; i < n; ++i) mixture[i] += tone[i];
    fx.reset(rate);
    float p[] = {80, 50, 150};
    fx.process(mixture.data(), mixture.data(), left.data(), right.data(), n, p);
    double projection = 0;
    for (int i = 3 * rate; i < n - fx.latency(); ++i)
        projection += tone[i] * left[i + fx.latency()];
    projection /= energy(tone, 3 * rate, n - fx.latency());
    std::printf("Clean %d Hz: note with fan %.3f\n", rate, projection);
    assert(projection > .7);
}

int main() {

    controls();
    for (int rate : {44100, 48000, 96000}) {
        steadyNoise(rate);
        fanAttack(rate);
        check(rate, false);
        check(rate, true);
        check(rate, false, true);
        check(rate, true, true);
    }
}
