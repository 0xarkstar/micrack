#undef NDEBUG
#include "vst3_abi.hpp"
#include <cassert>

namespace {
using namespace vst3;
bool loaded = false;
int live = 0;
constexpr ID synth{1, 2, 3, 4}, monoFx{4, 3, 2, 1};

// A module with an unsupported instrument followed by a mono effect whose
// second block fails after writing a sample. Assert the host lifecycle in the DLL.
struct Fault final : Component, Processor {
    int refs = 1;
    bool instrument;
    bool initialized = false, setup = false, active = false, running = false;
    bool buses[2]{};
    int64_t frames = 0;
    explicit Fault(bool instrument) : instrument(instrument) { ++live; }
    Result queryInterface(const char* id, void** ptr) override {
        *ptr = nullptr;
        if (Component::iid.is(id) || Unknown::iid.is(id)) *ptr = static_cast<Component*>(this);
        else if (Processor::iid.is(id)) *ptr = static_cast<Processor*>(this);
        else return noInterface;
        addRef();
        return ok;
    }
    uint32_t addRef() override { return ++refs; }
    uint32_t release() override {
        int n = --refs;
        if (!n) {
            assert(!initialized);
            --live;
            delete this;
        }
        return n;
    }
    Result initialize(Unknown* context) override {
        assert(loaded && !initialized);
        auto* host = query<HostApplication>(context);
        Text name{};
        assert(host && host->getName(name) == ok && name[0] == u'M');
        ID id = Message::iid;
        void* object = nullptr;
        assert(host->createInstance(id.data, id.data, &object) == ok);
        auto* message = static_cast<Message*>(object);
        auto* attrs = message->getAttributes();
        assert(attrs->setString("name", u"음량") == ok);
        assert(attrs->getString("name", name, sizeof(name)) == ok && name[0] == u'음');
        message->release();
        host->release();
        initialized = true;
        return ok;
    }
    Result terminate() override {
        assert(initialized && !active);
        initialized = false;
        return ok;
    }
    Result getControllerClassId(char*) override { assert(!initialized); return no; }
    Result setIoMode(int32_t) override { return notImplemented; }
    int32_t getBusCount(int32_t type, int32_t dir) override {
        if (type != audio) return 0;
        if (dir == input) return instrument ? 0 : 2;
        return 1;
    }
    Result getBusInfo(int32_t type, int32_t dir, int32_t index, BusInfo& bus) override {
        bus = {type, dir, index ? 2 : 1, u"Audio", index, 1};
        return ok;
    }
    Result getRoutingInfo(Routing&, Routing&) override { return notImplemented; }
    Result activateBus(int32_t, int32_t dir, int32_t index, uint8_t state) override {
        assert(setup && !active);
        if (index == 0) buses[dir] = state;
        else assert(!state);
        return ok;
    }
    Result setActive(uint8_t state) override {
        assert(!running && buses[input] && buses[output]);
        active = state;
        return ok;
    }
    Result setState(Stream*) override { return no; }
    Result getState(Stream*) override { return no; }
    Result setBusArrangements(Arrangement*, int32_t ni, Arrangement*, int32_t nout) override {
        assert(ni == 2 && nout == 1);
        return no;
    }
    Result getBusArrangement(int32_t, int32_t index, Arrangement& arr) override {
        arr = index ? stereo : mono;
        return ok;
    }
    Result canProcessSampleSize(int32_t size) override { return size == sample32 ? ok : no; }
    uint32_t getLatencySamples() override { return 0; }
    Result setupProcessing(Setup& s) override {
        assert(initialized && s.mode == realtime && s.precision == sample32 &&
               s.block == 512 && s.sampleRate == 48000);
        setup = true;
        return ok;
    }
    Result setProcessing(uint8_t state) override {
        assert(active && bool(state) != running);
        running = state;
        frames = 0;
        return ok;
    }
    Result process(Data& data) override {
        assert(running && data.numInputs == 2 && data.numOutputs == 1);
        assert(data.inputs[0].channels == 1 && data.outputs[0].channels == 1);
        assert(data.inputs[1].channels == 2 && data.inputs[1].samples);
        assert(data.context && data.context->samples == frames);
        auto* out = data.outputs[0].samples[0];
        out[0] = 1;
        if (frames) return no;
        for (int i = 0; i < data.frames; ++i) out[i] = data.inputs[0].samples[0][i];
        frames += data.frames;
        return ok;
    }
    uint32_t getTailSamples() override { return 0; }
};

struct FactoryImpl final : Borrowed<Factory> {
    Result getFactoryInfo(FactoryInfo*) override { return no; }
    int32_t countClasses() override { return 2; }
    Result getClassInfo(int32_t index, ClassInfo* info) override {
        *info = {index ? monoFx : synth, 1, "Audio Module Class", "VST3 lifecycle"};
        return ok;
    }
    Result createInstance(const char* cid, const char* id, void** ptr) override {
        assert(live == 0 && Component::iid.is(id));
        *ptr = static_cast<Component*>(new Fault(synth.is(cid)));
        return ok;
    }
};
} // namespace

#ifdef _WIN32
#define EXPORT_VST3 extern "C" __declspec(dllexport)
#else
#define EXPORT_VST3 extern "C"
#endif
EXPORT_VST3 bool InitDll() { assert(!loaded); loaded = true; return true; }
EXPORT_VST3 bool ExitDll() { assert(loaded && !live); loaded = false; return true; }
EXPORT_VST3 vst3::Factory* GetPluginFactory() {
    assert(loaded);
    static FactoryImpl factory;
    return &factory;
}
