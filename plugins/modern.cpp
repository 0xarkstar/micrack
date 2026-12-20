#include "vst3_abi.hpp"
#include "model.hpp"
#include <new>

namespace {
using namespace vst3;
constexpr ID processorId{0xF06344C8, 0x04E742CC, 0x9151C2B6, rackfx::uid};
constexpr ID controllerId{0x34144329, 0x51044875, 0xA21BBA1B, rackfx::uid};
constexpr ParamID total = rackfx::count;
using rackfx::specs;

template<class D, class I>
struct Object : I {
    std::atomic<uint32_t> refs{1};
    Result queryInterface(const char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        if (I::iid.is(id) || Base::iid.is(id) || Unknown::iid.is(id))
            *ptr = static_cast<I*>(this);
        if constexpr (std::is_same_v<I, Component>)
            if (Processor::iid.is(id)) *ptr = static_cast<Processor*>(static_cast<D*>(this));
        if (!*ptr) return noInterface;
        addRef();
        return ok;
    }
    uint32_t addRef() override { return ++refs; }
    uint32_t release() override {
        auto n = --refs;
        if (!n) delete static_cast<D*>(this);
        return n;
    }
    Result initialize(Unknown*) override { return ok; }
    Result terminate() override { return ok; }
};

struct Snapshot {
    uint32_t type = rackfx::uid, version = 1;
    float values[total]{};
};

Result readState(Stream* stream, rackfx::Controls& dest) {
    Snapshot s;
    int32_t bytes = 0;
    if (!stream || stream->read(&s, sizeof(s), &bytes) != ok || bytes != sizeof(s)
        || s.type != rackfx::uid || s.version != 1) return no;
    for (float v : s.values) if (!(v >= 0 && v <= 1)) return no;
    for (ParamID i = 0; i < total; ++i) dest.set(i, s.values[i]);
    return ok;
}

class Unit final : public Object<Unit, Component>, public Processor {
    rackfx::Audio fx;
    Arrangement arrangement = stereo;
    bool active = false, running = false, buses[2]{true, true};
    int32_t limit = 0;
    int channels() const { return arrangement == stereo ? 2 : 1; }
public:
    Result queryInterface(const char* id, void** ptr) override { return Object::queryInterface(id, ptr); }
    uint32_t addRef() override { return Object::addRef(); }
    uint32_t release() override { return Object::release(); }
    Result getControllerClassId(char* id) override {
        if (!id) return no;
        std::memcpy(id, controllerId.data, 16);
        return ok;
    }
    Result setIoMode(int32_t) override { return notImplemented; }
    int32_t getBusCount(int32_t type, int32_t dir) override {
        return type == audio && (dir == input || dir == output) ? 1 : 0;
    }
    Result getBusInfo(int32_t type, int32_t dir, int32_t index, BusInfo& bus) override {
        if (index || !getBusCount(type, dir)) return no;
        bus = {audio, dir, channels(), u"Audio", mainBus, 1};
        return ok;
    }
    Result getRoutingInfo(Routing&, Routing&) override { return notImplemented; }
    Result activateBus(int32_t type, int32_t dir, int32_t index, uint8_t enabled) override {
        if (index || !getBusCount(type, dir)) return no;
        buses[dir] = enabled;
        return ok;
    }
    Result setActive(uint8_t state) override {
        if (state && !limit) return no;
        if (state && !active) fx.prepare(fx.rate);
        active = state;
        if (!active) running = false;
        return ok;
    }
    Result setState(Stream* stream) override { return readState(stream, fx); }
    Result getState(Stream* stream) override {
        Snapshot s;
        for (ParamID i = 0; i < total; ++i) s.values[i] = fx.get(i);
        int32_t bytes = 0;
        return stream && stream->write(&s, sizeof(s), &bytes) == ok && bytes == sizeof(s) ? ok : no;
    }
    Result setBusArrangements(Arrangement* in, int32_t ni, Arrangement* out, int32_t num) override {
        if (ni != 1 || num != 1 || !in || !out || *in != *out || (*in != mono && *in != stereo))
            return no;
        arrangement = *in;
        return ok;
    }
    Result getBusArrangement(int32_t dir, int32_t index, Arrangement& value) override {
        if (index || !getBusCount(audio, dir)) return no;
        value = arrangement;
        return ok;
    }
    Result canProcessSampleSize(int32_t precision) override { return precision == sample32 ? ok : no; }
    uint32_t getLatencySamples() override { return fx.engine.latency(); }
    uint32_t getTailSamples() override { return fx.tail(); }
    Result setupProcessing(Setup& setup) override {
        if (active || !fx.supports(setup.sampleRate) || setup.block <= 0 || setup.precision != sample32)
            return no;
        limit = setup.block;
        fx.prepare(setup.sampleRate);
        return ok;
    }
    Result setProcessing(uint8_t enabled) override {
        if (enabled && !active) return no;
        if constexpr (std::is_same_v<rackfx::Engine, rackfx::RNNoise>) {
            if (running && !enabled) fx.prepare(fx.rate);
        }
        running = enabled;
        return ok;
    }
    Result process(Data& d) override {
        // A parameter-only flush can be sent with no audio buses.
        if (d.frames < 0 || d.frames > limit || d.precision != sample32) return no;
        if (d.frames) {
            if (!running || d.numInputs != 1 || d.numOutputs != 1 || !d.inputs || !d.outputs ||
                !buses[input] || !buses[output] || d.inputs->channels != channels() ||
                d.outputs->channels != channels() || !d.inputs->samples || !d.outputs->samples) return no;
            for (int c = 0; c < channels(); ++c)
                if (!d.inputs->samples[c] || !d.outputs->samples[c]) return no;
        }
        ParamQueue* automation[total]{};
        int32_t index[total]{};
        if (auto* changes = d.inChanges) {
            for (int i = 0; i < changes->getParameterCount(); ++i) {
                auto* q = changes->getParameterData(i);
                if (q && q->getParameterId() < total) automation[q->getParameterId()] = q;
            }
        }
        // Split at the next edit across all queues. Delay lines and pitch
        // history advance exactly once even when multiple controls move.
        int32_t pos = 0;
        while (true) {
            int32_t end = d.frames;
            for (ParamID id = 0; id < total; ++id) {
                auto* q = automation[id];
                while (q && index[id] < q->getPointCount()) {
                    int32_t at;
                    double value;
                    if (q->getPoint(index[id], at, value) != ok) break;
                    if (at > pos) { end = std::min(end, at); break; }
                    fx.set(id, float(value));
                    ++index[id];
                }
            }
            if (pos == d.frames) break;
            fx.render(d.inputs->samples, d.outputs->samples, channels(), pos, end-pos, d.inputs->silence);
            pos = end;
        }
        // Silent input can still produce a delay or reverb tail.
        if (d.frames) d.outputs->silence = 0;
        return ok;
    }
};

void utf16(const char* in, Text dest) {
    std::copy_n(in, std::strlen(in)+1, dest);
}

class Panel final : public Object<Panel, Controller> {
    rackfx::Controls values;
public:
    Result setComponentState(Stream* s) override { return readState(s, values); }
    Result setState(Stream*) override { return notImplemented; }
    Result getState(Stream*) override { return notImplemented; }
    int32_t getParameterCount() override { return total; }
    Result getParameterInfo(int32_t index, ParameterInfo& info) override {
        if (index < 0 || unsigned(index) >= total) return no;
        const auto& p = specs[index];
        info = {};
        info.id = index;
        utf16(p.name, info.title);
        utf16(p.name, info.shortTitle);
        utf16(p.unit, info.units);
        info.steps = p.step > 0 ? int32_t(std::lround((p.hi-p.lo)/p.step)) : 0;
        info.defaultValue = p.normalized(p.initial);
        info.flags = 1 | (p.labels ? (1<<3) : 0);
        return ok;
    }
    Result getParamStringByValue(ParamID id, double v, Text text) override {
        if (id >= total || !text) return no;
        char line[32];
        rackfx::format(id, float(v), line, sizeof(line));
        utf16(line, text);
        return ok;
    }
    Result getParamValueByString(ParamID id, char16_t* text, double& v) override {
        if (id >= total || !text) return no;
        char line[32]{};
        for (size_t i=0; i<sizeof(line)-1 && text[i]; ++i) line[i] = char(text[i]);
        const auto& p = specs[id];
        if (p.labels) {
            for (int i=0; i<=int(p.hi); ++i)
                if (std::strcmp(line, p.labels[i]) == 0) { v = p.normalized(float(i)); return ok; }
        }
        float x;
        if (std::sscanf(line, "%f", &x) != 1 || !(x >= p.lo && x <= p.hi)) return no;
        v = p.normalized(x);
        return ok;
    }
    double normalizedParamToPlain(ParamID id, double v) override {
        return id < total ? specs[id].plain(float(v)) : 0;
    }
    double plainParamToNormalized(ParamID id, double v) override {
        return id < total ? specs[id].normalized(float(v)) : 0;
    }
    double getParamNormalized(ParamID id) override { return id < total ? values.get(id) : 0; }
    Result setParamNormalized(ParamID id, double v) override {
        if (id >= total || !std::isfinite(v)) return no;
        values.set(id, float(v));
        return ok;
    }
    Result setComponentHandler(Handler*) override { return ok; }
    View* createView(const char*) override { return nullptr; }
};

struct EffectFactory final : Borrowed<Factory> {
    Result getFactoryInfo(FactoryInfo* info) override {
        if (!info) return no;
        *info = {"MicRack", "https://github.com/0xarkstar/micrack", "", 0};
        return ok;
    }
    int32_t countClasses() override { return 2; }
    Result getClassInfo(int32_t index, ClassInfo* info) override {
        if (!info || index < 0 || index >= countClasses()) return no;
        if (index == 0) *info = {processorId, INT32_MAX, "Audio Module Class", ""};
        else *info = {controllerId, INT32_MAX, "Component Controller Class", ""};
        std::strcpy(info->name, index == 0 ? rackfx::product : rackfx::controller);
        return ok;
    }
    Result createInstance(const char* cid, const char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        Unknown* object;
        if (processorId.is(cid)) object = static_cast<Component*>(new (std::nothrow) Unit);
        else if (controllerId.is(cid)) object = new (std::nothrow) Panel;
        else return noInterface;
        if (!object) return no;
        Result result = object->queryInterface(id, ptr);
        object->release();
        return result;
    }
};
} // namespace

#ifdef _WIN32
#define MR_EXPORT extern "C" __declspec(dllexport)
#else
#define MR_EXPORT extern "C" __attribute__((visibility("default")))
#endif
MR_EXPORT bool InitDll() { return true; }
MR_EXPORT bool ExitDll() { return true; }
MR_EXPORT vst3::Factory* GetPluginFactory() {
    static EffectFactory factory;
    return &factory;
}
