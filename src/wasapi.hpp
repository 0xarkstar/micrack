#pragma once

#include "monitor.hpp"
#include "plan.hpp"
#include "section.hpp"
#include <initguid.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <propkey.h>
#include <cwchar>
#include <new>
#include <string>

namespace mic {
using Microsoft::WRL::ComPtr;

struct Device {
    std::wstring id, name;
    GUID guid{};
    bool raw = false, preferred = false, registered = false, owned = false;
    void registration() {
        wchar_t key[39]{}, sid[192]{}, user[192]{};
        registered = micapo::guidText(guid, key) && micapo::registeredUser(key, sid);
        owned = registered && micapo::currentUser(user) && !std::wcscmp(sid, user);
    }
};

inline HRESULT enumerator(IMMDeviceEnumerator** result) {
    return CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                            __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(result));
}

inline HRESULT devices(EDataFlow direction, std::vector<Device>& items) {
    items.clear();
    ComPtr<IMMDeviceEnumerator> source;
    HRESULT hr = enumerator(source.GetAddressOf());
    if (FAILED(hr)) return hr;
    ComPtr<IMMDevice> communications;
    std::wstring preferred;
    LPWSTR defaultId;
    if (direction == eCapture &&
        SUCCEEDED(source->GetDefaultAudioEndpoint(eCapture, eCommunications, &communications)) &&
        SUCCEEDED(communications->GetId(&defaultId))) {
        preferred = defaultId;
        CoTaskMemFree(defaultId);
    }
    ComPtr<IMMDeviceCollection> list;
    hr = source->EnumAudioEndpoints(direction, DEVICE_STATE_ACTIVE, &list);
    if (FAILED(hr)) return hr;
    UINT count;
    hr = list->GetCount(&count);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> dev;
        ComPtr<IPropertyStore> props;
        LPWSTR id;
        if (FAILED(list->Item(i, &dev)) || FAILED(dev->GetId(&id))) continue;
        Device item{id, id};
        CoTaskMemFree(id);
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT name{};
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) &&
                name.vt == VT_LPWSTR && name.pwszVal) {
                item.name = name.pwszVal;
            }
            PropVariantClear(&name);
            if (direction == eCapture) {
                PROPVARIANT key{}, raw{};
                if (SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_GUID, &key)) &&
                    key.vt == VT_LPWSTR && key.pwszVal && key.pwszVal[0] == L'{')
                    IIDFromString(key.pwszVal, &item.guid);
                PropVariantClear(&key);
                item.raw = SUCCEEDED(props->GetValue(PKEY_Devices_AudioDevice_RawProcessingSupported, &raw))
                           && raw.vt == VT_BOOL && raw.boolVal == VARIANT_TRUE;
                PropVariantClear(&raw);
                item.preferred = item.id == preferred;
                item.registration();
            }
        }
        items.push_back(std::move(item));
    }
    return S_OK;
}

// Windows calls these on its own threads. Enumerate only on the UI thread.
class DeviceEvents final : public IMMNotificationClient {
    std::atomic<ULONG> refs{1};
public:
    std::atomic<bool> changed{false};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(IMMNotificationClient)) return E_NOINTERFACE;
        *out = static_cast<IMMNotificationClient*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};

// A removed endpoint may never signal its next packet. Wake the same wait
// as the audio events, even if capture and playback both stop at once.
class Disconnect final : public IAudioSessionEvents {
    std::atomic<ULONG> refs{1};
public:
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~Disconnect() { if (event) CloseHandle(event); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(IAudioSessionEvents)) return E_NOINTERFACE;
        *out = static_cast<IAudioSessionEvents*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = --refs;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override {
        SetEvent(event);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float, BOOL, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float*, DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState) override { return S_OK; }
};

struct Endpoint {
    HANDLE event = nullptr;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioSessionControl> session;
    ComPtr<Disconnect> lost;
    unsigned channels = 0;
    bool started = false;

    ~Endpoint() {
        if (lost) session->UnregisterAudioSessionNotification(lost.Get());
        if (started) client->Stop();
        session.Reset();
        client.Reset();
        if (event) CloseHandle(event);
    }

