#undef NDEBUG
#include "rack.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace mic;

struct Output {
    std::vector<Stereo> samples;
    void push(Stereo s) { samples.push_back(s); }
};

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    assert(argc == 5);
    using Error = Plugin::Error;
    assert(Plugin().load(argv[2]) == Error::entry);
    Rack rack;
    auto add = [&]() -> Plugin& {
        auto p = std::make_unique<Plugin>();
        assert(p->load(argv[1]) == Error::ok);
        rack.plugins.push_back(std::move(p));
        return *rack.plugins.back();
    };
    auto& first = add();
    assert(!first.hasEditor() && first.count() == 1);
    char hz[64]{};
    first.call(vst::paramDisplay, 0, 0, hz);
    assert(std::strcmp(hz, "80") == 0);

    auto response = [&](int frequency) {
        rack.activate(true);
        std::vector<float> signal(rate);
        for (int i = 0; i < rate; ++i)
            signal[i] = 0.5f * std::sin(6.283185307 * frequency * i / rate);
        Output out;
        rack.process(signal.data(), 1, rate, out);
        assert(out.samples.size() == rate);
        double inEnergy = 0, outEnergy = 0;
        for (int i = rate / 2; i < rate; ++i) {
            auto s = out.samples[i];
            assert(s.left == s.right);
            outEnergy += s.left * s.left;
            inEnergy += signal[i] * signal[i];
        }
        rack.activate(false);
        return 10 * std::log10(outEnergy / inEnergy);
    };
    double low = response(20), high = response(1000);
    assert(low < -11 && low > -14);
    assert(high > -0.15 && high < 0);
    std::printf("80 Hz high-pass: 20 Hz %.2f dB, 1 kHz %.2f dB\n", low, high);
    first.set(0, 1);
    assert(first.get(0) == 1 && response(20) < low - 8);
    first.set(0, 0.25f);
    auto& second = add();
    assert(std::abs(response(20) - 2 * low) < 0.01);
    first.bypass = true;
    assert(std::abs(response(20) - low) < 0.01);
    second.bypass = true;
    assert(std::abs(response(20)) < 0.00001);

    first.bypass = second.bypass = false;
    rack.dry = true;
    rack.activate(true);
    float raw[] = {0.75f, -0.25f, -0.4f, 0.1f};
    Output out;
    rack.process(raw, 2, 2, out);
    assert(out.samples[0].left == raw[0] && out.samples[0].right == raw[1]);
    assert(out.samples[1].left == raw[2] && out.samples[1].right == raw[3]);
    rack.gain = 2;
    rack.process(raw, 2, 2, out);
    assert(out.samples[2].left == 1 && out.samples[2].right == -0.5f);
    assert(rack.inputPeak == 0.75f && rack.outputPeak == 1.5f);
    float bad[] = {std::numeric_limits<float>::quiet_NaN(), INFINITY};
    rack.process(bad, 2, 1, out);
    assert(out.samples.back().left == 0 && out.samples.back().right == 0);
    rack.dry = false;
    rack.process(nullptr, 1, 511, out);
    assert(out.samples.back().left == 0 && out.samples.back().right == 0);
    rack.activate(false);
    rack.plugins.pop_back();
    rack.gain = 1;
    for (bool all : {false, true}) {
        rack.activate(true);
        std::vector<float> dc(4800, 0.5f);
        rack.process(dc.data(), 1, 4800, out);
        first.bypass = !all;
        rack.dry = all;
        rack.process(nullptr, 1, rate, out);
        assert(out.samples.back().left == 0);
        first.bypass = false;
        rack.dry = false;
        rack.process(nullptr, 1, 1, out);
        assert(std::abs(out.samples.back().left) < 0.00001f);
        rack.activate(false);
    }
    assert(Plugin().load(argv[3]) == Error::format);
    rack.plugins.clear();
    auto aux = std::make_unique<Plugin>();
    assert(aux->load(argv[4]) == Error::ok);
    rack.plugins.push_back(std::move(aux));
    rack.activate(true);
    rack.process(raw, 2, 2, out);
    assert(out.samples.back().left == -0.5f && out.samples.back().right == -0.5f);
    rack.activate(false);
    std::puts("PASS: dynamic VST load, invalid formats, cutoff, chain, bypass transitions, stereo, gain, silence");
}
