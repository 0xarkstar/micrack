// Run on Windows x64 with the absolute or relative path to MicRackAPO.dll.
// Exercises the COM server in this process, without registration or a microphone.
#undef NDEBUG
#include "../apo/abi.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cwchar>

using namespace micapo::abi;

namespace {
struct Format final : IAudioMediaType {
    UNCOMPRESSEDAUDIOFORMAT data{float32, 2, 4, 32, 48000, 3};
    ULONG references = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override { return --references; }
    HRESULT STDMETHODCALLTYPE IsCompressedFormat(BOOL* b) override { *b = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE IsEqual(IAudioMediaType*, DWORD*) override { return E_NOTIMPL; }
    const WAVEFORMATEX* STDMETHODCALLTYPE GetAudioFormat() override { return nullptr; }
    HRESULT STDMETHODCALLTYPE GetUncompressedAudioFormat(UNCOMPRESSEDAUDIOFORMAT* out) override {
        *out = data;
        return S_OK;
    }
};

struct Properties final : IPropertyStore {
    unsigned reads = 0;
    WCHAR endpoint[39] = L"invalid endpoint";
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetCount(DWORD*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetAt(DWORD, PROPERTYKEY*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* v) override {
        assert(key.fmtid == PKEY_AudioEndpoint_GUID.fmtid && key.pid == PKEY_AudioEndpoint_GUID.pid);
        ++reads;
        v->vt = VT_LPWSTR;
        v->pwszVal = static_cast<WCHAR*>(CoTaskMemAlloc(sizeof(endpoint)));
        assert(v->pwszVal);
        std::memcpy(v->pwszVal, endpoint, sizeof(endpoint));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY, REFPROPVARIANT) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Commit() override { return E_NOTIMPL; }
};

template<class T> T* query(IUnknown* object, REFIID iid) {
    void* result{};
    assert(object->QueryInterface(iid, &result) == S_OK && result);
    return static_cast<T*>(result);
}

void formats(IAudioProcessingObject* apo) {
    Format stereo, other;
    IAudioMediaType* supported = nullptr;
    assert(apo->IsInputFormatSupported(nullptr, &stereo, &supported) == S_OK);
    assert(supported == &stereo && supported->Release() == 1);
    assert(apo->IsOutputFormatSupported(&other, &stereo, &supported) == S_OK);
    assert(supported == &stereo && supported->Release() == 1);
    assert(apo->IsInputFormatSupported(nullptr, nullptr, &supported) == E_POINTER);
    assert(apo->IsOutputFormatSupported(nullptr, &stereo, nullptr) == E_POINTER);
    auto reject = [&] {
        assert(apo->IsInputFormatSupported(&stereo, &other, &supported) == APOERR_FORMAT_NOT_SUPPORTED);
        assert(apo->IsOutputFormatSupported(&other, &stereo, &supported) == APOERR_FORMAT_NOT_SUPPORTED);
        assert(supported == &stereo && stereo.references == 1 && other.references == 1);
        other.data = stereo.data;
    };
    other.data.dwSamplesPerFrame = 1;
    reject();
    other.data.fFramesPerSecond = 44100;
    reject();
    other.data.dwBytesPerSampleContainer = 2;
    reject();
    other.data.dwValidBitsPerSample = 24;
    reject();
    other.data.guidFormatType.Data1 = 1; // integer PCM
    reject();
}

void process(IAudioProcessingObject* apo, IAudioProcessingObjectConfiguration* config,
             IAudioProcessingObjectRT* rt, unsigned channels, float sampleRate) {
    Format format, other;
    format.data.dwSamplesPerFrame = channels;
    format.data.dwChannelMask = 0;
    format.data.fFramesPerSecond = sampleRate;
    APO_CONNECTION_DESCRIPTOR a{{}, 0, 2, &format, descriptorSignature};
    APO_CONNECTION_DESCRIPTOR b = a;
    auto input = &a, output = &b;
    auto lock = [&] { return config->LockForProcess(1, &input, 1, &output); };
    assert(config->LockForProcess(0, nullptr, 1, &output) == APOERR_NUM_CONNECTIONS_INVALID);
    assert(config->LockForProcess(1, nullptr, 1, &output) == E_POINTER);
    b.u32MaxFrameCount = 1;
    assert(lock() == APOERR_INVALID_OUTPUT_MAXFRAMECOUNT);
    b = a;
    b.u32Signature = 0;
    assert(FAILED(lock()));
    b = a;
    other.data.fFramesPerSecond = 96000;
    b.pFormat = &other;
    assert(lock() == APOERR_INVALID_CONNECTION_FORMAT);
    b = a;
    assert(lock() == S_OK && lock() == APOERR_APO_LOCKED);
    UINT32 n = 0;
    assert(apo->GetInputChannelCount(&n) == S_OK && n == channels);
    assert(apo->Reset() == S_OK && rt->CalcInputFrames(2) == 2 && rt->CalcOutputFrames(2) == 2);

    float src[8]{.1f, -.2f, .3f, -.4f, .5f, -.6f, .7f, -.8f}, dst[9]{};
    unsigned samples = 2 * channels;
    dst[samples] = 99;
    APO_CONNECTION_PROPERTY_V2 from{{reinterpret_cast<UINT_PTR>(src), 2, BUFFER_VALID, propertyV2Signature}, 73};
    APO_CONNECTION_PROPERTY_V2 to{{reinterpret_cast<UINT_PTR>(dst), 0, BUFFER_INVALID, propertyV2Signature}, 0};
    auto in = &from.property, out = &to.property;
    auto run = [&] { rt->APOProcess(1, &in, 1, &out); };
    run();
    assert(out->u32BufferFlags == BUFFER_VALID && out->u32ValidFrameCount == 2 && to.u64QPCTime == 73);
    assert(std::memcmp(src, dst, samples * sizeof(float)) == 0 && dst[samples] == 99);

    in->u32Signature = out->u32Signature = propertySignature;
    rt->APOProcess(1, &out, 1, &out);
    assert(out->u32BufferFlags == BUFFER_VALID && out->u32ValidFrameCount == 2);
    assert(std::memcmp(src, dst, samples * sizeof(float)) == 0);
    in->u32BufferFlags = BUFFER_SILENT;
    in->pBuffer = 0;
    run();
    assert(out->u32BufferFlags == BUFFER_SILENT && out->u32ValidFrameCount == 2);
    for (unsigned i = 0; i < samples; ++i) assert(dst[i] == 0);
    in->u32BufferFlags = BUFFER_VALID;
    run();
    assert(out->u32BufferFlags == BUFFER_INVALID && out->u32ValidFrameCount == 0);
    in->pBuffer = reinterpret_cast<UINT_PTR>(src);
    in->u32ValidFrameCount = 3;
    run();
    assert(out->u32BufferFlags == BUFFER_INVALID && !out->u32ValidFrameCount && dst[samples] == 99);
    in->u32ValidFrameCount = 2;
    assert(config->UnlockForProcess() == S_OK && config->UnlockForProcess() == APOERR_ALREADY_UNLOCKED);
    run();
    assert(out->u32BufferFlags == BUFFER_INVALID && !out->u32ValidFrameCount);
}

void exercise(IClassFactory* factory, GUID mode, bool discovery) {
    void* result{};
    assert(factory->CreateInstance(nullptr, objectId, &result) == S_OK);
    auto apo = static_cast<IAudioProcessingObject*>(result);
    auto config = query<IAudioProcessingObjectConfiguration>(apo, configId);
    auto rt = query<IAudioProcessingObjectRT>(apo, rtId);
    auto fx = query<IAudioSystemEffects2>(apo, effects2Id);
    auto base = query<IAudioSystemEffects>(fx, effectsId);
    auto identity = query<IUnknown>(base, IID_IUnknown);
    assert(identity == static_cast<IUnknown*>(apo));
    identity->Release();
    base->Release();
    assert(rt->QueryInterface(GUID_NULL, &result) == E_NOINTERFACE && !result);

    APO_REG_PROPERTIES* props = nullptr;
    assert(apo->GetRegistrationProperties(nullptr) == E_POINTER);
    assert(apo->GetRegistrationProperties(&props) == S_OK && props);
    assert(props->clsid == captureId && props->Flags == 15 && std::wcscmp(props->szFriendlyName, L"MicRack Capture") == 0);
    assert(props->u32NumAPOInterfaces == 1 && props->iidAPOInterfaceList[0] == objectId);
    assert(props->u32MinInputConnections == 1 && props->u32MaxInputConnections == 1);
    assert(props->u32MinOutputConnections == 1 && props->u32MaxOutputConnections == 1);
    CoTaskMemFree(props);
    HNSTIME latency = 1;
    assert(apo->GetLatency(&latency) == S_OK && latency == 0);
    assert(config->LockForProcess(1, nullptr, 1, nullptr) == APOERR_NOT_INITIALIZED);
    formats(apo);

    Properties store;
    if (mode == modeCommunications) {
        // A valid, unregistered endpoint exercises Receiver's dry fallback.
        GUID fresh{};
        assert(CoCreateGuid(&fresh) == S_OK && StringFromGUID2(fresh, store.endpoint, 39) == 39);
    }
    APOInitSystemEffects2 init{};
    init.APOInit = {sizeof(init), captureId};
    init.pAPOEndpointProperties = &store;
    init.InitializeForDiscoveryOnly = discovery;
    init.AudioProcessingMode = mode;
    auto bytes = reinterpret_cast<BYTE*>(&init);
    assert(FAILED(apo->Initialize(sizeof(init), nullptr)));
    assert(FAILED(apo->Initialize(sizeof(init) - 1, bytes)));
    init.APOInit.cbSize = sizeof(init) - 1;
    assert(apo->Initialize(sizeof(init), bytes) == E_INVALIDARG);
    init.APOInit = {sizeof(init), objectId};
    assert(apo->Initialize(sizeof(init), bytes) == APOERR_INVALID_APO_CLSID);
    init.APOInit.clsid = captureId;
    assert(apo->Initialize(sizeof(init), bytes) == S_OK);
    assert(apo->Initialize(sizeof(init), bytes) == APOERR_ALREADY_INITIALIZED);
    assert(store.reads == (mode == modeRaw || discovery ? 0u : 1u));
    GUID* ids = nullptr;
    UINT count = 99;
    assert(fx->GetEffectsList(&ids, &count, nullptr) == S_OK);
    // A fresh endpoint GUID with no registration cannot open an APO channel.
    if (discovery) assert(ids && count == 1 && ids[0] == captureId);
    else assert(!ids && !count);
    CoTaskMemFree(ids);

    process(apo, config, rt, 1, 44100);
    process(apo, config, rt, 2, 48000);
    process(apo, config, rt, 4, 48000);
    process(apo, config, rt, 1, 384000);
    fx->Release();
    config->Release();
    rt->Release();
    assert(apo->Release() == 0);
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    assert(argc == 2);
    assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
    WCHAR path[32768];
    DWORD length = GetFullPathNameW(argv[1], 32768, path, nullptr);
    assert(length > 0 && length < 32768);
    HMODULE module = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    assert(module);
    using Get = HRESULT (WINAPI*)(REFCLSID, REFIID, void**);
    using Unload = HRESULT (WINAPI*)();
    auto get = reinterpret_cast<Get>(GetProcAddress(module, "DllGetClassObject"));
    auto unload = reinterpret_cast<Unload>(GetProcAddress(module, "DllCanUnloadNow"));
    assert(get && unload && unload() == S_OK);
    void* result = nullptr;
    assert(get(GUID_NULL, IID_IClassFactory, &result) == CLASS_E_CLASSNOTAVAILABLE && !result);
    assert(get(captureId, IID_IClassFactory, &result) == S_OK && result && unload() == S_FALSE);
    auto factory = static_cast<IClassFactory*>(result);
    assert(factory->CreateInstance(factory, objectId, &result) == CLASS_E_NOAGGREGATION && !result);
    assert(factory->CreateInstance(nullptr, GUID_NULL, &result) == E_NOINTERFACE && !result);
    exercise(factory, modeDefault, true);
    exercise(factory, modeRaw, false);
    exercise(factory, modeDefault, false);
    exercise(factory, modeCommunications, false);
    assert(factory->LockServer(TRUE) == S_OK && factory->Release() == 0 && unload() == S_FALSE);
    assert(get(captureId, IID_IClassFactory, &result) == S_OK);
    factory = static_cast<IClassFactory*>(result);
    assert(factory->LockServer(FALSE) == S_OK && factory->Release() == 0 && unload() == S_OK);
    assert(FreeLibrary(module));
    CoUninitialize();
    std::puts("MicRack APO COM lifecycle, formats and bypass checks passed.");
    return 0;
}
