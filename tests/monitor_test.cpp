#undef NDEBUG
#include "monitor.hpp"
#include <cassert>
#include <cstdio>

using namespace mic;

static void checkDelay(MonitorQueue& queue) {
    Rack rack;
    float in[960]{}, out[480];
    // 100 ns capture timestamps, a 30 MHz counter, and a long system uptime.
    constexpr uint64_t first = 30000000000000ULL;
    constexpr int64_t now = (first + 150000) * 3;
    constexpr int64_t frequency = 30000000;
    auto read = [&](MonitorMode mode = MonitorMode::dry, float gain = 1) {
        return queue.read(out, 1, 240, 240, mode, gain);
    };
    assert(!read(MonitorMode::off));
    queue.process(rack, in, 1, 240, nullptr, true, first);
    assert(!read()); // priming
    queue.process(rack, in, 1, 720, nullptr, true, first + 50000);
    auto stamp = read();
    assert(stamp == first);
    assert(MonitorQueue::delayUs(stamp, now, frequency, 240) == 20000);
    assert(MonitorQueue::delayUs(stamp, now, frequency, 1) == 15021);
    assert(read(MonitorMode::wet) == first + 50000);
    assert(read() == first + 100000); // partway through the second packet
    assert(!queue.read(out, 1, 480, 240, MonitorMode::dry, 1)); // partial underrun
    assert(!read(MonitorMode::off));

    assert(!MonitorQueue::delayUs(0, now, frequency, 240));
    assert(!MonitorQueue::delayUs(first, now, 0, 240));
    assert(!MonitorQueue::delayUs(first, 0, frequency, 240));
    assert(!MonitorQueue::delayUs(first + 150001, now, frequency, 240));
    assert(!MonitorQueue::delayUs(first - 10000000, now, frequency, 0));
    queue.process(rack, in, 1, 960, nullptr, true, 0);
    assert(!read() && !read()); // invalid packet timestamps stay invalid at every offset
    assert(!read(MonitorMode::off));
    queue.process(rack, in, 1, 240, nullptr, true, first);
    queue.process(rack, in, 1, 240, nullptr, false, first + 50000);
    queue.process(rack, in, 1, 720, nullptr, true, first + 100000);
    assert(!read() && !read()); // both sides of the mute cutoff
    assert(read() == first + 100000);
    assert(!read(MonitorMode::wet, 0));
}

