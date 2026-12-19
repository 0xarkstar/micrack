#pragma once

#include "monitor.hpp"
#include <audioclient.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <cwchar>
#include <new>
#include <string>

namespace mic {
using Microsoft::WRL::ComPtr;

struct Device {
    std::wstring id, name;
    bool micrack = false;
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
                item.micrack = item.name == L"MicRack Audio" ||
                               item.name.find(L"(MicRack Audio)") != std::wstring::npos;
            }
            PropVariantClear(&name);
            PROPVARIANT adapter{};
            if (SUCCEEDED(props->GetValue(PKEY_DeviceInterface_FriendlyName, &adapter)) &&
                adapter.vt == VT_LPWSTR && adapter.pwszVal &&
                std::wcscmp(adapter.pwszVal, L"MicRack Audio") == 0)
                item.micrack = true;
            PropVariantClear(&adapter);
        }
        items.push_back(std::move(item));
    }
    return S_OK;
}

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

    HRESULT open(IMMDeviceEnumerator* source, const std::wstring& id) {
        ComPtr<IMMDevice> device;
        HRESULT hr = source->GetDevice(id.c_str(), &device);
        if (FAILED(hr)) return hr;
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(client.GetAddressOf()));
        if (FAILED(hr)) return hr;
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
    std::wstring inputId, outputId, monitorId;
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

    // When sending, isolate the headphone driver (including setup and
    // teardown) on its own worker. Headphones alone use the main worker.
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
        Playback output;
        bool monitorOnly = outputId.empty();
        hr = input.open(source.Get(), inputId);
        if (FAILED(hr)) return hr;
        hr = output.open(source.Get(), monitorOnly ? monitorId : outputId);
        if (FAILED(hr)) return hr;
        ComPtr<IAudioCaptureClient> capture;
        hr = input.client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
        if (FAILED(hr)) return hr;
        AudioQueue queue(output.period);
        hr = input.start();
        if (FAILED(hr)) return hr;
        hr = output.start();
        if (FAILED(hr)) return hr;

        if (monitorOnly) monitorResult = S_OK;
        ready = true;
        bool captured = false;
        HANDLE events[] = {quit, input.lost->event, output.lost->event, output.event, input.event};
        for (;;) {
            DWORD wake = WaitForMultipleObjects(5, events, FALSE, INFINITE);
            if (wake == WAIT_OBJECT_0) return S_OK;
            if (wake == WAIT_FAILED) return HRESULT_FROM_WIN32(GetLastError());
            if (wake == WAIT_OBJECT_0 + 1 || wake == WAIT_OBJECT_0 + 2)
                return AUDCLNT_E_DEVICE_INVALIDATED;

            // Drain capture first, including when the two events arrive together.
            UINT32 frames;
            while (true) {
                hr = capture->GetNextPacketSize(&frames);
                if (FAILED(hr)) return hr;
                if (!frames) break;
                DWORD flags;
                BYTE* data;
                UINT64 packet100ns = 0;
                hr = capture->GetBuffer(&data, &frames, &flags, nullptr, monitor ? &packet100ns : nullptr);
                if (FAILED(hr)) return hr;
                if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
                if (captured && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)) {
                    if (monitorOnly) ++monitor->gaps;
                    else ++queue.gaps;
                }
                captured = true;
                const float* samples = flags & AUDCLNT_BUFFERFLAGS_SILENT
                    ? nullptr : reinterpret_cast<float*>(data);
                if (monitorResult == S_OK) {
                    bool enabled = monitorMode != MonitorMode::off && monitorGain > 0;
                    if (flags & (AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR | AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY))
                        packet100ns = 0;
                    if (!monitor->process(rack, samples, input.channels, frames, monitorOnly ? nullptr : &queue,
                                          enabled, packet100ns))
                        monitorDelayUs = 0;
                } else {
                    rack.process(samples, input.channels, frames, queue);
                }
                hr = capture->ReleaseBuffer(frames);
                if (FAILED(hr)) return hr;
                if (WaitForSingleObject(quit, 0) == WAIT_OBJECT_0) return S_OK;
            }
            if (wake != WAIT_OBJECT_0 + 3) continue;
            if (monitorOnly) {
                hr = playMonitor(output);
            } else {
                hr = output.play([&](float* out, unsigned channels, unsigned count) {
                    queue.read(out, channels, count);
                });
                gaps = queue.gaps;
            }
            if (FAILED(hr)) return hr;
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
        if (monitoring || stream.outputId.empty()) stream.monitorResult = FAILED(hr) ? hr : S_FALSE;
        if (!monitoring) {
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

    HRESULT start(const std::wstring& in, const std::wstring& out, const std::wstring& headphones = L"") {
        if (active()) return E_UNEXPECTED;
        if (out.empty() && headphones.empty()) return E_INVALIDARG;
        inputId = in;
        outputId = out;
        result = S_OK;
        gaps = 0;
        ready = false;
        monitorResult = S_FALSE;
        monitorGaps = 0;
        monitorDelayUs = 0;
        if (!headphones.empty()) {
            if (headphones == out) {
                monitorResult = E_INVALIDARG;
            } else {
                monitorId = headphones;
                monitor.reset(new (std::nothrow) MonitorQueue());
                if (!monitor) {
                    monitorResult = E_OUTOFMEMORY;
                    if (out.empty()) return E_OUTOFMEMORY;
                }
            }
        }
        if (monitor && !QueryPerformanceFrequency(&qpcFrequency)) qpcFrequency.QuadPart = 0;
        quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!quit) {
            HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
            monitor.reset();
            return hr;
        }
        rack.activate(true);
        worker = CreateThread(nullptr, 0, threadMain<false>, this, 0, nullptr);
        if (worker) {
            if (monitor && !out.empty()) {
                monitorWorker = CreateThread(nullptr, 0, threadMain<true>, this, 0, nullptr);
                if (!monitorWorker) monitorResult = HRESULT_FROM_WIN32(GetLastError());
            }
            return S_OK;
        }
        HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
        rack.activate(false);
        monitor.reset();
        CloseHandle(quit);
        quit = nullptr;
        return hr;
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
