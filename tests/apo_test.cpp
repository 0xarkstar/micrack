#undef NDEBUG
#include "processor.hpp"
#include "plan.hpp"
#include "voice_chain.hpp"
#include "monitor.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <thread>

using namespace micapo;
namespace fs = std::filesystem;

static void checkPreset(const fs::path& dir, bool modern, mic::VoicePreset preset, bool all) {
    mic::Rack rack;
    auto resolve = [&](const char* name) {
        return dir / (std::string("native-") + name + (modern ? ".vst3" : ".dylib"));
    };
    assert(mic::loadVoiceChain(rack, resolve, preset).empty());
    // A swapped DLL can have the same parameter count but a different DSP.
    if (!modern && preset == mic::VoicePreset::full) {
        auto wrong = [&](const char* name) {
            return resolve(std::strcmp(name,"Clean") == 0 ? "Limit" : name);
        };
        assert(mic::loadVoiceChain(rack, wrong, preset) == resolve("Limit"));
    }
    if (preset == mic::VoicePreset::cafe) {
        assert(rack.plugins.size() == 4);
        rack.plugins[1]->set(0,0); // Don't gate the synthetic input as non-speech.
    }
    if (all) for (auto& p : rack.plugins) p->bypass = false;
    rack.gain = .82f;
    rack.activate(true);
    auto shared = std::make_unique<Channel>();
    auto processor = std::make_unique<Processor>();
    auto config = plan(rack);
    assert(config.route == Route::local);
    if (preset == mic::VoicePreset::cafe) {
        assert(config.slot[0].id == VoiceFx::limit && config.slot[1].id == VoiceFx::rnnoise);
        assert(config.slot[2].id == VoiceFx::gate && config.slot[3].id == VoiceFx::limit);
        assert(config.delay100ns(48000) == 300000);
    }
    assert(config.delay100ns(48000) == (rack.latencySamples()*10000000 + 24000)/48000);
    shared->publish(config, 17, 200);
    float samples[1024], actual[1024];
    struct Comparison {
        float* p = nullptr;
        void push(mic::Stereo s) {
            assert(std::abs(*p++ - s.left) < 1e-5f);
            assert(std::abs(*p++ - s.right) < 1e-5f);
        }
    } compare;
    float peak = 0;
    for (int block = 0; block < 150; ++block) {
        if (block == 10) {
            rack.plugins.back()->set(0, .65f);
            shared->publish(plan(rack), 17, 210);
        }
        if (block == 63 || block == 107) {
            rack.dry = block == 63;
            shared->publish(plan(rack), 17, 200 + block);
        }
        unsigned frames = block % 2 ? 257 : 480;
        for (unsigned i = 0; i < frames * 2; ++i)
            samples[i] = actual[i] = .23f * std::sin((block * 512 + i) * .032);
        assert(processor->process(shared.get(), actual, actual, frames, 2, 48000, false, 200 + block));
        if (block < 63) for (unsigned i = 0; i < frames * 2; ++i)
            peak = std::max(peak, std::abs(actual[i]));
        compare.p = actual;
        rack.process(samples, 2, frames, compare);
    }
    assert(peak > 1e-5f && shared->heard.load() == 349);
    rack.activate(false);
}

