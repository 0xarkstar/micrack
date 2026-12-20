#pragma once

#include "vst3_abi.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace vst3 {
enum class Error { ok, load, entry, invalid, format };
using Path = std::filesystem::path;

inline bool matches(const Path& path) {
    auto ext = path.extension().native();
    return ext.size() == 5 && ext[0] == '.' && (ext[1] == 'v' || ext[1] == 'V') &&
        (ext[2] == 's' || ext[2] == 'S') && (ext[3] == 't' || ext[3] == 'T') && ext[4] == '3';
}

inline Path binary(const Path& path) {
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec))
        return path / "Contents" / "x86_64-win" / path.filename();
    return path;
}

// Only used during component/controller initialization on the UI thread.
class State final : public Borrowed<Stream> {
    std::vector<char> bytes;
    int64_t pos = 0;
public:
    Result read(void* dst, int32_t n, int32_t* done) override {
        if (done) *done = 0;
        if (!dst || n < 0 || pos >= int64_t(bytes.size())) return no;
        n = std::min<int64_t>(n, bytes.size() - pos);
        std::memcpy(dst, bytes.data() + pos, n);
        pos += n;
        if (done) *done = n;
        return ok;
    }
    Result write(void* src, int32_t n, int32_t* done) override {
        if (done) *done = 0;
        if (!src || n < 0 || pos > INT64_MAX - n) return no;
        if (pos + n > int64_t(bytes.size())) bytes.resize(pos + n);
        if (n) std::memcpy(bytes.data() + pos, src, n);
        pos += n;
        if (done) *done = n;
        return ok;
    }
    Result seek(int64_t offset, int32_t mode, int64_t* result) override {
        if (mode < 0 || mode > 2) return no;
        int64_t base = mode == 0 ? 0 : mode == 1 ? pos : int64_t(bytes.size());
        if (offset < -base || offset > INT64_MAX - base) return no;
        pos = base + offset;
        if (result) *result = pos;
        return ok;
    }
    Result tell(int64_t* result) override {
        if (!result) return no;
        *result = pos;
        return ok;
    }
};

// Private messages between separate controllers and processors belong on the UI thread.
inline thread_local bool inProcess = false;
class HostMessage final : public Message, public Attributes {
    using Bytes = std::vector<uint8_t>;
    using Value = std::variant<int64_t, double, std::u16string, Bytes>;
    std::map<std::string, Value, std::less<>> data;
    std::string message;
    std::atomic<uint32_t> refs{1};
    template<class T> const T* find(const char* key) const {
        if (!key) return nullptr;
        auto it = data.find(key);
        return it == data.end() ? nullptr : std::get_if<T>(&it->second);
    }
public:
    Result queryInterface(const char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        if (Unknown::iid.is(id) || Message::iid.is(id)) *ptr = static_cast<Message*>(this);
        else if (Attributes::iid.is(id)) *ptr = static_cast<Attributes*>(this);
        else return noInterface;
        addRef();
        return ok;
    }
    uint32_t addRef() override { return ++refs; }
    uint32_t release() override {
        auto count = --refs;
        if (!count) delete this;
        return count;
    }
    const char* getMessageID() override { return message.c_str(); }
    void setMessageID(const char* id) override { if (!inProcess) message = id ? id : ""; }
    Attributes* getAttributes() override { return this; }
    Result setInt(const char* key, int64_t x) override {
        if (!key || inProcess) return no;
        data[key] = x;
        return ok;
    }
    Result getInt(const char* key, int64_t& x) override {
        auto* v = find<int64_t>(key);
        if (!v) return no;
        x = *v;
        return ok;
    }
    Result setFloat(const char* key, double x) override {
        if (!key || inProcess) return no;
        data[key] = x;
        return ok;
    }
    Result getFloat(const char* key, double& x) override {
        auto* v = find<double>(key);
        if (!v) return no;
        x = *v;
        return ok;
    }
    Result setString(const char* key, const char16_t* x) override {
        if (!key || !x || inProcess) return no;
        data[key] = std::u16string(x);
        return ok;
    }
    Result getString(const char* key, char16_t* dst, uint32_t bytes) override {
        auto* v = find<std::u16string>(key);
        if (!v || !dst || bytes < sizeof(char16_t)) return no;
        auto n = std::min(v->size(), bytes / sizeof(char16_t) - 1);
        std::copy_n(v->data(), n, dst);
        dst[n] = 0;
        return ok;
    }
    Result setBinary(const char* key, const void* src, uint32_t n) override {
        if (!key || !src || inProcess) return no;
        auto* v = static_cast<const uint8_t*>(src);
        data[key] = Bytes(v, v + n);
        return ok;
    }
    Result getBinary(const char* key, const void*& src, uint32_t& n) override {
        auto* v = find<Bytes>(key);
        if (!v) return no;
        src = v->data();
        n = static_cast<uint32_t>(v->size());
        return ok;
    }
};

