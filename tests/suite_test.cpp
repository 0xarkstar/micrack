#undef NDEBUG
#include "voice_chain.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <set>

namespace fs = std::filesystem;
using namespace mic;
static constexpr const char* names[] = {"Limit", "Clean", "Gate", "Tune", "Echo", "Space", "RNNoise"};
static constexpr int counts[] = {3, 3, 6, 9, 4, 2, 3};
static constexpr unsigned delays[] = {0, 512, 0, 672, 0, 0, 1440};

fs::path dir;
fs::path resolve(const char* name, bool modern) {
#ifdef _WIN32
    return dir / (std::string("MicRack-") + name + (modern ? ".vst3" : ".dll"));
#else
    return dir / (std::string("native-") + name + (modern ? ".vst3" : ".dylib"));
#endif
}

void modernState(int index) {
    using namespace vst3;
    Module m;
    assert(m.open(resolve(names[index], true)) == Error::ok);
    ClassInfo info{};
    assert(m.factory->getClassInfo(0, &info) == ok);
    static std::set<std::string> ids;
    assert(ids.emplace(info.cid.data, 16).second);
    auto* fx = m.create<Component>(info.cid);
    Host host;
    assert(fx && fx->initialize(&host) == ok);
    auto* dsp = query<Processor>(fx);
    ID cid;
    assert(fx->getControllerClassId(cid.data) == ok);
    auto* controls = m.create<Controller>(cid);
    assert(controls && controls->initialize(&host) == ok);
    Arrangement io = mono;
    Setup setup{realtime, sample32, 1024, 48000};
    assert(dsp && dsp->setBusArrangements(&io, 1, &io, 1) == ok && dsp->setupProcessing(setup) == ok);
    assert(dsp->getLatencySamples() == delays[index] && dsp->getTailSamples() >= delays[index]);
    Parameters edits;
    edits.setup(controls);
    for (auto& e : edits.edits) edits.submit(e, .73);
    edits.collect();
    Data flush{};
    flush.inChanges = &edits;
    assert(dsp->process(flush) == ok);
    State saved;
    assert(fx->getState(&saved) == ok);
    assert(saved.seek(0, 0, nullptr) == ok && controls->setComponentState(&saved) == ok);
    for (auto& e : edits.edits) {
        double v = controls->normalizedParamToPlain(e.id, .73);
        double expected = controls->plainParamToNormalized(e.id, v);
        assert(std::abs(controls->getParamNormalized(e.id)-expected) < .00001);
        edits.submit(e, 0);
    }
    edits.collect();
    assert(dsp->process(flush) == ok);
    assert(fx->setState(&saved) == no); // truncated stream
    assert(saved.seek(0, 0, nullptr) == ok && fx->setState(&saved) == ok);
    assert(fx->setActive(true) == ok && dsp->setProcessing(true) == ok);
    float a[1001]{.4f};
    float* pins[] = {a};
    Buffers in{1, 0, pins}, out{1, 1, pins};
    Data data{realtime, sample32, 1001, 1, 1, &in, &out, nullptr, nullptr, nullptr, nullptr, nullptr};
    assert(dsp->process(data) == ok && out.silence == 0);
    for (float x : a) assert(std::isfinite(x));
    data.frames = 1025;
    assert(dsp->process(data) == no);
    assert(dsp->setProcessing(false) == ok && fx->setActive(false) == ok);
    controls->terminate();
    controls->release();
    dsp->release();
    fx->terminate();
    fx->release();
}

