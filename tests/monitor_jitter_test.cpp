#undef NDEBUG
#include "monitor.hpp"
#include <cassert>
#include <cstdio>

using namespace mic;

// Reproduce independent 128-frame callbacks with the capture worker
// between 2 and 6 packets ahead. Scheduling is deterministic on any CPU.
unsigned run(bool mute) {
    Rack rack;
    AudioQueue send(128);
    MonitorQueue monitor;
    float input[128], main[256], out[256];
    std::fill_n(input, 128, 0.5f);
    int rendered = 0;
    for (int packet = 1; packet <= 30000; ++packet) {
        bool enabled = !mute || packet % 503;
        monitor.process(rack, input, 1, 128, &send, enabled);
        if (packet > 1) {
            send.read(main, 2, 128);
            assert(main[0] == 0.5f && main[255] == 0.5f && !send.gaps);
        }
        // Bursts of four render requests, and a final drain to 2 packets ahead.
        if (packet - rendered < 6 && packet != 30000) continue;
        while (packet - rendered > 2) {
            monitor.read(out, 2, 128, 128, MonitorMode::dry, 1.f);
            if (!mute) assert(out[0] == 0.5f);
            ++rendered;
        }
    }
    std::printf("30000 packets, mute=%d: %u monitor gaps, %u send gaps\n", mute, monitor.gaps, send.gaps);
    return monitor.gaps;
}

int main() {
    auto normal = run(false);
    auto muted = run(true);
    std::fflush(stdout);
    assert(!normal && !muted);

    // A short mute can start and end before the next render request.
    // Discard speech before the mute, never discard later fresh packets.
    Rack rack;
    MonitorQueue monitor;
    float input[128], output[128];
    std::fill_n(input, 128, -0.5f);
    monitor.process(rack, input, 1, 128, nullptr);
    monitor.process(rack, input, 1, 128, nullptr, false);
    std::fill_n(input, 128, 0.75f);
    for (int i = 0; i < 3; ++i) monitor.process(rack, input, 1, 128, nullptr);
    for (int i = 0; i < 3; ++i) {
        monitor.read(output, 1, 128, 128, MonitorMode::dry, 1.f);
        for (float sample : output) assert(sample >= 0);
        if (i == 2) assert(output[64] == 0.75f);
    }
}
