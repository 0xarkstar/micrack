#pragma once
#include <string.h>

// One 32-bit word carries two signed 16-bit PCM samples. Both WaveRT
// endpoints use the same 48 kHz clock, even if their buffers differ.
namespace cable {
using Frame = unsigned;
using Tick = unsigned long long;
static_assert(sizeof(Frame) == 4);
constexpr unsigned rate = 48000;
constexpr unsigned bytes = sizeof(Frame);

// WaveRT accepts one or two notifications per buffer. Round up so that
// every packet starts on a frame boundary and the engine gets its request.
constexpr unsigned bufferFrames(unsigned request, unsigned notifications) {
    if (!request || request > rate * bytes || notifications > 2) return 0;
    unsigned packets = notifications ? notifications : 1;
    unsigned frames = (request + packets * bytes - 1) / (packets * bytes);
    if (notifications && frames < rate / 1000) frames = rate / 1000;
    return frames * packets;
}

constexpr Tick nextNotification(unsigned cursor, unsigned packet) {
    unsigned left = packet - (cursor % packet);
    return (left * 10000000ULL + rate - 1) / rate;
}

struct Buffer {
    Frame* data = nullptr;
    unsigned length = 0;
    unsigned cursor = 0;
    bool running = false;

    void skip(Tick frames) {
        cursor = static_cast<unsigned>((cursor + frames) % length);
    }
    unsigned available() const { return length - cursor; }
};

struct Link {
    Buffer render, capture;
    Tick last = 0;

    // Convert absolute 100 ns ticks to frames without losing fractions
    // across successive position queries, or overflowing on long uptimes.
    static Tick clock(Tick now) {
        return (now / 625) * 3 + (now % 625) * 3 / 625;
    }
    void advance(Tick now) {
        Tick target = clock(now);
        if (target <= last) return;
        Tick count = target - last;
        last = target;
        if (!capture.running) {
            if (render.running) render.skip(count);
            return;
        }

        // Only the most recent capture ring remains visible. Read at most
        // one render cycle, then supply silence instead of repeating samples.
        Tick valid = render.running ? render.length : 0;
        if (count > capture.length) {
            Tick skipped = count - capture.length;
            capture.skip(skipped);
            if (render.running) render.skip(skipped);
            valid = valid > skipped ? valid - skipped : 0;
            count -= skipped;
        }
        while (count) {
            unsigned n = static_cast<unsigned>(count);
            if (n > capture.available()) n = capture.available();
            if (valid) {
                if (n > valid) n = static_cast<unsigned>(valid);
                if (n > render.available()) n = render.available();
                memcpy(capture.data + capture.cursor, render.data + render.cursor, n * bytes);
                valid -= n;
            } else {
                memset(capture.data + capture.cursor, 0, n * bytes);
            }
            if (render.running) render.skip(n);
            capture.skip(n);
            count -= n;
        }
    }
};
} // namespace cable
