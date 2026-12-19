#include "vst3_abi.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>

namespace {
using namespace vst3;
constexpr ID processorId{0x982F5192, 0xE294471F, 0xACA33BA6, 0xE544FBC1};
constexpr ID controllerId{0x285401DA, 0x84E84D9B, 0xB8C500D2, 0x15BA7112};
constexpr ParamID volume = 0x100;
constexpr double initial = 0.25; // normalized 0..1 corresponds to 0..200%

template<class Derived, class Interface>
struct Instance : Interface {
    std::atomic<uint32_t> refs{1};
    Result queryInterface(const char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        if (Interface::iid.is(id) || Unknown::iid.is(id) || Base::iid.is(id))
            *ptr = static_cast<Interface*>(this);
        else if constexpr (std::is_same_v<Interface, Component>) {
            if (Processor::iid.is(id))
                *ptr = static_cast<Processor*>(static_cast<Derived*>(this));
        }
        if (!*ptr) return noInterface;
        addRef();
        return ok;
    }
    uint32_t addRef() override { return ++refs; }
    uint32_t release() override {
        auto count = --refs;
        if (!count) delete static_cast<Derived*>(this);
        return count;
    }
    Result initialize(Unknown* context) override {
        auto* app = query<HostApplication>(context);
        if (!app) return no;
        app->release();
        return ok;
    }
    Result terminate() override { return ok; }
};

bool readGain(Stream* stream, double& value) {
    int32_t bytes = 0;
    return stream && stream->read(&value, sizeof(value), &bytes) == ok && bytes == sizeof(value) &&
        std::isfinite(value) && value >= 0 && value <= 1;
}

class Gain final : public Instance<Gain, Component>, public Processor {
    std::atomic<double> gain{initial};
    Arrangement arrangement = stereo;
    bool buses[2]{}, active = false, running = false;
    int32_t maxFrames = 0;
    int channels() const { return arrangement == mono ? 1 : 2; }
public:
    Result queryInterface(const char* id, void** ptr) override { return Instance::queryInterface(id, ptr); }
    uint32_t addRef() override { return Instance::addRef(); }
    uint32_t release() override { return Instance::release(); }
    Result getControllerClassId(char* id) override {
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
        if (state && !maxFrames) return no;
        active = state;
        if (!active) running = false;
        return ok;
    }
    Result setState(Stream* stream) override {
        double value;
        if (!readGain(stream, value)) return no;
        gain = value;
        return ok;
    }
    Result getState(Stream* stream) override {
        double value = gain;
        int32_t written = 0;
        return stream && stream->write(&value, sizeof(value), &written) == ok &&
            written == sizeof(value) ? ok : no;
    }
    Result setBusArrangements(Arrangement* in, int32_t ni, Arrangement* out, int32_t noOut) override {
        if (ni != 1 || noOut != 1 || !in || !out || *in != *out || (*in != mono && *in != stereo))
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
    uint32_t getLatencySamples() override { return 0; }
    Result setupProcessing(Setup& setup) override {
        if (setup.sampleRate <= 0 || setup.block <= 0 || setup.precision != sample32 || active) return no;
        maxFrames = setup.block;
        return ok;
    }
    Result setProcessing(uint8_t enabled) override {
        if (!active) return no;
        running = enabled;
        return ok;
    }
    Result process(Data& data) override {
        if (!running || data.frames < 0 || data.frames > maxFrames || data.precision != sample32) return no;
        double value = gain;
        ParamQueue* automation = nullptr;
        if (Changes* changes = data.inChanges) {
            for (int i = 0; i < changes->getParameterCount(); ++i) {
                auto* queue = changes->getParameterData(i);
                if (queue && queue->getParameterId() == volume) automation = queue;
            }
        }
        auto scale = [&](int start, int end) {
            for (int c = 0; c < channels(); ++c) {
                auto* in = data.inputs[0].samples[c];
                auto* out = data.outputs[0].samples[c];
                for (int i = start; i < end; ++i) out[i] = in[i] * static_cast<float>(2 * value);
            }
        };
        if (data.frames && (data.numInputs != 1 || data.numOutputs != 1 ||
            !buses[input] || !buses[output] || data.inputs[0].channels != channels() ||
            data.outputs[0].channels != channels())) return no;
        int start = 0;
        if (automation) {
            for (int i = 0; i < automation->getPointCount(); ++i) {
                double next;
                int32_t offset;
                if (automation->getPoint(i, offset, next) != ok || !std::isfinite(next)) continue;
                offset = std::clamp(offset, start, data.frames);
                if (start < offset) scale(start, offset);
                start = offset;
                value = std::clamp(next, 0., 1.);
            }
            gain = value;
        }
        if (start < data.frames) scale(start, data.frames);
        if (data.frames) data.outputs[0].silence = data.inputs[0].silence;
        return ok;
    }
    uint32_t getTailSamples() override { return 0; }
};

class GainController final : public Instance<GainController, Controller> {
    double value = initial;
public:
    Result setComponentState(Stream* stream) override {
        double next;
        if (!readGain(stream, next)) return no;
        value = next;
        return ok;
    }
    Result setState(Stream*) override { return notImplemented; }
    Result getState(Stream*) override { return notImplemented; }
    int32_t getParameterCount() override { return 1; }
    Result getParameterInfo(int32_t index, ParameterInfo& info) override {
        if (index) return no;
        info = {volume, u"마이크 음량", u"음량", u"%", 0, initial, 0, 1};
        return ok;
    }
    Result getParamStringByValue(ParamID id, double v, Text text) override {
        if (id != volume || !text) return no;
        char line[32]{};
        std::snprintf(line, sizeof(line), "%.1f", v * 200.);
        std::copy_n(line, std::strlen(line) + 1, text);
        return ok;
    }
    Result getParamValueByString(ParamID id, char16_t* text, double& v) override {
        if (id != volume || !text) return no;
        char line[32]{};
        for (size_t i = 0; i < sizeof(line) - 1 && text[i]; ++i) line[i] = char(text[i]);
        double plain;
        if (std::sscanf(line, "%lf", &plain) != 1 || !(plain >= 0 && plain <= 200)) return no;
        v = plain / 200.;
        return ok;
    }
    double normalizedParamToPlain(ParamID, double v) override { return v * 200.; }
    double plainParamToNormalized(ParamID, double v) override { return v / 200.; }
    double getParamNormalized(ParamID id) override { return id == volume ? value : 0; }
    Result setParamNormalized(ParamID id, double v) override {
        if (id != volume || !std::isfinite(v)) return no;
        value = std::clamp(v, 0., 1.);
        return ok;
    }
    Result setComponentHandler(Handler*) override { return ok; }
    View* createView(const char*) override { return nullptr; }
};

struct GainFactory final : Borrowed<Factory> {
    Result getFactoryInfo(FactoryInfo* info) override {
        if (!info) return no;
        *info = {"MicRack", "", "", 0};
        return ok;
    }
    int32_t countClasses() override { return 2; }
    Result getClassInfo(int32_t index, ClassInfo* info) override {
        if (!info || index < 0 || index >= countClasses()) return no;
        if (index == 0) {
            *info = {processorId, INT32_MAX, "Audio Module Class", "MicRack Gain"};
        } else {
            *info = {controllerId, INT32_MAX, "Component Controller Class", "MicRack Gain Controller"};
        }
        return ok;
    }
    Result createInstance(const char* cid, const char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        Unknown* object;
        if (processorId.is(cid)) object = static_cast<Component*>(new Gain);
        else if (controllerId.is(cid)) object = new GainController;
        else return noInterface;
        Result result = object->queryInterface(id, ptr);
        object->release();
        return result;
    }
};
} // namespace

#ifdef _WIN32
#define EXPORT_VST3 extern "C" __declspec(dllexport)
#else
#define EXPORT_VST3 extern "C" __attribute__((visibility("default")))
#endif
EXPORT_VST3 bool InitDll() { return true; }
EXPORT_VST3 bool ExitDll() { return true; }
EXPORT_VST3 vst3::Factory* GetPluginFactory() {
    static GainFactory factory;
    return &factory;
}