// Some VST2 hosts use mains changes without startProcess, pass blocks
// with a short final buffer and restore individual parameters.
void filterHost(int index) {
    auto path = resolve(names[index], false);
    std::vector<float> values;
    for (int pass = 0; pass < 2; ++pass) {
        Plugin f;
        assert(f.load(path.c_str()) == Plugin::Error::ok);
        assert(f.count() == counts[index]);
        char product[64]{}, vendor[64]{};
        assert(f.call(vst::effectName, 0, 0, product) && std::strstr(product, names[index]));
        assert(f.call(vst::vendor, 0, 0, vendor) && !std::strcmp(vendor, "MicRack"));
#ifdef _WIN32
        vst::Rect* rect = nullptr;
        assert(f.hasEditor() && f.call(vst::editorRect, 0, 0, &rect));
        assert(rect && rect->right > rect->left && rect->bottom > rect->top);
#endif
        assert(f.call(vst::sampleRate, 0, 0, nullptr, 44100));
        assert(f.call(vst::blockSize, 0, 512) && f.call(vst::power, 0, 1));
        for (int j = 0; j < f.count(); ++j) {
            f.set(j, pass ? values[j] : .31f);
            if (pass) assert(std::abs(f.get(j) - values[j]) < 1e-6f);
            else values.push_back(f.get(j));
        }
        float left[512], right[512]{}, a[512], b[512];
        float *in[] = {left, right}, *out[] = {a, b};
        float peak = 0;
        int pos = 0;
        for (int n : {512, 512, 512, 117}) {
            for (int i = 0; i < n; ++i) left[i] = .2f * std::sin(.035f * pos++);
            f.run(in, out, n);
            for (int i = 0; i < n; ++i) {
                assert(std::isfinite(a[i]) && std::isfinite(b[i]));
                peak = std::max(peak, std::abs(a[i]));
            }
        }
        assert(peak > .001f && f.call(vst::power));
    }
}

void compare(int index) {
    Plugin a, b;
    assert(a.load(resolve(names[index], false).c_str()) == Plugin::Error::ok);
    assert(b.load(resolve(names[index], true).c_str()) == Plugin::Error::ok);
    assert(a.count() == counts[index] && a.count() == b.count());
    for (int j=0; j<a.count(); ++j) {
        assert(std::abs(a.get(j)-b.get(j)) < 1e-6);
        char label[8]{};
        assert(a.call(vst::paramName, j, 0, label) && label[0]);
        assert(!b.vst3Effect()->display(j).empty());
    }
    a.activate(true);
    b.activate(true);
    float input[2][512], leg[2][512], newer[2][512];
    float *in[] = {input[0],input[1]}, *outA[] = {leg[0],leg[1]}, *outB[] = {newer[0],newer[1]};
    double energy = 0;
    for (int pos = 0; pos < rate;) {
        int n = pos%2 ? 301 : 257;
        if (pos>=12000 && pos<12000+n) {
            for (int j=0; j<a.count(); ++j) {
                a.set(j, .42f);
                b.set(j, .42f);
                assert(std::abs(a.get(j)-b.get(j)) < 1e-6);
            }
        }
        for (int i=0; i<n; ++i) {
            input[0][i] = .22f*std::sin(.056f*(i+pos));
            input[1][i] = -.6f*input[0][i];
        }
        if (!pos) {
            input[0][0] = 3e38f;
            input[1][1] = std::numeric_limits<float>::infinity();
            input[0][2] = std::numeric_limits<float>::quiet_NaN();
        }
        a.run(in, outA, n);
        b.run(in, outB, n);
        assert(!b.failed());
        for (int c=0; c<2; ++c) for (int i=0; i<n; ++i) {
            assert(std::isfinite(leg[c][i]) && std::abs(leg[c][i]-newer[c][i])<.00001f);
            energy += leg[c][i]*leg[c][i];
        }
        pos += n;
    }
    assert(energy>1);
    a.activate(false);
    b.activate(false);
    std::printf("PASS: %s VST2 and VST3 processing, changes and state\n", names[index]);
}

struct Peak {
    float value = 0, spread = 0;
    void push(Stereo frame) {
        assert(std::isfinite(frame.left) && std::isfinite(frame.right));
        value = std::max({value, std::abs(frame.left), std::abs(frame.right)});
        spread = std::max(spread, std::abs(frame.left - frame.right));
    }
};

void manualDenoiser(bool modern) {
    Rack rack;
    auto fx = std::make_unique<Plugin>();
    assert(fx->load(resolve("RNNoise",modern).c_str()) == Plugin::Error::ok);
    fx->set(2,0);
    rack.plugins.push_back(std::move(fx));
    rack.activate(true);
    struct Meter {
        float peak=0;
        void push(Stereo v) { peak=std::max(peak,std::abs(v.left)); }
    } meter;
    float input[1600]{};
    for (bool muted : {false,true}) {
        input[51]=.75f;
        rack.process(input,1,128,meter);
        input[51]=0;
        rack.plugins[0]->bypass=!muted;
        rack.process(muted?nullptr:input,1,1,meter);
        rack.plugins[0]->bypass=false;
        rack.process(input,1,1600,meter);
        assert(meter.peak == 0);
    }
    rack.activate(false);
}