    HRESULT open(IMMDeviceEnumerator* source, const std::wstring& id, bool raw = false) {
        ComPtr<IMMDevice> device;
        HRESULT hr = source->GetDevice(id.c_str(), &device);
        if (FAILED(hr)) return hr;
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(client.GetAddressOf()));
        if (FAILED(hr)) return hr;
        if (raw) {
            ComPtr<IAudioClient2> client2;
            hr = client.As(&client2);
            if (FAILED(hr)) return hr;
            AudioClientProperties props{sizeof(props), FALSE, AudioCategory_Other, AUDCLNT_STREAMOPTIONS_RAW};
            hr = client2->SetClientProperties(&props);
            if (FAILED(hr)) return hr;
        }
        WAVEFORMATEX* mix = nullptr;
        hr = client->GetMixFormat(&mix);
        if (FAILED(hr)) return hr;
        channels = mix->nChannels == 1 ? 1 : 2;
        CoTaskMemFree(mix);

        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f.nChannels = static_cast<WORD>(channels);
        f.nSamplesPerSec = rate;
        f.wBitsPerSample = 32;
        f.nBlockAlign = static_cast<WORD>(channels * sizeof(float));
        f.nAvgBytesPerSec = f.nBlockAlign * rate;
        // Let the shared engine convert 44.1/96 kHz endpoints to our fixed rack rate.
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &f, nullptr);
        if (FAILED(hr)) return hr;
        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event) return HRESULT_FROM_WIN32(GetLastError());
        hr = client->SetEventHandle(event);
        if (FAILED(hr)) return hr;
        hr = client->GetService(IID_PPV_ARGS(session.GetAddressOf()));
        if (FAILED(hr)) return hr;
        ComPtr<Disconnect> notify;
        notify.Attach(new (std::nothrow) Disconnect());
        if (!notify) return E_OUTOFMEMORY;
        if (!notify->event) return HRESULT_FROM_WIN32(GetLastError());
        hr = session->RegisterAudioSessionNotification(notify.Get());
        if (SUCCEEDED(hr)) lost = std::move(notify);
        return hr;
    }

    HRESULT start() {
        HRESULT hr = client->Start();
        started = SUCCEEDED(hr);
        return hr;
    }
};

struct Playback : Endpoint {
    ComPtr<IAudioRenderClient> render;
    UINT32 capacity = 0;
    unsigned period = 0;

