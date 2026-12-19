#define PUT_GUIDS_HERE
#include <portcls.h>
#include "cable.hpp"
#include "pins.hpp"

inline void* operator new(size_t, void* address) noexcept { return address; }

namespace {
constexpr ULONG tag = 0x4b52634d;

template<class T, class... Args>
T* make(Args... args) {
    void* storage = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(T), tag);
    return storage ? new (storage) T(args...) : nullptr;
}

template<class Self, class Interface>
class Object : public Interface {
    LONG refs = 1;
public:
    NTSTATUS STDMETHODCALLTYPE QueryInterface(REFIID id, PVOID* target) override {
        if (!target) return STATUS_INVALID_PARAMETER;
        *target = nullptr;
        if (!IsEqualGUID(id, IID_IUnknown) && !static_cast<Self*>(this)->supports(id))
            return STATUS_NOINTERFACE;
        *target = static_cast<Interface*>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (!n) {
            auto* object = static_cast<Self*>(this);
            object->~Self();
            ExFreePoolWithTag(object, tag);
        }
        return n;
    }
};

template<class Self, class Interface>
class Miniport : public Object<Self, Interface> {
public:
    NTSTATUS STDMETHODCALLTYPE GetDescription(PPCFILTER_DESCRIPTOR* out) override {
        *out = Self::description();
        return STATUS_SUCCESS;
    }
    // The data ranges completely describe a single PCM format. PortCls
    // implements the standard intersection, including buffer-size queries.
    NTSTATUS STDMETHODCALLTYPE DataRangeIntersection(ULONG, PKSDATARANGE client, PKSDATARANGE ours,
                                                     ULONG, PVOID, PULONG) override {
        if (ours == &pins::pcm.DataRange && client && client->FormatSize >= sizeof(KSDATARANGE_AUDIO)
            && reinterpret_cast<PKSDATARANGE_AUDIO>(client)->MaximumChannels < 2)
            return STATUS_NO_MATCH;
        return STATUS_NOT_IMPLEMENTED;
    }
};

struct Topology final : Miniport<Topology, IMiniportTopology> {
    static bool supports(REFIID id) {
        return IsEqualGUID(id, IID_IMiniport) || IsEqualGUID(id, IID_IMiniportTopology);
    }
    static PPCFILTER_DESCRIPTOR description() { return &pins::topology; }
    NTSTATUS STDMETHODCALLTYPE Init(PUNKNOWN, PRESOURCELIST, PPORTTOPOLOGY) override {
        return STATUS_SUCCESS;
    }
};

struct Wave final : Miniport<Wave, IMiniportWaveRT> {
    KSPIN_LOCK lock{};
    cable::Link link{};
    Wave() { KeInitializeSpinLock(&lock); }
    static bool supports(REFIID id) {
        return IsEqualGUID(id, IID_IMiniport) || IsEqualGUID(id, IID_IMiniportWaveRT);
    }
    static PPCFILTER_DESCRIPTOR description() { return &pins::wave; }
    NTSTATUS STDMETHODCALLTYPE Init(PUNKNOWN, PRESOURCELIST, PPORTWAVERT) override {
        return STATUS_SUCCESS;
    }
    NTSTATUS STDMETHODCALLTYPE GetDeviceDescription(PDEVICE_DESCRIPTION out) override {
        RtlZeroMemory(out, sizeof(*out));
        out->Master = TRUE;
        out->ScatterGather = TRUE;
        out->Dma32BitAddresses = TRUE;
        out->InterfaceType = PCIBus;
        out->MaximumLength = MAXULONG;
        return STATUS_SUCCESS;
    }
    NTSTATUS STDMETHODCALLTYPE NewStream(PMINIPORTWAVERTSTREAM*, PPORTWAVERTSTREAM,
                                         ULONG, BOOLEAN, PKSDATAFORMAT) override;
};

// Positions, mapped buffers and event references are protected by the same
// per-adapter spin lock. Nothing here waits for an application or touches files.
struct Locked {
    Wave& wave;
    KIRQL old;
    explicit Locked(Wave& w) : wave(w) {
        KeAcquireSpinLock(&wave.lock, &old);
        ULONGLONG counter;
        wave.link.advance(KeQueryUnbiasedInterruptTimePrecise(&counter));
    }
    ~Locked() { KeReleaseSpinLock(&wave.lock, old); }
};