struct Host final : Borrowed<HostApplication> {
    Result getName(Text name) override {
        if (!name) return no;
        std::copy_n(u"MicRack", 8, name);
        return ok;
    }
    Result createInstance(char* cid, char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        if (inProcess || (!Message::iid.is(cid) && !Attributes::iid.is(cid))) return noInterface;
        auto* msg = new HostMessage;
        auto result = msg->queryInterface(id, ptr);
        msg->release();
        return result;
    }
};

// The factory and every interface obtained from it must be released before ExitDll.
class Module {
#ifdef _WIN32
    HMODULE handle = nullptr;
    auto symbol(const char* name) { return GetProcAddress(handle, name); }
#else
    void* handle = nullptr;
    auto symbol(const char* name) { return dlsym(handle, name); }
#endif
    using Entry = bool (*)();
    Entry exitDll = nullptr;
public:
    Factory* factory = nullptr;
    Module() = default;
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;
    ~Module() {
        if (factory) factory->release();
        if (exitDll) exitDll();
#ifdef _WIN32
        if (handle) FreeLibrary(handle);
#else
        if (handle) dlclose(handle);
#endif
    }

    Error open(const Path& path) {
#ifdef _WIN32
        handle = LoadLibraryExW(path.c_str(), nullptr,
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#else
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        if (!handle) return Error::load;
        auto getFactory = reinterpret_cast<Factory* (*)()>(symbol("GetPluginFactory"));
        if (!getFactory) return Error::entry;
        auto init = reinterpret_cast<Entry>(symbol("InitDll"));
        if (init && !init()) return Error::invalid;
        exitDll = reinterpret_cast<Entry>(symbol("ExitDll"));
        factory = getFactory();
        return factory ? Error::ok : Error::invalid;
    }

    template<class Interface>
    Interface* create(const ID& cid) {
        void* ptr = nullptr;
        return factory->createInstance(cid.data, Interface::iid.data, &ptr) == ok
            ? static_cast<Interface*>(ptr) : nullptr;
    }
};

// Coalesce UI edits by parameter. The audio thread consumes the latest value
// at sample zero of the next block without calling any controller methods.
struct Edit final : Borrowed<ParamQueue> {
    static_assert(std::atomic<double>::is_always_lock_free);
    ParamID id = UINT32_MAX;
    std::atomic<double> pending{-1};
    double value = 0;
    ParamID getParameterId() override { return id; }
    int32_t getPointCount() override { return 1; }
    Result getPoint(int32_t index, int32_t& offset, double& result) override {
        if (index) return no;
        offset = 0;
        result = value;
        return ok;
    }
    Result addPoint(int32_t, double, int32_t&) override { return no; }
};

class Parameters final : public Borrowed<Changes> {
    std::vector<Edit*> active;
    int32_t used = 0;
    std::atomic<bool> dirty{false};
public:
    std::vector<Edit> edits;
    std::vector<int32_t> visible;
    void setup(Controller* controller) {
        int32_t n = controller->getParameterCount();
        if (n <= 0) return;
        edits = std::vector<Edit>(n);
        active.resize(n);
        for (int32_t i = 0; i < n; ++i) {
            ParameterInfo info{};
            if (controller->getParameterInfo(i, info) != ok) continue;
            edits[i].id = info.id;
            if (!(info.flags & (readOnly | hidden))) visible.push_back(i);
        }
    }
    void submit(Edit& edit, double value) {
        edit.pending = std::clamp(value, 0., 1.);
        dirty = true;
    }
    void collect() {
        used = 0;
        if (!dirty.exchange(false)) return;
        for (auto& edit : edits) {
            if (edit.pending.load(std::memory_order_relaxed) < 0) continue;
            edit.value = edit.pending.exchange(-1, std::memory_order_relaxed);
            active[used++] = &edit;
        }
    }
    int32_t getParameterCount() override { return used; }
    ParamQueue* getParameterData(int32_t n) override {
        return n >= 0 && n < used ? active[n] : nullptr;
    }
    ParamQueue* addParameterData(const ParamID&, int32_t&) override { return nullptr; }
};

// Preserve bus indices, including disabled sidechains. The VST contract
// requires a channel pointer array even for inactive buses.
struct Buses {
    std::vector<Buffers> buffers;
    std::vector<std::vector<float*>> disabled;
    int32_t count() const { return static_cast<int32_t>(buffers.size()); }
    bool setup(Component* component, int32_t direction) {
        int32_t n = component->getBusCount(audio, direction);
        if (n < 1) return false;
        buffers.resize(n);
        disabled.resize(n);
        for (int32_t i = 0; i < n; ++i) {
            BusInfo info{};
            if (component->getBusInfo(audio, direction, i, info) != ok || info.channels < 0) return false;
            if (i == 0 && (info.busType != mainBus || info.channels < 1 || info.channels > 2)) return false;
            if (component->activateBus(audio, direction, i, i == 0) != ok && i == 0) return false;
            if (i) disabled[i].resize(info.channels, nullptr);
            buffers[i] = {info.channels, 0, disabled[i].data()};
        }
        return true;
    }
};

class Effect final : public Borrowed<Handler> {
    // A shared factory can retain the host context across instances.
    inline static Host host;
    Module module;
    Component* component = nullptr;
    Processor* processor = nullptr;
    Controller* controller = nullptr;
    Connection *source = nullptr, *target = nullptr;
    bool initialized = false, separate = false, active = false;
    Buses ins, outs;
    Parameters params;
    Context context{};