    HRESULT open(IMMDeviceEnumerator* source, const std::wstring& id) {
        HRESULT hr = Endpoint::open(source, id);
        if (FAILED(hr)) return hr;
        hr = client->GetService(IID_PPV_ARGS(render.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = client->GetBufferSize(&capacity);
        if (FAILED(hr)) return hr;
        REFERENCE_TIME interval;
        hr = client->GetDevicePeriod(&interval, nullptr);
        if (FAILED(hr)) return hr;
        period = std::max(1u, static_cast<unsigned>(interval * rate / 10000000));
        BYTE* data;
        hr = render->GetBuffer(capacity, &data);
        if (FAILED(hr)) return hr;
        return render->ReleaseBuffer(capacity, AUDCLNT_BUFFERFLAGS_SILENT);
    }

    template<class Fill>
    HRESULT play(Fill fill) {
        UINT32 pending;
        HRESULT hr = client->GetCurrentPadding(&pending);
        if (FAILED(hr) || pending >= capacity) return hr;
        UINT32 frames = capacity - pending;
        BYTE* data;
        hr = render->GetBuffer(frames, &data);
        if (FAILED(hr)) return hr;
        fill(reinterpret_cast<float*>(data), channels, frames);
        return render->ReleaseBuffer(frames, 0);
    }
};

class Stream {
    Rack& rack;
    HANDLE worker = nullptr, monitorWorker = nullptr, quit = nullptr;
    std::wstring inputId, monitorId;
    GUID endpoint{};
    bool applied = false, raw = false, external = false;
    HANDLE owner = nullptr;
    micapo::Section section;
    std::atomic<micapo::Channel*> channel{nullptr};
    uint64_t session = 0, nextProbe = 0;
    struct Sink {
        micapo::Writer writer;
        void push(Stereo frame) { writer.push({frame.left, frame.right}); }
    };
    std::unique_ptr<MonitorQueue> monitor;
    LARGE_INTEGER qpcFrequency{};
    HRESULT result = S_OK;

    HRESULT playMonitor(Playback& output) {
        unsigned delay = 0;
        HRESULT hr = output.play([&](float* out, unsigned channels, unsigned frames) {
            auto captured = monitor->read(out, channels, frames, output.period, monitorMode.load(), monitorGain.load());
            LARGE_INTEGER now;
            if (captured && QueryPerformanceCounter(&now)) {
                // Playback::play fills exactly the free space after GetCurrentPadding.
                delay = MonitorQueue::delayUs(captured, now.QuadPart, qpcFrequency.QuadPart, output.capacity - frames);
            }
        });
        monitorDelayUs = SUCCEEDED(hr) && monitorMode != MonitorMode::off && monitorGain > 0 ? delay : 0;
        monitorGaps = monitor->gaps;
        return hr;
    }

    // A headphone failure must never interrupt capture for a call.
    HRESULT pumpMonitor() {
        ComPtr<IMMDeviceEnumerator> source;
        HRESULT hr = enumerator(source.GetAddressOf());
        if (FAILED(hr)) return hr;
        Playback output;
        hr = output.open(source.Get(), monitorId);
        if (FAILED(hr)) return hr;
        hr = output.start();
        if (FAILED(hr)) return hr;
        monitorResult = S_OK;
        HANDLE events[] = {quit, output.lost->event, output.event};
        for (;;) {
            DWORD wake = WaitForMultipleObjects(3, events, FALSE, INFINITE);
            if (wake == WAIT_OBJECT_0) return S_OK;
            if (wake == WAIT_FAILED) return HRESULT_FROM_WIN32(GetLastError());
            if (wake == WAIT_OBJECT_0 + 1) return AUDCLNT_E_DEVICE_INVALIDATED;
            hr = playMonitor(output);
            if (FAILED(hr)) return hr;
        }
    }

    HRESULT pump() {
        ComPtr<IMMDeviceEnumerator> source;
        HRESULT hr = enumerator(source.GetAddressOf());
        if (FAILED(hr)) return hr;
        Endpoint input;
        hr = input.open(source.Get(), inputId, raw);
        if (FAILED(hr)) return hr;
        ComPtr<IAudioCaptureClient> capture;
        hr = input.client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = input.start();
        if (FAILED(hr)) return hr;

        // Without RAW this shared capture already contains the stream APO.
        // Do not send it back or process it with the same effects twice.
        Rack passthrough;
        const bool post = applied && !raw;
        Rack& preview = post ? passthrough : rack;
        Sink sink;
        ready = true;
        bool captured = false;
        HANDLE events[] = {quit, input.lost->event, input.event};
        for (;;) {
            DWORD wake = WaitForMultipleObjects(3, events, FALSE, INFINITE);
            if (wake == WAIT_OBJECT_0) return S_OK;
            if (wake == WAIT_FAILED) return HRESULT_FROM_WIN32(GetLastError());
            if (wake == WAIT_OBJECT_0 + 1) return AUDCLNT_E_DEVICE_INVALIDATED;
            for (;;) {
                UINT32 frames;
                hr = capture->GetNextPacketSize(&frames);
                if (FAILED(hr)) return hr;
                if (!frames) break;
                DWORD flags;
                BYTE* data;
                UINT64 stamp = 0;
                hr = capture->GetBuffer(&data, &frames, &flags, nullptr, monitor ? &stamp : nullptr);
                if (FAILED(hr)) return hr;
                if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
                if (captured && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)) ++gaps;
                captured = true;
                if (flags & (AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR | AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY))
                    stamp = 0;
                const float* samples = flags & AUDCLNT_BUFFERFLAGS_SILENT
                    ? nullptr : reinterpret_cast<float*>(data);
                if (external && raw) sink.writer.begin(channel.load(), session);
                if (monitorResult == S_OK) {
                    bool enabled = monitorMode != MonitorMode::off && monitorGain > 0;
                    if (!monitor->processTo(preview, samples, input.channels, frames, &sink, enabled, stamp))
                        monitorDelayUs = 0;
                } else {
                    preview.process(samples, input.channels, frames, sink);
                }
                if (post) {
                    rack.inputPeak = passthrough.inputPeak.load();
                    rack.outputPeak = passthrough.outputPeak.load();
                }
                if (external && raw) sink.writer.commit(GetTickCount64());
                hr = capture->ReleaseBuffer(frames);
                if (FAILED(hr)) return hr;
                if (WaitForSingleObject(quit, 0) == WAIT_OBJECT_0) return S_OK;
            }
        }
    }

    template<bool monitoring>
    static DWORD WINAPI threadMain(void* param) {
        Stream& stream = *static_cast<Stream*>(param);
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
            DWORD task = 0;
            HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Audio", &task);
            hr = monitoring ? stream.pumpMonitor() : stream.pump();
            if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
            CoUninitialize();
        }
        stream.monitorDelayUs = 0;
        if (monitoring) stream.monitorResult = FAILED(hr) ? hr : S_FALSE;
        if (!monitoring) {
            stream.ready = false;
            stream.result = hr;
            SetEvent(stream.quit);
        }
        return 0;
    }

public:
    std::atomic<bool> ready{false};
    std::atomic<unsigned> gaps{0};
    std::atomic<MonitorMode> monitorMode{MonitorMode::off};
    std::atomic<float> monitorGain{0.25f};
    std::atomic<HRESULT> monitorResult{S_FALSE};
    std::atomic<unsigned> monitorGaps{0};
    std::atomic<unsigned> monitorDelayUs{0};
    explicit Stream(Rack& rack) : rack(rack) {}
    ~Stream() { stop(); }
    bool active() const { return worker != nullptr; }
    bool ended() const { return active() && WaitForSingleObject(worker, 0) == WAIT_OBJECT_0; }