struct Stream final : Object<Stream, IMiniportWaveRTStreamNotification> {
    Wave& wave;
    cable::Buffer& side;
    PPORTWAVERTSTREAM port; // The PortCls stream owns this miniport stream.
    PMDL mdl = nullptr;
    PEX_TIMER timer = nullptr;
    PKEVENT notification = nullptr;
    unsigned packet = 0;

    Stream(Wave* w, PPORTWAVERTSTREAM p, bool capture)
        : wave(*w), side(capture ? w->link.capture : w->link.render), port(p) {
        wave.AddRef();
    }
    ~Stream() {
        if (timer) ExDeleteTimer(timer, TRUE, TRUE, nullptr);
        if (mdl) unmap();
        wave.Release();
    }

    static bool supports(REFIID id) {
        return IsEqualGUID(id, IID_IMiniportWaveRTStream) ||
               IsEqualGUID(id, IID_IMiniportWaveRTStreamNotification);
    }
    static void tick(PEX_TIMER, void* context) {
        auto& self = *static_cast<Stream*>(context);
        Locked guard(self.wave);
        if (self.side.running && self.notification)
            KeSetEvent(self.notification, IO_NO_INCREMENT, FALSE);
    }
    NTSTATUS STDMETHODCALLTYPE SetFormat(PKSDATAFORMAT data) override {
        return pins::supported(data) ? STATUS_SUCCESS : STATUS_NO_MATCH;
    }
    NTSTATUS STDMETHODCALLTYPE SetState(KSSTATE state) override {
        if (state < KSSTATE_STOP || state > KSSTATE_RUN) return STATUS_INVALID_PARAMETER;
        Locked guard(wave);
        if (state == KSSTATE_RUN && (!mdl || !side.length)) return STATUS_DEVICE_NOT_READY;
        const bool run = state == KSSTATE_RUN;
        if (run != side.running && packet) {
            if (run) {
                LONGLONG first = cable::nextNotification(side.cursor, packet);
                ExSetTimer(timer, -first, cable::nextNotification(0, packet), nullptr);
            } else ExCancelTimer(timer, nullptr);
        }
        side.running = run;
        if (state == KSSTATE_STOP) side.cursor = 0;
        return STATUS_SUCCESS;
    }
    NTSTATUS STDMETHODCALLTYPE GetPosition(PKSAUDIO_POSITION pos) override {
        Locked guard(wave);
        pos->PlayOffset = pos->WriteOffset = static_cast<ULONGLONG>(side.cursor) * cable::bytes;
        return STATUS_SUCCESS;
    }
    void STDMETHODCALLTYPE GetHWLatency(PKSRTAUDIO_HWLATENCY latency) override {
        RtlZeroMemory(latency, sizeof(*latency));
    }
    NTSTATUS STDMETHODCALLTYPE GetPositionRegister(PKSRTAUDIO_HWREGISTER) override {
        return STATUS_NOT_SUPPORTED;
    }
    NTSTATUS STDMETHODCALLTYPE GetClockRegister(PKSRTAUDIO_HWREGISTER) override {
        return STATUS_NOT_SUPPORTED;
    }
    NTSTATUS STDMETHODCALLTYPE RegisterNotificationEvent(PKEVENT event) override {
        Locked guard(wave);
        if (!event || notification) return STATUS_INVALID_PARAMETER;
        notification = event;
        return STATUS_SUCCESS;
    }
    NTSTATUS STDMETHODCALLTYPE UnregisterNotificationEvent(PKEVENT event) override {
        Locked guard(wave);
        if (event != notification) return STATUS_NOT_FOUND;
        notification = nullptr;
        return STATUS_SUCCESS;
    }

