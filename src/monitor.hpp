#pragma once

#include "queue.hpp"

namespace mic {
enum class MonitorMode { off, dry, wet };

// One capture producer and one headphone consumer. Publish complete packets
// and never overwrite frames the other worker may still be reading.
class MonitorQueue {
    struct Frame { Stereo dry, wet; };
    static constexpr unsigned capacity = 16384;
    Frame data[capacity];
    std::atomic<uint64_t> written{0}, consumed{0}, mutedThrough{0};
    std::atomic<bool> overrun{false};
    AudioClock clock;

    struct Split {
        AudioQueue* send;
        Frame* data;
        uint64_t index;
        const float* input;
        unsigned channels;

        void push(Stereo wet) {
            if (send) send->push(wet);
            if (!data) return;
            Stereo dry{};
            if (input) {
                dry.left = finite(input[0]);
                dry.right = channels == 1 ? dry.left : finite(input[1]);
                input += channels;
            }
            data[index++ % capacity] = {dry, wet};
        }
    };

public:
    // Producer only. A null send means the headphones are the sole output.
    // Rack reads (but never modifies) the capture buffer.
    void process(Rack& rack, const float* input, unsigned channels, unsigned frames,
                 AudioQueue* send, bool enabled = true) {
        auto start = written.load(std::memory_order_relaxed);
        auto used = start - consumed.load(std::memory_order_acquire);
        bool fits = frames <= capacity - used;
        // Keep the two device clocks advancing through a short mute. Publish
        // the cut before the cursor, so no reader ever sees uninitialized
        // slots or discards fresh audio captured after the mute.
        if (!enabled) mutedThrough.store(fits ? start + frames : start, std::memory_order_release);
        else if (!fits) overrun.store(true, std::memory_order_release);
        Split split{send, fits && enabled ? data : nullptr, start, input, channels};
        rack.process(input, channels, frames, split);
        if (fits) written.store(start + frames, std::memory_order_release);
    }

    // Consumer only. Select the signal at playback, even for queued frames.
    unsigned gaps = 0;
    void read(float* out, unsigned channels, unsigned frames, unsigned period, MonitorMode mode, float gain) {
        bool lost = overrun.exchange(false, std::memory_order_acquire);
        auto end = written.load(std::memory_order_acquire);
        if (lost || mode == MonitorMode::off || !(gain > 0)) {
            if (lost) ++gaps;
            consumed.store(end, std::memory_order_release);
            clock = {};
            std::fill_n(out, frames * channels, 0.f);
            return;
        }
        auto start = consumed.load(std::memory_order_relaxed);
        auto cut = mutedThrough.load(std::memory_order_acquire);
        gain = std::min(gain, 1.f);
        unsigned count = clock.read(out, channels, frames, end - start, period, gaps,
            [&](unsigned i) {
                if (start + i < cut) return Stereo{};
                const Frame& f = data[(start + i) % capacity];
                Stereo s = mode == MonitorMode::dry ? f.dry : f.wet;
                return Stereo{std::clamp(s.left * gain, -1.f, 1.f),
                              std::clamp(s.right * gain, -1.f, 1.f)};
            });
        consumed.store(start + count, std::memory_order_release);
    }
};
} // namespace mic
