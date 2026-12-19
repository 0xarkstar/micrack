#pragma once

#include "section.hpp"
#include "processor.hpp"
#include <new>

namespace micapo {
class Receiver {
    Section section;
    Processor* processor = nullptr;
    HMODULE engine = nullptr;
    using Allocate = HRESULT (WINAPI*)(size_t, void**);
    using Free = HRESULT (WINAPI*)(void*);
    Free release = nullptr;
public:
    // Allocate the DSP state before LockForProcess, using the Windows
    // audio engine's locked allocator. Failure leaves this stream dry.
    bool open(const GUID& endpoint) {
        if (!section.open(endpoint,true)) return false;
        engine = LoadLibraryExW(L"audioeng.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (engine) {
            auto allocate = reinterpret_cast<Allocate>(GetProcAddress(engine, "AERT_Allocate"));
            release = reinterpret_cast<Free>(GetProcAddress(engine, "AERT_Free"));
            void* memory = nullptr;
            if (allocate && release && SUCCEEDED(allocate(sizeof(Processor), &memory)) && memory) {
                processor = new (memory) Processor;
                return true;
            }
        }
        close();
        return false;
    }
    void prepare(unsigned hz) noexcept { processor->prepare(hz); }
    void reset() noexcept { if (processor) processor->reset(); }
    void close() {
        if (processor) {
            processor->~Processor();
            release(processor);
            processor = nullptr;
        }
        if (engine) FreeLibrary(engine);
        engine = nullptr;
        section.close();
    }
    uint64_t delay100ns(unsigned rate) const noexcept {
        Program p;
        uint64_t id;
        auto* ch = section.get();
        return ch && ch->read(p,id,GetTickCount64()) ? p.delay100ns(rate) : 0;
    }
    bool process(const float* in, float* out, unsigned frames, unsigned channels,
                 unsigned sampleRate, bool inputSilent) noexcept {
        return processor->process(section.get(),in,out,frames,channels,sampleRate,inputSilent,GetTickCount64());
    }
};
} // namespace micapo