    void unloadClass() {
        activate(false);
        if (controller) controller->setComponentHandler(nullptr);
        if (source && target) {
            source->disconnect(target);
            target->disconnect(source);
        }
        if (source) source->release();
        if (target) target->release();
        if (separate) controller->terminate();
        if (controller) controller->release();
        if (processor) processor->release();
        if (initialized) component->terminate();
        if (component) component->release();
        controller = nullptr;
        component = nullptr;
        processor = nullptr;
        source = target = nullptr;
        initialized = separate = false;
    }

    void setupController(const ID* cid) {
        controller = query<Controller>(component);
        if (!controller && cid) {
            controller = module.create<Controller>(*cid);
            if (!controller) return;
            if (controller->initialize(&host) != ok) {
                controller->release();
                controller = nullptr;
                return;
            }
            separate = true;
        }
        if (!controller) return;
        controller->setComponentHandler(this);
        if (separate) {
            source = query<Connection>(component);
            target = query<Connection>(controller);
            if (source && target) {
                source->connect(target);
                target->connect(source);
            }
            State state;
            if (component->getState(&state) == ok) {
                state.seek(0, 0, nullptr);
                controller->setComponentState(&state);
            }
        }
    }

    Error loadClass(const ID& cid, int rate, int block) {
        component = module.create<Component>(cid);
        if (!component) return Error::invalid;
        ID controllerId;
        bool hasId = component->getControllerClassId(controllerId.data) == ok;
        if (component->initialize(&host) != ok) return Error::invalid;
        initialized = true;
        processor = query<Processor>(component);
        if (!processor || processor->canProcessSampleSize(sample32) != ok) return Error::format;
        int32_t ni = component->getBusCount(audio, input), noOut = component->getBusCount(audio, output);
        if (ni < 1 || noOut < 1) return Error::format;
        setupController(hasId ? &controllerId : nullptr);

        std::vector<Arrangement> inputs(ni, stereo), outputs(noOut, stereo);
        for (int32_t i = 1; i < ni; ++i) processor->getBusArrangement(input, i, inputs[i]);
        for (int32_t i = 1; i < noOut; ++i) processor->getBusArrangement(output, i, outputs[i]);
        // A processor may decline stereo and keep its own arrangement, e.g. mono.
        processor->setBusArrangements(inputs.data(), ni, outputs.data(), noOut);
        Setup setup{realtime, sample32, block, double(rate)};
        if (processor->setupProcessing(setup) != ok ||
            !ins.setup(component, input) || !outs.setup(component, output)) return Error::format;
        if (controller) params.setup(controller);
        context.state = (1 << 1) | (1 << 17); // playing, continuous sample counter valid
        context.sampleRate = rate;
        return Error::ok;
    }

