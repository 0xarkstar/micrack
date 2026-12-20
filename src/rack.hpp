#pragma once

#include "vst2.hpp"
#include "vst3.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <string>
#else
#include <dlfcn.h>
#endif

namespace mic {
constexpr int rate = 48000;
constexpr int block = 512;
struct Stereo { float left, right; };
inline thread_local bool processing = false;

class Plugin {
#ifdef _WIN32
    HMODULE module = nullptr;
#else
    void* module = nullptr;
#endif
    vst::Effect* effect = nullptr;
    std::unique_ptr<vst3::Effect> modern;
    bool running = false;
    // Stable MicRack RNNoise VST2 and VST3 identifiers, also when the
    // user opens the effect manually outside a preset.
    static constexpr int32_t denoiser = 0x4d52524e;
    static constexpr vst3::ID denoiserClass{0xF06344C8, 0x04E742CC, 0x9151C2B6, denoiser};
    // Query plug-ins on the control thread at load/start, never while processing.
    uint32_t delay = 0;

    static intptr_t callback(vst::Effect* e, int32_t op, int32_t index,
                             intptr_t value, void* data, float) {
        switch (op) {
        case vst::version: return 2400;
        case vst::getRate: return rate;
        case vst::getBlock: return block;
        case vst::replacing: return 1;
        case vst::pinConnected: return index >= 2;
        case vst::level: return processing ? 2 : 1;
        case vst::hostName:
        case vst::hostVendor: std::strcpy(static_cast<char*>(data), "MicRack"); return 1;
        case vst::hostVersion: return 100;
        case vst::language: return 1;
        case vst::canDo:
            return data && (std::strcmp(static_cast<char*>(data), "sizeWindow") == 0 ||
                            std::strcmp(static_cast<char*>(data), "startStopProcess") == 0);
        case vst::resize:
#ifdef _WIN32
            if (e && e->user) {
                auto* self = static_cast<Plugin*>(e->user);
                if (HWND window = self->editor.load())
                    return PostMessageW(window, resizeMessage, index, value);
            }
#else
            (void)e;
            (void)value;
#endif
            break;
        }
        return 0;
    }

public:
    std::atomic<bool> bypass{false};
    unsigned presetId = 0;
    bool resetOnBypass = false;
    bool suspended = false;
#ifdef _WIN32
    std::wstring name;
    static constexpr UINT resizeMessage = WM_APP + 1;
    std::atomic<HWND> editor{nullptr};
#endif
    Plugin() = default;
    Plugin(const Plugin&) = delete;
    Plugin& operator=(const Plugin&) = delete;
    ~Plugin() {
        if (effect) {
            activate(false);
            call(vst::close);
        }
#ifdef _WIN32
        if (module) FreeLibrary(module);
#else
        if (module) dlclose(module);
#endif
    }

    intptr_t call(int op, int index = 0, intptr_t value = 0, void* data = nullptr, float opt = 0) {
        if (!effect) return 0;
        return effect->dispatch(effect, op, index, value, data, opt);
    }