static void rnnoiseRouting(const fs::path& dir) {
    auto ch = std::make_unique<Channel>();
    auto processor = std::make_unique<Processor>();
    Program p;
    auto& s = p.slot[0];
    s.id = VoiceFx::rnnoise;
    assert(p.valid());
    p.slot[1].id = VoiceFx::rnnoise;
    assert(!p.valid());
    p.slot[1].id = static_cast<VoiceFx>(unsigned(VoiceFx::rnnoise) + 1);
    assert(!p.valid());
    p.slot[1] = {};
    for (unsigned hz : {8000,16000,22050,44100,48000,96000,192000}) {
        unsigned lag = (hz*30 + 999)/1000;
        assert(p.delay100ns(hz) == (uint64_t(lag)*10000000 + hz/2)/hz);
        // Zero mix keeps the dry signal aligned to the neural path.
        s.values[2] = 0;
        ch->publish(p, 9, 100);
        std::vector<float> audio(lag + 39);
        audio[17] = .25f;
        assert(processor->process(ch.get(),audio.data(),audio.data(),audio.size(),1,hz,false,101));
        for (unsigned i = 0; i < audio.size(); ++i)
            assert(audio[i] == (i == lag+17 ? .25f : 0.f));
        // Run the wet path at the device rate with independent packet boundaries.
        mic::Plugin legacy;
        vst3::Effect modern;
        assert(legacy.load((dir/"native-RNNoise.dylib").c_str()) == mic::Plugin::Error::ok);
        assert(legacy.call(vst::sampleRate,0,0,nullptr,hz));
        assert(modern.load(dir/"native-RNNoise.vst3",hz,512) == vst3::Error::ok);
        s.values[2] = 1;
        ch->publish(p, 10, 102);
        for (int i=0; i<3; ++i) {
            legacy.set(i,s.values[i]);
            modern.set(i,s.values[i]);
        }
        legacy.activate(true);
        modern.activate(true);
        assert(legacy.latencySamples()==lag && modern.latencySamples()==lag);
        float peak = 0;
        for (unsigned pos=0; pos<3*lag; pos+=431) {
            float x[431], y[431], a[431], b[431];
            for (unsigned i=0; i<431; ++i) x[i]=.2f*std::sin(1100.*(pos+i)/hz);
            assert(processor->process(ch.get(),x,y,431,1,hz,false,103));
            float *input[]{x,x}, *output[]{a,b};
            auto compare = [&](auto& plugin) {
                plugin.run(input,output,431);
                for (int i=0; i<431; ++i) {
                    peak = std::max(peak,std::abs(y[i]));
                    assert(std::abs(y[i]-.5f*(a[i]+b[i])) < 1e-5f);
                }
            };
            compare(legacy);
            compare(modern);
        }
        assert(!modern.failed && peak>1e-5f);
        legacy.activate(false);
        modern.activate(false);
    }
    // A switch shorter than the delay must never replay buffered speech.
    s.values[2] = 0;
    ch->publish(p, 9, 102);
    for (bool bypass : {false,true}) {
        float samples[1600]{};
        samples[10] = .5f;
        assert(processor->process(ch.get(),samples,samples,128,1,48000,false,102));
        s.bypass = bypass;
        assert(p.delay100ns(48000) == (bypass ? 0 : 300000));
        ch->publish(p, 9, 103);
        float one = .125f;
        assert(processor->process(ch.get(),&one,&one,1,1,48000,!bypass,103) == bypass);
        assert(one == (bypass ? .125f : 0.f));
        s.bypass = false;
        ch->publish(p, 9, 104);
        assert(processor->process(ch.get(),samples,samples,1600,1,48000,false,104));
        for (float x : samples) assert(x == 0);
    }
}

static void controls() {
    auto ch = std::make_unique<Channel>();
    auto fx = std::make_unique<Processor>();
    float in[32], out[32];
    std::fill_n(in, 32, .25f);
    auto run = [&](unsigned t) { return fx->process(ch.get(), in, out, 32, 1, 44100, false, t); };
    assert(run(1) && out[0] == .25f);
    Program p{};
    p.gain = 2;
    ch->publish(p, 10, 1);
    assert(run(2) && out[0] == .5f);
    assert(run(5000) && out[0] == .25f); // stopped/crashed controller
    ch->publish(p, 20, 5010);
    assert(run(5011) && out[0] == .5f);
    ch->stop();
    assert(run(5012) && out[0] == .25f);
    p.gain = std::numeric_limits<float>::quiet_NaN();
    ch->publish(p, 30, 5020);
    assert(run(5021) && out[0] == .25f);
    p.gain = 2;
    p.slot[0].id = static_cast<VoiceFx>(99);
    ch->publish(p, 40, 5030);
    assert(run(5031) && out[0] == .25f);
    assert(!fx->process(nullptr, nullptr, out, 32, 1, 48000, true, 5040));
    for (float x : out) assert(x == 0);
}