    Edit& parameter(int index) { return params.edits[params.visible[index]]; }
    Result beginEdit(ParamID) override { return ok; }
    Result endEdit(ParamID) override { return ok; }
    Result performEdit(ParamID id, double value) override {
        if (!std::isfinite(value)) return no;
        for (auto& edit : params.edits) {
            if (edit.id != id) continue;
            params.submit(edit, value);
            return ok;
        }
        return no;
    }
    Result restartComponent(int32_t flags) override {
        if (!(flags & valuesChanged) || !controller || inProcess) return notImplemented;
        for (int i = 0; i < count(); ++i) performEdit(parameter(i).id, get(i));
        return ok;
    }

public:
    std::atomic<bool> failed{false};
    uint32_t latencySamples() const { return processor ? processor->getLatencySamples() : 0; }
    ~Effect() { unloadClass(); }
    Error load(const Path& path, int rate, int block) {
        auto status = module.open(binary(path));
        if (status != Error::ok) return status;
        if (auto* extended = query<Factory3>(module.factory)) {
            extended->setHostContext(&host);
            extended->release();
        }
        status = Error::invalid;
        int32_t n = module.factory->countClasses();
        for (int32_t i = 0; i < n; ++i) {
            ClassInfo info{};
            if (module.factory->getClassInfo(i, &info) != ok ||
                std::strncmp(info.category, audioClass, sizeof(info.category)) != 0) continue;
            status = loadClass(info.cid, rate, block);
            if (status == Error::ok) { classId = info.cid; return status; }
            unloadClass();
        }
        return status;
    }

    ID classId{};
    View* createView() {
        auto* view = controller ? controller->createView("editor") : nullptr;
        if (view && view->isPlatformTypeSupported("HWND") != ok) {
            view->release();
            return nullptr;
        }
        return view;
    }
    int count() const { return static_cast<int>(params.visible.size()); }
    double get(int index) { return controller->getParamNormalized(parameter(index).id); }
    void set(int index, double value) {
        if (!std::isfinite(value)) return;
        auto& edit = parameter(index);
        if (controller->setParamNormalized(edit.id, std::clamp(value, 0., 1.)) != ok) return;
        double actual = get(index);
        if (std::isfinite(actual)) params.submit(edit, actual);
    }
    std::u16string label(int index, bool unit) {
        ParameterInfo info{};
        if (controller->getParameterInfo(params.visible[index], info) != ok) return {};
        info.title[127] = info.units[127] = 0;
        return unit ? info.units : info.title;
    }
    std::u16string display(int index) {
        Text text{};
        if (controller->getParamStringByValue(parameter(index).id, get(index), text) != ok) return {};
        text[127] = 0;
        return text;
    }
    void activate(bool enable) {
        if (active == enable) return;
        if (enable) {
            failed = true;
            if (component->setActive(true) != ok) return;
            Result result = processor->setProcessing(true);
            if (result != ok && result != notImplemented) {
                component->setActive(false);
                return;
            }
            context.samples = context.continuous = 0;
            failed = false;
        } else {
            processor->setProcessing(false);
            component->setActive(false);
        }
        active = enable;
    }
    void setProcessing(bool enable) {
        if (active && processor->setProcessing(enable) != ok) failed = true;
    }
    void run(float** in, float** out, int n) {
        std::fill_n(out[0], n, 0.f);
        std::fill_n(out[1], n, 0.f);
        if (!active || failed) return;
        if (ins.buffers[0].channels == 1)
            for (int i = 0; i < n; ++i) in[0][i] = (in[0][i] + in[1][i]) * 0.5f;
        ins.buffers[0].samples = in;
        outs.buffers[0].samples = out;
        outs.buffers[0].silence = 0;
        params.collect();
        Data data{realtime, sample32, n, ins.count(), outs.count(), ins.buffers.data(),
                  outs.buffers.data(), &params, nullptr, nullptr, nullptr, &context};
        inProcess = true;
        auto status = processor->process(data);
        inProcess = false;
        context.samples += n;
        context.continuous += n;
        if (status != ok) {
            failed = true;
            std::fill_n(out[0], n, 0.f);
            std::fill_n(out[1], n, 0.f);
            return;
        }
        if (outs.buffers[0].channels == 1) std::copy_n(out[0], n, out[1]);
    }
};
} // namespace vst3