    using Error = vst3::Error;
    Error load(const vst3::Path::value_type* path) {
        if (vst3::matches(path)) {
            modern = std::make_unique<vst3::Effect>();
            auto result = modern->load(path, rate, block);
            if (result == Error::ok) {
                delay = modern->latencySamples();
                resetOnBypass = denoiserClass.is(modern->classId.data);
            }
            return result;
        }
#ifdef _WIN32
        module = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) return Error::load;
        auto entry = reinterpret_cast<vst::Entry>(GetProcAddress(module, "VSTPluginMain"));
#else
        module = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!module) return Error::load;
        auto entry = reinterpret_cast<vst::Entry>(dlsym(module, "VSTPluginMain"));
#endif
        if (!entry) return Error::entry;
        auto* e = entry(callback);
        if (!e || e->magic != vst::magic || !e->dispatch) return Error::invalid;
        effect = e;
        e->user = this;
        call(vst::open);
        if (!e->replace || !(e->flags & vst::canReplace) || (e->flags & vst::isSynth) ||
            e->inputs < 1 || e->inputs > 4 || e->outputs < 1 || e->outputs > 2)
            return Error::format;
        call(vst::sampleRate, 0, 0, nullptr, rate);
        call(vst::blockSize, 0, block);
        if (effect->id == denoiser) {
            char product[128]{};
            call(vst::product, 0, 0, product);
            resetOnBypass = std::strncmp(product,"MicRack RNNoise",sizeof(product)) == 0;
        }
        delay = std::max(0, effect->latency);
        return Error::ok;
    }

    vst3::Effect* vst3Effect() const { return modern.get(); }
    int32_t vst2Id() const { return effect ? effect->id : 0; }
    uint32_t latencySamples() const { return delay; }
    bool failed() const { return modern && modern->failed; }
    bool hasEditor() const {
        if (!modern) return effect->flags & vst::hasEditor;
        auto* view = modern->createView();
        if (!view) return false;
        view->release();
        return true;
    }
    int count() const {
        if (modern) return modern->count();
        return effect->get && effect->set ? effect->parameters : 0;
    }
    float get(int index) const { return modern ? modern->get(index) : effect->get(effect, index); }
    void set(int index, float value) {
        if (modern) modern->set(index, value);
        else effect->set(effect, index, value);
    }

    // Only the packaged denoiser opts into this protocol. Its start/stop
    // handlers can discard pending frames without calling host or OS APIs.
    void suspend(bool pause) {
        if (pause == suspended) return;
        if (modern) modern->setProcessing(!pause);
        else call(pause ? vst::stop : vst::start);
        suspended = pause;
    }

    void activate(bool enable) {
        suspended = false;
        if (modern) {
            modern->activate(enable);
            if (enable && !failed()) delay = modern->latencySamples();
            return;
        }
        if (running == enable) return;
        if (enable) {
            call(vst::power, 0, 1);
            call(vst::start);
            delay = std::max(0, effect->latency);
        } else {
            call(vst::stop);
            call(vst::power);
        }
        running = enable;
    }

    void run(float** input, float** output, int frames) {
        if (modern) return modern->run(input, output, frames);
        if (effect->inputs == 1) {
            for (int i = 0; i < frames; ++i)
                input[0][i] = 0.5f * (input[0][i] + input[1][i]);
        }
        processing = true;
        if (effect->inputs > 2) {
            // Optional sidechain pins are disconnected, but still need valid buffers.
            float sidechain[2][block]{};
            float* pins[] = {input[0], input[1], sidechain[0], sidechain[1]};
            effect->replace(effect, pins, output, frames);
        } else {
            effect->replace(effect, input, output, frames);
        }
        processing = false;
        if (effect->outputs == 1) std::copy_n(output[0], frames, output[1]);
    }
};

inline float finite(float value) { return std::isfinite(value) ? value : 0; }

struct Rack {
    // Mutate the list only while the audio thread is stopped.
    std::vector<std::unique_ptr<Plugin>> plugins;
    std::atomic<float> gain{1};
    std::atomic<bool> dry{false};
    std::atomic<float> inputPeak{0}, outputPeak{0};

    uint64_t latencySamples() const {
        uint64_t samples = 0;
        if (!dry)
            for (const auto& fx : plugins)
                if (!fx->bypass) samples += fx->latencySamples();
        return samples;
    }

    bool failed() const {
        if (dry) return false;
        for (auto& fx : plugins) if (!fx->bypass && fx->failed()) return true;
        return false;
    }

    void activate(bool enabled) {
        for (auto& fx : plugins) fx->activate(enabled);
    }

    // One capture packet can span multiple VST blocks. No heap allocations here.
    template<class Sink>
    void process(const float* input, int channels, int frames, Sink& sink) {
        float inPeak = 0, outPeak = 0;
        float samples[4][block];
        while (frames > 0) {
            int n = std::min(frames, block);
            float* in[] = {samples[0], samples[1]};
            float* out[] = {samples[2], samples[3]};
            for (int i = 0; i < n; ++i) {
                in[0][i] = input ? finite(input[channels * i]) : 0;
                in[1][i] = channels == 1 ? in[0][i] : (input ? finite(input[channels * i + 1]) : 0);
                inPeak = std::max({inPeak, std::abs(in[0][i]), std::abs(in[1][i])});
            }
            bool bypassAll = dry.load(), mute = false;
            for (auto& fx : plugins) {
                bool skip = bypassAll || fx->bypass.load();
                if (fx->resetOnBypass) {
                    fx->suspend(skip || !input);
                    if (fx->suspended) continue;
                }
                if (skip) {
                    // Advance filters and delays without storing the bypassed mic signal.
                    float zeros[2][block]{};
                    float* silent[] = {zeros[0], zeros[1]};
                    fx->run(silent, out, n);
                } else {
                    fx->run(in, out, n);
                    mute |= fx->failed();
                    std::swap(in, out);
                }
            }
            // A later delay or reverb may still have audio when an earlier effect fails.
            float volume = mute ? 0.f : gain.load();
            for (int i = 0; i < n; ++i) {
                float l = finite(in[0][i] * volume), r = finite(in[1][i] * volume);
                outPeak = std::max({outPeak, std::abs(l), std::abs(r)});
                sink.push(Stereo{std::clamp(l, -1.f, 1.f), std::clamp(r, -1.f, 1.f)});
            }
            if (input) input += channels * n;
            frames -= n;
        }
        inputPeak = inPeak;
        outputPeak = outPeak;
    }
};
} // namespace mic