    enum class State { preview, waiting, silent, running };
    uint64_t underruns = 0;
    State update() {
        if (!applied) return State::preview;
        auto now = GetTickCount64();
        if (!section.get() && now >= nextProbe) {
            nextProbe = now + 350;
            if (section.open(endpoint, false)) section.get()->stop();
        }
        auto* ch = section.get();
        if (!ch) return State::waiting;
        ch->publish(micapo::plan(rack), session, now);
        channel.store(ch);
        underruns = ch->underruns.load();
        auto recent = [now](uint64_t t) { return t && (now <= t || now - t < 500); };
        if (!recent(ch->heard.load())) return State::waiting;
        return recent(ch->received.load()) ? State::running : State::silent;
    }

    HRESULT start(const Device& in, bool apply, const std::wstring& headphones) {
        if (active()) return E_UNEXPECTED;
        if ((!apply && headphones.empty()) || (apply && !in.owned)) return E_INVALIDARG;
        inputId = in.id;
        endpoint = in.guid;
        applied = apply;
        raw = applied && in.raw;
        external = applied && micapo::plan(rack).route == micapo::Route::stream;
        if (external && !raw) return AUDCLNT_E_RAW_MODE_UNSUPPORTED;
        if (applied) {
            wchar_t key[39]{};
            if (!micapo::guidText(endpoint, key)) return E_INVALIDARG;
            auto name = std::wstring(L"Global\\MicRack.Writer.") + key;
            owner = CreateMutexW(nullptr, FALSE, name.c_str());
            if (!owner) return HRESULT_FROM_WIN32(GetLastError());
            if (GetLastError() == ERROR_ALREADY_EXISTS) {
                CloseHandle(owner);
                owner = nullptr;
                return HRESULT_FROM_WIN32(ERROR_BUSY);
            }
        }
        session = (GetTickCount64() << 32) | GetCurrentProcessId();
        nextProbe = underruns = 0;
        result = S_OK;
        gaps = 0;
        ready = false;
        monitorResult = S_FALSE;
        monitorGaps = 0;
        monitorDelayUs = 0;
        if (!headphones.empty()) {
            monitorId = headphones;
            monitor.reset(new (std::nothrow) MonitorQueue());
            if (!monitor) {
                monitorResult = E_OUTOFMEMORY;
                if (!applied) return E_OUTOFMEMORY;
            }
        }
        if (monitor && !QueryPerformanceFrequency(&qpcFrequency)) qpcFrequency.QuadPart = 0;
        quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (quit) {
            rack.activate(true);
            worker = CreateThread(nullptr, 0, threadMain<false>, this, 0, nullptr);
        }
        if (!worker) {
            HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
            if (quit) {
                rack.activate(false);
                CloseHandle(quit);
                quit = nullptr;
            }
            if (owner) CloseHandle(owner);
            owner = nullptr;
            monitor.reset();
            return hr;
        }
        if (monitor) {
            monitorWorker = CreateThread(nullptr, 0, threadMain<true>, this, 0, nullptr);
            if (!monitorWorker) monitorResult = HRESULT_FROM_WIN32(GetLastError());
        }
        return S_OK;
    }

    HRESULT stop() {
        if (!active()) return S_OK;
        SetEvent(quit);
        WaitForSingleObject(worker, INFINITE);
        if (monitorWorker) {
            WaitForSingleObject(monitorWorker, INFINITE);
            CloseHandle(monitorWorker);
            monitorWorker = nullptr;
        }
        monitor.reset();
        channel.store(nullptr);
        if (section.get()) section.get()->stop();
        section.close();
        if (owner) CloseHandle(owner);
        owner = nullptr;
        CloseHandle(worker);
        CloseHandle(quit);
        worker = quit = nullptr;
        rack.activate(false);
        ready = false;
        rack.inputPeak = rack.outputPeak = 0;
        return result;
    }
};
} // namespace mic