static void streamed() {
    auto ch = std::make_unique<Channel>();
    auto fx = std::make_unique<Processor>(), other = std::make_unique<Processor>();
    Program p{};
    p.route = Route::stream;
    ch->publish(p, 77, 200);
    float in[480], out[480];
    std::fill_n(in, 480, .1f);
    Writer writer;
    writer.begin(ch.get(), 77);
    for (int block = 0; block < 160; ++block) {
        for (int i = 0; i < 480; ++i) writer.push({.4f, .2f});
        writer.commit(201 + block);
        bool signal = fx->process(ch.get(), in, out, 480, 1, 48000, false, 201 + block);
        if (block > 3) {
            assert(signal);
            for (float x : out) assert(std::abs(x-.3f)<1e-5f);
        }
        if (block > 10) {
            assert(other->process(ch.get(), in, out, 441, 1, 44100, false, 201 + block));
            assert(std::abs(out[199]-.3f)<1e-5f);
        }
    }
    // A stalled host must not cause any previous speech to play again.
    assert(fx->process(ch.get(), in, out, 480, 1, 48000, false, 361));
    for (unsigned t=362; t<368; ++t) {
        assert(!fx->process(ch.get(), in, out, 480, 1, 48000, false, t));
        for (float x : out) assert(x == 0);
    }
    for (int i=0; i<960; ++i) writer.push({.7f,.7f});
    writer.commit(368);
    assert(fx->process(ch.get(), in, out, 480, 1, 48000, false, 368));
    for (float x : out) assert(x==.7f);
    assert(!fx->process(ch.get(), nullptr, out, 480, 1, 48000, true, 368));
    assert(!fx->process(ch.get(), in, out, 480, 1, 48000, false, 369));
    fx->reset();
    assert(!fx->process(ch.get(), in, out, 480, 1, 48000, false, 369));
    for (float x : out) assert(x == 0);
    ch->stop();
    assert(fx->process(ch.get(), in, out, 480, 1, 48000, false, 369));
    assert(out[0] == .1f);
    ch->publish(p, 78, 370); // never reuse the previous writer's audio
    assert(!fx->process(ch.get(), in, out, 480, 1, 48000, false, 371));
    for (float x : out) assert(x == 0);
}

static void externalPlugin(const fs::path& dir) {
    mic::Rack rack;
    auto fx = std::make_unique<mic::Plugin>();
    assert(fx->load((dir/"MicRack-Gain-test.vst3").c_str()) == mic::Plugin::Error::ok);
    rack.plugins.push_back(std::move(fx));
    rack.activate(true);
    rack.gain = .5f;
    auto config = plan(rack);
    assert(config.route == Route::stream);
    assert(config.delay100ns(48000) == 100000);
    auto ch = std::make_unique<Channel>();
    auto processor = std::make_unique<Processor>();
    auto monitor = std::make_unique<mic::MonitorQueue>();
    ch->publish(config, 45, 100);
    struct Target {
        Writer writer;
        void push(mic::Stereo frame) { writer.push({frame.left,frame.right}); }
    } sink;
    sink.writer.begin(ch.get(), 45);
    float in[480], out[480];
    std::fill_n(in,480,.8f);
    for (int i=0; i<6; ++i) {
        monitor->processTo(rack, in, 1, 480, &sink, i<4, 0);
        sink.writer.commit(100+i);
        if (i) {
            assert(processor->process(ch.get(),in,out,480,1,48000,false,100+i));
            for (float v : out) assert(std::abs(v-.2f)<1e-6f);
        }
        if (i==2) {
            monitor->read(out,1,480,480,mic::MonitorMode::dry,1);
            assert(out[10]==.8f);
        }
    }
    rack.activate(false);
}

static void changingControls() {
    auto ch = std::make_unique<Channel>();
    std::atomic<bool> started{false}, done{false};
    std::thread publish([&] {
        while (!started.load()) std::this_thread::yield();
        for (uint64_t id=1; id<=10000; ++id) {
            Program p{};
            p.gain = float(id%2);
            p.slot[6].values[8] = p.gain;
            ch->publish(p, id, 100);
        }
        done = true;
    });
    started = true;
    Program p;
    uint64_t id = 0;
    do {
        if (ch->read(p,id,100)) {
            assert(p.gain==float(id%2) && p.slot[6].values[8]==p.gain);
        }
    } while (!done);
    publish.join();
    assert(ch->read(p,id,100) && id==10000);
    // Recover when the previous controller died while publishing a preset.
    ch->sequence.fetch_add(1);
    assert(!ch->read(p,id,100));
    ch->publish(p, 10001, 101);
    assert(ch->read(p,id,101) && id==10001);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    for (bool modern : {false,true}) {
        for (auto preset : {mic::VoicePreset::game, mic::VoicePreset::cafe, mic::VoicePreset::full})
            checkPreset(argv[1], modern, preset, false);
        checkPreset(argv[1], modern, mic::VoicePreset::full, true);
    }
    rnnoiseRouting(argv[1]);
    controls();
    streamed();
    externalPlugin(argv[1]);
    changingControls();
    std::puts("PASS: APO and VST2/VST3 parity, latency, external VST monitoring, starvation, mute and reset");
}