    NTSTATUS allocate(ULONG count, ULONG request, PMDL* result, PULONG size,
                      PULONG offset, MEMORY_CACHING_TYPE* cache) {
        *result = nullptr;
        *size = *offset = 0;
        if (mdl) return STATUS_DEVICE_BUSY;
        ULONG frames = cable::bufferFrames(request, count);
        if (!frames) return STATUS_INVALID_PARAMETER;
        ULONG bytes = frames * cable::bytes;
        PHYSICAL_ADDRESS high{};
        high.QuadPart = MAXLONGLONG;
        PMDL pages = port->AllocatePagesForMdl(high, bytes);
        if (!pages) return STATUS_INSUFFICIENT_RESOURCES;
        if (MmGetMdlByteCount(pages) < bytes) {
            port->FreePagesFromMdl(pages);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        auto* address = static_cast<cable::Frame*>(port->MapAllocatedPages(pages, MmCached));
        if (!address) {
            port->FreePagesFromMdl(pages);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlZeroMemory(address, bytes);
        {
            Locked guard(wave);
            side = {address, frames, 0, false};
            mdl = pages;
            packet = count ? frames / count : 0;
        }
        *cache = MmCached;
        *result = pages;
        *size = bytes;
        return STATUS_SUCCESS;
    }
    NTSTATUS STDMETHODCALLTYPE AllocateAudioBuffer(ULONG request, PMDL* out, PULONG size,
                                                    PULONG offset, MEMORY_CACHING_TYPE* cache) override {
        return allocate(0, request, out, size, offset, cache);
    }
    NTSTATUS STDMETHODCALLTYPE AllocateBufferWithNotification(ULONG count, ULONG request,
            PMDL* out, PULONG size, PULONG offset, MEMORY_CACHING_TYPE* cache) override {
        if (!count) return STATUS_INVALID_PARAMETER;
        return allocate(count, request, out, size, offset, cache);
    }
    void unmap() {
        cable::Frame* address;
        PMDL pages;
        {
            Locked guard(wave);
            address = side.data;
            pages = mdl;
            side = {};
            mdl = nullptr;
            packet = 0;
        }
        port->UnmapAllocatedPages(address, pages);
        port->FreePagesFromMdl(pages);
    }
    void STDMETHODCALLTYPE FreeAudioBuffer(PMDL pages, ULONG) override {
        if (pages && pages == mdl) {
            ExCancelTimer(timer, nullptr);
            unmap();
        }
    }
    void STDMETHODCALLTYPE FreeBufferWithNotification(PMDL pages, ULONG size) override {
        FreeAudioBuffer(pages, size);
    }
};

NTSTATUS Wave::NewStream(PMINIPORTWAVERTSTREAM* out, PPORTWAVERTSTREAM port,
                         ULONG pin, BOOLEAN capture, PKSDATAFORMAT data) {
    *out = nullptr;
    if (pin != (capture ? pins::record : pins::send) || !pins::supported(data))
        return STATUS_NO_MATCH;
    auto* stream = make<Stream>(this, port, capture != FALSE);
    if (!stream) return STATUS_INSUFFICIENT_RESOURCES;
    stream->timer = ExAllocateTimer(Stream::tick, stream, EX_TIMER_HIGH_RESOLUTION);
    if (!stream->timer) {
        stream->Release();
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    *out = stream;
    return STATUS_SUCCESS;
}

NTSTATUS install(PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST resources, PWSTR name,
                 REFCLSID type, PUNKNOWN miniport, PPORT* port) {
    if (!miniport) return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS status = PcNewPort(port, type);
    if (NT_SUCCESS(status)) status = (*port)->Init(device, irp, miniport, nullptr, resources);
    if (NT_SUCCESS(status)) status = PcRegisterSubdevice(device, name, *port);
    miniport->Release();
    return status;
}

NTSTATUS startDevice(PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST resources) {
    WCHAR waveName[] = L"Wave", topologyName[] = L"Topology";
    PPORT wave = nullptr, topology = nullptr;
    NTSTATUS status = install(device, irp, resources, topologyName,
                              CLSID_PortTopology, make<Topology>(), &topology);
    if (NT_SUCCESS(status))
        status = install(device, irp, resources, waveName, CLSID_PortWaveRT, make<Wave>(), &wave);
    if (NT_SUCCESS(status))
        status = PcRegisterPhysicalConnection(device, wave, pins::toSpeaker, topology, pins::fromWave);
    if (NT_SUCCESS(status))
        status = PcRegisterPhysicalConnection(device, topology, pins::toWave, wave, pins::fromMic);
    if (wave) wave->Release();
    if (topology) topology->Release();
    return status;
}
NTSTATUS addDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT device) {
    return PcAddAdapterDevice(driver, device, startDevice, 2, 0);
}
} // namespace

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path) {
    return PcInitializeAdapterDriver(driver, path, addDevice);
}