void headset(bool modern) {
    manualDenoiser(modern);
    Rack rack;
    auto path = [&](const char* name) {return resolve(name, modern);};
    for (auto mode : {VoicePreset::game, VoicePreset::cafe}) {
        bool cafe = mode == VoicePreset::cafe;
        assert(loadVoiceChain(rack, path, mode).empty());
        assert(rack.plugins.size() == (cafe ? 4u : 2u));
        assert(rack.plugins[cafe ? 2 : 0]->count() == 6); // expander
        unsigned delay = cafe ? 1440 : 0;
        if (cafe) {
            assert(std::abs(rack.plugins[0]->get(0) - (1-11.f/42)) < 1e-5f);
            assert(std::abs(rack.plugins[1]->get(0) - .60f) < 1e-5f);
            assert(std::abs(rack.plugins[1]->get(1) - .30f) < 1e-5f);
            assert(std::abs(rack.plugins[3]->get(0) - (1-6.f/42)) < 1e-5f);
            rack.plugins[1]->set(2,0); // A dry, latency-aligned impulse.
        }
        assert(rack.latencySamples() == delay);
        rack.activate(true);
        assert(rack.latencySamples() == delay);
        // The first output occurs at the declared delay even inside a packet.
        float input[1600]{};
        input[51] = .4f;
        struct Onset {
            int pos = 0, first = -1;
            void push(Stereo s) {
                if (first == -1 && std::abs(s.left) > .0001f) first = pos;
                ++pos;
            }
        } sink;
        rack.process(input, 1, 1600, sink);
        assert(sink.first == int(51 + delay));
        if (cafe) rack.process(input, 1, 128, sink); // Leave an impulse pending.
        rack.dry = true;
        assert(rack.latencySamples() == 0);
        rack.process(input, 1, 1, sink);
        rack.dry = false;
        if (cafe) {
            input[51] = 0;
            sink = {};
            rack.process(input, 1, 1600, sink);
            assert(sink.first == -1);
        }
        rack.plugins[cafe ? 1 : 0]->bypass = true;
        assert(rack.latencySamples() == 0);
        rack.activate(false);
    }
}

void chain(bool modern) {
    Rack rack;
    rack.dry = true;
    assert(loadVoiceChain(rack, [&](const char* name) {return resolve(name, modern);}).empty());
    assert(!rack.dry && rack.plugins.size()==7);
    assert(rack.latencySamples() == 512);
    for (int i=0; i<7; ++i) {
        assert(rack.plugins[i]->bypass == (i>=3 && i<=5));
        assert(rack.plugins[i]->count() == counts[i%6]);
    }
    auto* first = rack.plugins.front().get();
    first->set(0, .88f);
    assert(first->get(0) != rack.plugins.back()->get(0));
    auto missing = loadVoiceChain(rack,[&](const char* name) {
        return resolve(std::strcmp(name,"Tune")==0 ? "Missing" : name, modern);
    });
    assert(!missing.empty() && rack.plugins.size()==7 && rack.plugins.front().get()==first);
    std::vector<float> samples(rate);
    for (int i=0; i<rate; ++i) samples[i]=.45f*std::sin(.055f*i);
    Peak peak;
    rack.activate(true);
    rack.process(samples.data(), 1, rate, peak);
    assert(!rack.failed() && peak.value>.12f && peak.value<=.892f);
    assert(peak.spread < .0001f);
    for (auto& p : rack.plugins) p->bypass = false;
    assert(rack.latencySamples() == 512 + 672);
    peak = {};
    rack.process(samples.data(), 1, rate, peak);
    assert(!rack.failed() && peak.value>.12f && peak.value<=.892f);
    assert(peak.spread > .0001f); // stereo reflections from Space
    rack.activate(false);
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    assert(argc==2);
    dir=argv[1];
    for(unsigned i=0; i<std::size(names); ++i) {
        modernState(i);
        filterHost(i);
        compare(i);
    }
    std::puts("PASS: VST2 filter lifecycle, 44.1 kHz mono source and parameter restore");
    headset(false);
    headset(true);
    std::puts("PASS: headset presets, bypass and impulse latency for VST2 and VST3");
    chain(false);
    chain(true);
    std::puts("PASS: complete voice chain, optional effects and atomic load failure");
}
