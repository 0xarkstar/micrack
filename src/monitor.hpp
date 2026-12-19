#pragma once

#include "queue.hpp"
#include <climits>
#include <cstdint>

namespace mic {
enum class MonitorMode { off, dry, wet };

// One capture producer and one headphone consumer. Publish complete packets
// and never overwrite frames the other worker may still be reading.
class MonitorQueue {
    struct Frame { Stereo dry, wet; uint64_t captured100ns; };
    static constexpr unsigned capacity = 16384;
    Frame data[capacity];
    std::atomic<uint64_t> written{0}, consumed{0}, mutedThrough{0};
    std::atomic<bool> overrun{false};
    AudioClock clock;

    template<class Target> struct Split {
        Target* send;
        Frame* data;
        uint64_t index;
        const float* input;
        unsigned channels;
        uint64_t packet100ns;
        unsigned offset = 0;

        void push(Stereo wet) {
            if (send) send->push(wet);
            if (!data) return;
            Stereo dry{};
            if (input) {
                dry.left = finite(input[0]);
                dry.right = channels == 1 ? dry.left : finite(input[1]);
                input += channels;
            }
            // WASAPI timestamps the first frame of each packet. A render
            // block can start anywhere in it, including after a clock slip.
            auto stamp = packet100ns ? packet100ns + offset * 10000000ULL / rate : 0;
            data[index++ % capacity] = {dry, wet, stamp};
            ++offset;
        }
    };

public:
    // Producer only. A null send means the headphones are the sole output.
    // Rack reads (but never modifies) the capture buffer.
    bool process(Rack& rack, const float* input, unsigned channels, unsigned frames,
                 AudioQueue* send, bool enabled = true, uint64_t packet100ns = 0) {
        return processTo(rack, input, channels, frames, send, enabled, packet100ns);
    }

    template<class Target>
    bool processTo(Rack& rack, const float* input, unsigned channels, unsigned frames,
                   Target* send, bool enabled, uint64_t packet100ns) {
        auto start = written.load(std::memory_order_relaxed);
        auto used = start - consumed.load(std::memory_order_acquire);
        bool fits = frames <= capacity - used;
        // Keep the two device clocks advancing through a short mute. Publish
        // the cut before the cursor, so no reader ever sees uninitialized
        // slots or discards fresh audio captured after the mute.
        if (!enabled) mutedThrough.store(fits ? start + frames : start, std::memory_order_release);
        else if (!fits) overrun.store(true, std::memory_order_release);
        if (packet100ns > INT64_MAX) packet100ns = 0;
        Split<Target> split{send, fits && enabled ? data : nullptr, start, input, channels, packet100ns};
        rack.process(input, channels, frames, split);
        if (fits) written.store(start + frames, std::memory_order_release);
        return fits && enabled;
    }

    // Consumer only. Select the signal at playback, even for queued frames.
    // Return the first source timestamp only for a complete, unmuted block.
    unsigned gaps = 0;
    uint64_t read(float* out, unsigned channels, unsigned frames, unsigned period, MonitorMode mode, float gain) {
        bool lost = overrun.exchange(false, std::memory_order_acquire);
        auto end = written.load(std::memory_order_acquire);
        if (lost || mode == MonitorMode::off || !(gain > 0)) {
            if (lost) ++gaps;
            consumed.store(end, std::memory_order_release);
            clock = {};
            std::fill_n(out, frames * channels, 0.f);
            return 0;
        }
        auto start = consumed.load(std::memory_order_relaxed);
        auto cut = mutedThrough.load(std::memory_order_acquire);
        unsigned before = gaps;
        gain = std::min(gain, 1.f);
        unsigned count = clock.read(out, channels, frames, end - start, period, gaps,
            [&](unsigned i) {
                if (start + i < cut) return Stereo{};
                const Frame& f = data[(start + i) % capacity];
                Stereo s = mode == MonitorMode::dry ? f.dry : f.wet;
                return Stereo{std::clamp(s.left * gain, -1.f, 1.f),
                              std::clamp(s.right * gain, -1.f, 1.f)};
            });
        auto stamp = count && gaps == before && start >= cut ? data[start % capacity].captured100ns : 0;
        consumed.store(start + count, std::memory_order_release);
        return stamp;
    }

    // Age at submission plus audio already waiting in the render endpoint.
    // Counter ticks are raw QPC units. Avoid overflowing an integer product
    // on long uptimes, and reject ages beyond the monitor ring's duration.
    static unsigned delayUs(uint64_t captured100ns, int64_t counter, int64_t frequency, unsigned pending) {
        if (!captured100ns || counter <= 0 || frequency <= 0) return 0;
        double age = counter * 10000000.0 / frequency - captured100ns;
        if (age < 0 || age > capacity * 10000000.0 / rate) return 0;
        double us = age / 10 + pending * 1000000.0 / rate;
        return us < UINT_MAX ? static_cast<unsigned>(us + 0.5) : 0;
    }
};
} // namespace mic