// Compare with a single pass through a second, stateful filter. Reprocessing
// for the headphones would change the filter history in subsequent packets.
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    assert(argc == 3);
    Rack rack, reference;
    for (auto* r : {&rack, &reference}) {
        auto fx = std::make_unique<Plugin>();
        assert(fx->load(argv[1]) == Plugin::Error::ok);
        r->plugins.push_back(std::move(fx));
        // The live chain uses a VST3 gain of 50% after the VST2 low cut.
        // The reference applies the same gain without the second plug-in.
        if (r == &rack) {
            auto modern = std::make_unique<Plugin>();
            assert(modern->load(argv[2]) == Plugin::Error::ok);
            r->plugins.push_back(std::move(modern));
        }
        r->gain = r == &rack ? 0.5f : 0.25f;
        r->activate(true);
    }
    AudioQueue send(480), baseline(480);
    MonitorQueue monitor;
    float input[1920], actual[962], expected[960], phones[962];
    for (int i = 0; i < 960; ++i) {
        input[2 * i] = i % 2 ? 0.75f : 0.25f;
        input[2 * i + 1] = -0.5f;
    }
    int frames = 960;
    float gain = 1;
    for (auto mode : {MonitorMode::wet, MonitorMode::dry, MonitorMode::wet, MonitorMode::off}) {
        monitor.process(rack, input, 2, frames, &send, mode != MonitorMode::off);
        reference.process(input, 2, frames, baseline);
        send.read(actual, 2, 480);
        baseline.read(expected, 2, 480);
        monitor.read(phones, 2, 480, 480, mode, gain);
        for (int i = 0; i < 960; ++i) {
            assert(actual[i] == expected[i]);
            float source = mode == MonitorMode::wet ? actual[i] :
                           mode == MonitorMode::dry ? input[i] : 0;
            assert(phones[i] == gain * source);
        }
        assert(send.size() == 480 && !send.gaps && !monitor.gaps);
        gain *= 0.5f;
        frames = 480;
    }
    rack.activate(false);
    reference.activate(false);
    rack.plugins.clear();

    // Off and zero volume discard buffered speech. Resume with fresh mono
    // samples and a different device period, then test a mono render endpoint.
    AudioQueue other(240);
    std::fill_n(input, 480, 0.5f);
    monitor.process(rack, input, 1, 480, &other);
    monitor.read(phones, 2, 240, 240, MonitorMode::dry, 0.5f);
    for (int i = 0; i < 480; ++i) assert(phones[i] == 0.25f);
    monitor.read(phones, 1, 240, 240, MonitorMode::wet, 0);
    for (int i = 0; i < 240; ++i) assert(phones[i] == 0);
    monitor.process(rack, nullptr, 1, 480, &other);
    monitor.read(phones, 1, 240, 240, MonitorMode::dry, 1);
    for (int i = 0; i < 240; ++i) assert(phones[i] == 0);
    monitor.read(phones, 1, 240, 240, MonitorMode::off, 1);
    for (int i = 0; i < 480; ++i) {
        input[2 * i] = 0.75f;
        input[2 * i + 1] = -0.25f;
    }
    monitor.process(rack, input, 2, 480, &other);
    monitor.read(phones, 1, 240, 240, MonitorMode::wet, 0.5f);
    for (int i = 0; i < 240; ++i) assert(phones[i] == 0.0625f);
    // Turn monitoring off and back on between two headphone callbacks.
    monitor.process(rack, nullptr, 1, 240, &other, false);
    monitor.read(phones, 1, 240, 240, MonitorMode::dry, 1);
    for (int i = 0; i < 240; ++i) assert(phones[i] == 0);
    assert(!monitor.gaps);

    // Headphones alone. Metering stays active while the monitor is off.
    monitor.process(rack, input, 2, 480, nullptr, false);
    assert(rack.inputPeak == 0.75f && rack.outputPeak == 0.375f);
    monitor.read(phones, 2, 240, 240, MonitorMode::off, 1);
    for (int i = 0; i < 480; ++i) assert(phones[i] == 0);
    monitor.process(rack, input, 2, 480, nullptr);
    monitor.read(phones, 2, 240, 240, MonitorMode::dry, 0.5f);
    assert(phones[0] == 0.375f && phones[479] == -0.125f);
    monitor.process(rack, input, 2, 240, nullptr);
    monitor.read(phones, 2, 240, 240, MonitorMode::wet, 0.25f);
    assert(phones[0] == 0.09375f && phones[479] == -0.03125f && !monitor.gaps);
    monitor.read(phones, 2, 240, 240, MonitorMode::off, 1);
    float hot[] = {1.5f, -2.5f, INFINITY, NAN, 0, 0};
    monitor.process(rack, hot, 2, 3, nullptr);
    monitor.read(phones, 2, 2, 1, MonitorMode::dry, 0.5f);
    assert(phones[0] == 0.75f && phones[1] == -1 && phones[2] == 0 && phones[3] == 0);

    // Opposite clock errors must not pull the other endpoint's audio.
    AudioQueue main(480);
    MonitorQueue headset;
    std::fill_n(input, 480, 0.5f);
    headset.process(rack, input, 1, 480, &main);
    for (int tick = 0; tick < 12000; ++tick) {
        headset.process(rack, input, 1, 480, &main);
        int drift = tick % 10 == 9;
        main.read(actual, 2, 480 + drift);
        headset.read(phones, 2, 480 - drift, 480, MonitorMode::dry, 0.75f);
        assert(actual[0] == 0.25f && actual[2 * (480 + drift) - 1] == 0.25f);
        assert(phones[0] == 0.375f && phones[2 * (480 - drift) - 1] == 0.375f);
    }
    assert(!main.gaps && !headset.gaps);

    // A stalled monitor cannot stall or overflow the main output.
    for (int tick = 0; tick < 100; ++tick) {
        headset.process(rack, input, 1, 480, &main);
        main.read(actual, 2, 480);
        assert(actual[0] == 0.25f && actual[959] == 0.25f);
    }
    headset.read(phones, 2, 480, 480, MonitorMode::wet, 1);
    assert(!main.gaps && headset.gaps && phones[0] == 0);
    std::fill_n(input, 960, -0.5f);
    headset.process(rack, input, 1, 960, &main);
    headset.read(phones, 2, 480, 480, MonitorMode::wet, 1);
    assert(phones[0] == -0.25f && phones[959] == -0.25f);
    checkDelay(monitor);
    std::puts("PASS: VST2 + VST3, standalone/dual monitoring, live switch, mute, gain, mono, clocks, recovery and delay");
}
