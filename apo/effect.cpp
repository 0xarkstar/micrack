#include "abi.hpp"
#include "receiver.hpp"
#include <atomic>
#include <cstring>
#include <cwchar>
#include <new>

namespace {
using namespace micapo::abi;

constexpr APO_REG_PROPERTIES registration{
    captureId, decltype(APO_REG_PROPERTIES::Flags)(0x0f), // APO_FLAG_DEFAULT | APO_FLAG_INPLACE
    L"MicRack Capture", L"Copyright (c) 2026 MicRack contributors",
    1, 0, 1, 1, 1, 1, 0xffffffffu, 1, {objectId}
};

std::atomic<unsigned> objects{0}, serverLocks{0};
static_assert(std::atomic<bool>::is_always_lock_free);

bool readEndpoint(IPropertyStore* store, GUID& endpoint) {
    if (!store) return false;
    PROPVARIANT v{};
    bool ok = SUCCEEDED(store->GetValue(PKEY_AudioEndpoint_GUID, &v)) &&
              v.vt == VT_LPWSTR && v.pwszVal && v.pwszVal[0] == L'{' &&
              std::wcslen(v.pwszVal) == 38 && v.pwszVal[37] == L'}' &&
              SUCCEEDED(IIDFromString(v.pwszVal, &endpoint)) && endpoint != GUID_NULL;
    PropVariantClear(&v);
    return ok;
}

bool readFormat(IAudioMediaType* type, UNCOMPRESSEDAUDIOFORMAT& f) {
    return type && type->GetUncompressedAudioFormat(&f) == S_OK &&
           f.guidFormatType == float32 && f.dwBytesPerSampleContainer == sizeof(float) &&
           f.dwValidBitsPerSample == 32 && f.dwSamplesPerFrame >= 1 && f.dwSamplesPerFrame <= 4096 &&
           f.fFramesPerSecond >= 10 && f.fFramesPerSecond <= 384000;
}

bool match(const UNCOMPRESSEDAUDIOFORMAT& a, const UNCOMPRESSEDAUDIOFORMAT& b) {
    return a.dwSamplesPerFrame == b.dwSamplesPerFrame && a.fFramesPerSecond == b.fFramesPerSecond &&
           (!a.dwChannelMask || !b.dwChannelMask || a.dwChannelMask == b.dwChannelMask);
}

HRESULT negotiate(IAudioMediaType* opposite, IAudioMediaType* request, IAudioMediaType** supported) {
    if (!request || !supported) return E_POINTER;
    UNCOMPRESSEDAUDIOFORMAT a{}, b{};
    if (!readFormat(request, a) || (opposite && (!readFormat(opposite, b) || !match(a, b))))
        return APOERR_FORMAT_NOT_SUPPORTED;
    request->AddRef();
    *supported = request;
    return S_OK;
}

bool partialOverlap(UINT_PTR a, UINT_PTR b, size_t bytes) noexcept {
    return a && b && a != b && (a < b ? b - a : a - b) < bytes;
}

bool property(const APO_CONNECTION_PROPERTY* p) noexcept {
    return p && (p->u32Signature == propertySignature || p->u32Signature == propertyV2Signature);
}

class Capture final : public IAudioProcessingObject, public IAudioProcessingObjectRT,
                      public IAudioProcessingObjectConfiguration, public IAudioSystemEffects2 {
    std::atomic<ULONG> refs{1};
    std::atomic<bool> resetNext{false};
    micapo::Receiver receiver;
    bool initialized = false, advertised = false, opened = false, active = false;
    UINT32 channels = 0, rate = 0, maxFrames = 0;

public:
    Capture() { ++objects; }
    ~Capture() { receiver.close(); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        if (iid == IID_IUnknown || iid == objectId) *result = static_cast<IAudioProcessingObject*>(this);
        else if (iid == rtId) *result = static_cast<IAudioProcessingObjectRT*>(this);
        else if (iid == configId) *result = static_cast<IAudioProcessingObjectConfiguration*>(this);
        else if (iid == effects2Id) *result = static_cast<IAudioSystemEffects2*>(this);
        else if (iid == effectsId) *result = static_cast<IAudioSystemEffects*>(this);
        else { *result = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (!n) { delete this; --objects; }
        return n;
    }

    HRESULT STDMETHODCALLTYPE GetRegistrationProperties(APO_REG_PROPERTIES** properties) override {
        if (!properties) return E_POINTER;
        *properties = static_cast<APO_REG_PROPERTIES*>(CoTaskMemAlloc(sizeof(registration)));
        if (!*properties) return E_OUTOFMEMORY;
        std::memcpy(*properties, &registration, sizeof(registration));
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Initialize(UINT32 size, BYTE* bytes) override {
        if (initialized) return APOERR_ALREADY_INITIALIZED;
        if (!bytes) return E_POINTER;
        APOInitSystemEffects2 init{};
        if (size == sizeof(APOInitSystemEffects3)) {
            // Version 3 moves the mode by one pointer. Never retain service pointers.
            APOInitSystemEffects3 newer{};
            std::memcpy(&newer, bytes, sizeof(newer));
            init.APOInit = newer.APOInit;
            init.pAPOEndpointProperties = newer.pAPOEndpointProperties;
            init.AudioProcessingMode = newer.AudioProcessingMode;
            init.InitializeForDiscoveryOnly = newer.InitializeForDiscoveryOnly;
        } else if (size == sizeof(init) || size == sizeof(APOInitSystemEffects)) {
            std::memcpy(&init, bytes, size);
            if (size == sizeof(APOInitSystemEffects)) init.AudioProcessingMode = modeDefault;
        } else return E_INVALIDARG;
        if (init.APOInit.cbSize != size) return E_INVALIDARG;
        if (init.APOInit.clsid != captureId) return APOERR_INVALID_APO_CLSID;

        // The app's independent RAW stream must never see the bridge's output.
        if (init.AudioProcessingMode == modeDefault || init.AudioProcessingMode == modeCommunications) {
            GUID endpoint{};
            if (init.InitializeForDiscoveryOnly) advertised = true;
            else if (readEndpoint(init.pAPOEndpointProperties, endpoint))
                opened = advertised = receiver.open(endpoint);
        }
        initialized = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetEffectsList(LPGUID* ids, UINT* count, HANDLE) override {
        if (!ids || !count) return E_POINTER;
        *ids = nullptr;
        *count = 0;
        if (!initialized) return APOERR_NOT_INITIALIZED;
        // A single, immutable stream effect. Changes inside the rack do not
        // change the list, so no change-notification event needs to be kept.
        if (advertised) {
            *ids = static_cast<GUID*>(CoTaskMemAlloc(sizeof(GUID)));
            if (!*ids) return E_OUTOFMEMORY;
            **ids = captureId;
            *count = 1;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetLatency(HNSTIME* latency) override {
        if (!latency) return E_POINTER;
        // Report the current algorithmic delay, excluding device scheduling.
        *latency = active && maxFrames ? receiver.delay100ns(rate) : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        resetNext.store(true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetInputChannelCount(UINT32* count) override {
        if (!count) return E_POINTER;
        if (!maxFrames) return APOERR_NOT_INITIALIZED;
        *count = channels;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsInputFormatSupported(IAudioMediaType* other, IAudioMediaType* request,
                                                       IAudioMediaType** supported) override {
        return negotiate(other, request, supported);
    }
    HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(IAudioMediaType* other, IAudioMediaType* request,
                                                        IAudioMediaType** supported) override {
        return negotiate(other, request, supported);
    }

    HRESULT STDMETHODCALLTYPE LockForProcess(UINT32 nIn, APO_CONNECTION_DESCRIPTOR** inputs,
                                             UINT32 nOut, APO_CONNECTION_DESCRIPTOR** outputs) override {
        if (!initialized) return APOERR_NOT_INITIALIZED;
        if (maxFrames) return APOERR_APO_LOCKED;
        if (nIn != 1 || nOut != 1) return APOERR_NUM_CONNECTIONS_INVALID;
        if (!inputs || !outputs || !*inputs || !*outputs) return E_POINTER;
        const auto& in = **inputs;
        const auto& out = **outputs;
        if (in.u32Signature != descriptorSignature || out.u32Signature != descriptorSignature ||
            in.Type > 2 || out.Type > 2 || !in.u32MaxFrameCount) return E_INVALIDARG;
        if (out.u32MaxFrameCount < in.u32MaxFrameCount) return APOERR_INVALID_OUTPUT_MAXFRAMECOUNT;
        UNCOMPRESSEDAUDIOFORMAT a{}, b{};
        if (!readFormat(in.pFormat, a) || !readFormat(out.pFormat, b) || !match(a, b))
            return APOERR_INVALID_CONNECTION_FORMAT;
        if (partialOverlap(in.pBuffer, out.pBuffer, size_t(in.u32MaxFrameCount)*a.dwSamplesPerFrame*sizeof(float)))
            return APOERR_BUFFERS_OVERLAP;

        channels = a.dwSamplesPerFrame;
        rate = static_cast<UINT32>(a.fFramesPerSecond);
        active = opened && channels <= 2 && rate >= 8000 && rate <= 192000 && rate == a.fFramesPerSecond;
        if (active) receiver.prepare(rate);
        receiver.reset();
        resetNext.store(false);
        maxFrames = in.u32MaxFrameCount;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnlockForProcess() override {
        if (!maxFrames) return APOERR_ALREADY_UNLOCKED;
        maxFrames = 0;
        receiver.reset();
        return S_OK;
    }

    UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 n) override { return n; }
    UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 n) override { return n; }

    void STDMETHODCALLTYPE APOProcess(UINT32 nIn, APO_CONNECTION_PROPERTY** inputs,
                                      UINT32 nOut, APO_CONNECTION_PROPERTY** outputs) noexcept override {
        if (nOut != 1 || !outputs || !property(*outputs)) return;
        auto& out = **outputs;
        // In-place processing can alias both the samples and their metadata.
        const auto* source = nIn == 1 && inputs ? *inputs : nullptr;
        const auto in = property(source) ? *source : APO_CONNECTION_PROPERTY{};
        out.u32BufferFlags = BUFFER_INVALID;
        out.u32ValidFrameCount = 0;
        bool silent = in.u32BufferFlags == BUFFER_SILENT;
        if (!maxFrames || !in.u32ValidFrameCount || in.u32ValidFrameCount > maxFrames ||
            !out.pBuffer || out.pBuffer % alignof(float) ||
            (!silent && (in.u32BufferFlags != BUFFER_VALID || !in.pBuffer || in.pBuffer % alignof(float)))) return;
        const auto frames = in.u32ValidFrameCount;
        size_t bytes = size_t(frames)*channels*sizeof(float);
        if (!silent && partialOverlap(in.pBuffer, out.pBuffer, bytes)) return;
        auto src = reinterpret_cast<const float*>(in.pBuffer);
        auto dst = reinterpret_cast<float*>(out.pBuffer);
        if (active) {
            if (resetNext.exchange(false)) receiver.reset();
            silent = !receiver.process(src, dst, frames, channels, rate, silent);
        } else if (silent) std::memset(dst, 0, bytes);
        else if (src != dst) std::memcpy(dst, src, bytes);
        if (in.u32Signature == propertyV2Signature && out.u32Signature == propertyV2Signature)
            reinterpret_cast<APO_CONNECTION_PROPERTY_V2*>(&out)->u64QPCTime =
                reinterpret_cast<const APO_CONNECTION_PROPERTY_V2*>(source)->u64QPCTime;
        out.u32ValidFrameCount = frames;
        out.u32BufferFlags = silent ? BUFFER_SILENT : BUFFER_VALID;
    }
};

class Factory final : public IClassFactory {
    std::atomic<ULONG> refs{1};
public:
    Factory() { ++objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *result = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (!n) { delete this; --objects; }
        return n;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto object = new (std::nothrow) Capture;
        if (!object) return E_OUTOFMEMORY;
        HRESULT hr = object->QueryInterface(iid, result);
        object->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) ++serverLocks;
        else {
            unsigned n = serverLocks.load();
            do {
                if (!n) return E_UNEXPECTED;
            } while (!serverLocks.compare_exchange_weak(n, n - 1));
        }
        return S_OK;
    }
};
} // namespace

// combaseapi.h declares these without dllexport, even when building a COM server.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"
#endif
extern "C" __declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** result) {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (clsid != micapo::abi::captureId) return CLASS_E_CLASSNOTAVAILABLE;
    auto factory = new (std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(iid, result);
    factory->Release();
    return hr;
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllCanUnloadNow() {
    return objects.load() || serverLocks.load() ? S_FALSE : S_OK;
}
#ifdef __clang__
#pragma clang diagnostic pop
#endif
