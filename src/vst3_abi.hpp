#pragma once

// Minimal 64-bit VST 3 interface declarations adapted from
// https://github.com/steinbergmedia/vst3_pluginterfaces (base, vst and gui).
/*
MIT License

Copyright (c) 2026, Steinberg Media Technologies GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vst3 {
using Result = int32_t;
using Text = char16_t[128];
using ParamID = uint32_t;
using Arrangement = uint64_t;
constexpr Result ok = 0, no = 1;
#ifdef _WIN32
constexpr Result noInterface = static_cast<Result>(0x80004002u);
constexpr Result notImplemented = static_cast<Result>(0x80004001u);
#else
constexpr Result noInterface = -1, notImplemented = 3;
#endif

// Windows FUIDs use COM GUID byte order for the first three fields.
struct ID {
    char data[16]{};
    constexpr ID() = default;
    constexpr ID(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        for (int i = 0; i < 4; ++i) {
#ifdef _WIN32
            data[3-i] = char(a >> (24-i*8));
            data[4+(i^1)] = char(b >> (24-i*8));
#else
            data[i] = char(a >> (24-i*8));
            data[i+4] = char(b >> (24-i*8));
#endif
            data[i+8] = char(c >> (24-i*8));
            data[i+12] = char(d >> (24-i*8));
        }
    }
    bool is(const char* other) const { return other && std::memcmp(data, other, 16) == 0; }
};

// No virtual destructors. Slot order is the COM-like VST binary contract.
// x64 Windows uses the same calling convention for __stdcall and member calls.
struct Unknown {
    static constexpr ID iid{0, 0, 0xC0000000, 0x00000046};
    virtual Result queryInterface(const char*, void**) = 0;
    virtual uint32_t addRef() = 0;
    virtual uint32_t release() = 0;
};

struct FactoryInfo { char vendor[64], url[256], email[128]; int32_t flags; };
struct ClassInfo { ID cid; int32_t cardinality; char category[32], name[64]; };
constexpr char audioClass[] = "Audio Module Class";

struct Factory : Unknown {
    static constexpr ID iid{0x7A4D811C, 0x52114A1F, 0xAED9D2EE, 0x0B43BF9F};
    virtual Result getFactoryInfo(FactoryInfo*) = 0;
    virtual int32_t countClasses() = 0;
    virtual Result getClassInfo(int32_t, ClassInfo*) = 0;
    virtual Result createInstance(const char*, const char*, void**) = 0;
};

struct Factory3 : Factory {
    static constexpr ID iid{0x4555A2AB, 0xC1234E57, 0x9B122910, 0x36878931};
    virtual Result getClassInfo2(int32_t, struct ClassInfo2*) = 0;
    virtual Result getClassInfoUnicode(int32_t, struct ClassInfoW*) = 0;
    virtual Result setHostContext(Unknown*) = 0;
};

struct HostApplication : Unknown {
    static constexpr ID iid{0x58E595CC, 0xDB2D4969, 0x8B6AAF8C, 0x36A664E5};
    virtual Result getName(Text) = 0;
    virtual Result createInstance(char*, char*, void**) = 0;
};

struct Stream : Unknown {
    static constexpr ID iid{0xC3BF6EA2, 0x30994752, 0x9B6BF990, 0x1EE33E9B};
    virtual Result read(void*, int32_t, int32_t*) = 0;
    virtual Result write(void*, int32_t, int32_t*) = 0;
    virtual Result seek(int64_t, int32_t, int64_t*) = 0;
    virtual Result tell(int64_t*) = 0;
};

struct Attributes : Unknown {
    static constexpr ID iid{0x1E5F0AEB, 0xCC7F4533, 0xA2544011, 0x38AD5EE4};
    virtual Result setInt(const char*, int64_t) = 0;
    virtual Result getInt(const char*, int64_t&) = 0;
    virtual Result setFloat(const char*, double) = 0;
    virtual Result getFloat(const char*, double&) = 0;
    virtual Result setString(const char*, const char16_t*) = 0;
    virtual Result getString(const char*, char16_t*, uint32_t) = 0;
    virtual Result setBinary(const char*, const void*, uint32_t) = 0;
    virtual Result getBinary(const char*, const void*&, uint32_t&) = 0;
};
struct Message : Unknown {
    static constexpr ID iid{0x936F033B, 0xC6C047DB, 0xBB0882F8, 0x13C1E613};
    virtual const char* getMessageID() = 0;
    virtual void setMessageID(const char*) = 0;
    virtual Attributes* getAttributes() = 0;
};

struct Connection : Unknown {
    static constexpr ID iid{0x70A4156F, 0x6E6E4026, 0x989148BF, 0xAA60D8D1};
    virtual Result connect(Connection*) = 0;
    virtual Result disconnect(Connection*) = 0;
    virtual Result notify(Message*) = 0;
};

struct Base : Unknown {
    static constexpr ID iid{0x22888DDB, 0x156E45AE, 0x8358B348, 0x08190625};
    virtual Result initialize(Unknown*) = 0;
    virtual Result terminate() = 0;
};

struct BusInfo {
    int32_t type, direction, channels;
    Text name;
    int32_t busType;
    uint32_t flags;
};
struct Routing { int32_t type, index, channel; };
constexpr int32_t audio = 0, input = 0, output = 1, mainBus = 0;
constexpr Arrangement mono = 1 << 19, stereo = 3;

struct Component : Base {
    static constexpr ID iid{0xE831FF31, 0xF2D54301, 0x928EBBEE, 0x25697802};
    virtual Result getControllerClassId(char*) = 0;
    virtual Result setIoMode(int32_t) = 0;
    virtual int32_t getBusCount(int32_t, int32_t) = 0;
    virtual Result getBusInfo(int32_t, int32_t, int32_t, BusInfo&) = 0;
    virtual Result getRoutingInfo(Routing&, Routing&) = 0;
    virtual Result activateBus(int32_t, int32_t, int32_t, uint8_t) = 0;
    virtual Result setActive(uint8_t) = 0;
    virtual Result setState(Stream*) = 0;
    virtual Result getState(Stream*) = 0;
};

struct ParamQueue : Unknown {
    static constexpr ID iid{0x01263A18, 0xED074F6F, 0x98C9D356, 0x4686F9BA};
    virtual ParamID getParameterId() = 0;
    virtual int32_t getPointCount() = 0;
    virtual Result getPoint(int32_t, int32_t&, double&) = 0;
    virtual Result addPoint(int32_t, double, int32_t&) = 0;
};

struct Changes : Unknown {
    static constexpr ID iid{0xA4779663, 0x0BB64A56, 0xB44384A8, 0x466FEB9D};
    virtual int32_t getParameterCount() = 0;
    virtual ParamQueue* getParameterData(int32_t) = 0;
    virtual ParamQueue* addParameterData(const ParamID&, int32_t&) = 0;
};

struct Context {
    uint32_t state;
    double sampleRate;
    int64_t samples, systemTime, continuous;
    double beats, bar, cycleStart, cycleEnd, tempo;
    int32_t numerator, denominator;
    struct { uint8_t key, root; int16_t mask; } chord;
    int32_t smpte;
    uint32_t fps, fpsFlags;
    int32_t nextClock;
};
struct Setup { int32_t mode, precision, block; double sampleRate; };
struct Buffers { int32_t channels; uint64_t silence; float** samples; };
struct Data {
    int32_t mode, precision, frames, numInputs, numOutputs;
    Buffers *inputs, *outputs;
    Changes *inChanges, *outChanges;
    struct Events *inEvents, *outEvents;
    Context* context;
};
constexpr int32_t realtime = 0, sample32 = 0;
struct Processor : Unknown {
    static constexpr ID iid{0x42043F99, 0xB7DA453C, 0xA569E79D, 0x9AAEC33D};
    virtual Result setBusArrangements(Arrangement*, int32_t, Arrangement*, int32_t) = 0;
    virtual Result getBusArrangement(int32_t, int32_t, Arrangement&) = 0;
    virtual Result canProcessSampleSize(int32_t) = 0;
    virtual uint32_t getLatencySamples() = 0;
    virtual Result setupProcessing(Setup&) = 0;
    virtual Result setProcessing(uint8_t) = 0;
    virtual Result process(Data&) = 0;
    virtual uint32_t getTailSamples() = 0;
};

struct Handler : Unknown {
    static constexpr ID iid{0x93A0BEA3, 0x0BD045DB, 0x8E890B0C, 0xC1E46AC6};
    virtual Result beginEdit(ParamID) = 0;
    virtual Result performEdit(ParamID, double) = 0;
    virtual Result endEdit(ParamID) = 0;
    virtual Result restartComponent(int32_t) = 0;
};

struct Rect { int32_t left, top, right, bottom; };
struct Frame : Unknown {
    static constexpr ID iid{0x367FAF01, 0xAFA94693, 0x8D4DA2A0, 0xED0882A3};
    virtual Result resizeView(struct View*, Rect*) = 0;
};
struct View : Unknown {
    static constexpr ID iid{0x5BC32507, 0xD06049EA, 0xA6151B52, 0x2B755B29};
    virtual Result isPlatformTypeSupported(const char*) = 0;
    virtual Result attached(void*, const char*) = 0;
    virtual Result removed() = 0;
    virtual Result onWheel(float) = 0;
    virtual Result onKeyDown(char16_t, int16_t, int16_t) = 0;
    virtual Result onKeyUp(char16_t, int16_t, int16_t) = 0;
    virtual Result getSize(Rect*) = 0;
    virtual Result onSize(Rect*) = 0;
    virtual Result onFocus(uint8_t) = 0;
    virtual Result setFrame(Frame*) = 0;
    virtual Result canResize() = 0;
    virtual Result checkSizeConstraint(Rect*) = 0;
};

struct ParameterInfo {
    ParamID id;
    Text title, shortTitle, units;
    int32_t steps;
    double defaultValue;
    int32_t unitId, flags;
};
constexpr int32_t readOnly = 1 << 1, hidden = 1 << 4, valuesChanged = 1 << 2;
struct Controller : Base {
    static constexpr ID iid{0xDCD7BBE3, 0x7742448D, 0xA874AACC, 0x979C759E};
    virtual Result setComponentState(Stream*) = 0;
    virtual Result setState(Stream*) = 0;
    virtual Result getState(Stream*) = 0;
    virtual int32_t getParameterCount() = 0;
    virtual Result getParameterInfo(int32_t, ParameterInfo&) = 0;
    virtual Result getParamStringByValue(ParamID, double, Text) = 0;
    virtual Result getParamValueByString(ParamID, char16_t*, double&) = 0;
    virtual double normalizedParamToPlain(ParamID, double) = 0;
    virtual double plainParamToNormalized(ParamID, double) = 0;
    virtual double getParamNormalized(ParamID) = 0;
    virtual Result setParamNormalized(ParamID, double) = 0;
    virtual Result setComponentHandler(Handler*) = 0;
    virtual View* createView(const char*) = 0;
};

static_assert(sizeof(ID) == 16 && sizeof(ClassInfo) == 116 && sizeof(BusInfo) == 276);
static_assert(sizeof(ParameterInfo) == 792 && offsetof(ParameterInfo, defaultValue) == 776);
static_assert(sizeof(Setup) == 24 && sizeof(Buffers) == 24 && sizeof(Context) == 112);
static_assert(sizeof(Data) == 80 && offsetof(Data, inputs) == 24 && offsetof(Data, context) == 72);

template<class Interface>
Interface* query(Unknown* from) {
    void* ptr = nullptr;
    return from && from->queryInterface(Interface::iid.data, &ptr) == ok
        ? static_cast<Interface*>(ptr) : nullptr;
}

// The owner retains these callbacks for the entire host or process-call lifetime.
template<class Interface>
struct Borrowed : Interface {
    Result queryInterface(const char* id, void** ptr) override {
        if (!ptr) return no;
        *ptr = nullptr;
        if (!Unknown::iid.is(id) && !Interface::iid.is(id)) return noInterface;
        *ptr = static_cast<Interface*>(this);
        this->addRef();
        return ok;
    }
    uint32_t addRef() override { return 1; }
    uint32_t release() override { return 1; }
};
} // namespace vst3
