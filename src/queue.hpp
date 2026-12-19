#pragma once

#include "rack.hpp"

namespace mic {
// Each render endpoint interpolates independently to keep about one
// engine period of spare audio queued. Return the number of frames consumed.
class AudioClock {
    double phase = 0, drift = 0, lowWater = 0;
    bool primed = false;

public:
    template<class Sample>
    unsigned read(float* out, unsigned channels, unsigned frames, unsigned used,
                  unsigned reserve, unsigned& gaps, Sample sample) {
        if (!primed && used < frames + reserve) {
            std::fill_n(out, frames * channels, 0.f);
            return 0;
        }
        primed = true;
        // A burst of delayed playback callbacks can temporarily make a
        // healthy queue look overfull. Follow its low-water mark instead
        // of treating all frames in the burst as long-term clock drift.
        double error = (static_cast<double>(used) - frames - reserve) / reserve;
        lowWater = std::min(error, lowWater + (error - lowWater) * 0.02);
        drift += (lowWater - drift) * 0.02;
        double step = 1.0 + std::clamp(drift * 0.001, -0.002, 0.002);
        unsigned consumed = 0;
        for (unsigned i = 0; i < frames; ++i) {
            if (used - consumed < 2) {
                ++gaps;
                primed = false;
                phase = drift = lowWater = 0;
                std::fill_n(out, (frames - i) * channels, 0.f);
                break;
            }
            auto a = sample(consumed), b = sample(consumed + 1);
            float l = a.left + static_cast<float>(phase) * (b.left - a.left);
            float r = a.right + static_cast<float>(phase) * (b.right - a.right);
            if (channels == 1) {
                *out++ = (l + r) * 0.5f;
            } else {
                *out++ = l;
                *out++ = r;
            }
            phase += step;
            auto advance = static_cast<unsigned>(phase);
            phase -= advance;
            consumed += advance;
        }
        return consumed;
    }
};

// Capture and the main output share a single worker.
class AudioQueue {
    static constexpr unsigned capacity = rate / 4;
    Stereo data[capacity]{};
    unsigned head = 0, used = 0, reserve;
    AudioClock clock;

public:
    unsigned gaps = 0;
    explicit AudioQueue(unsigned period) : reserve(period) {}
    unsigned size() const { return used; }

    void push(Stereo frame) {
        if (used == capacity) {
            head = (head + 1) % capacity;
            --used;
            ++gaps;
        }
        data[(head + used) % capacity] = frame;
        ++used;
    }

    void read(float* out, unsigned channels, unsigned frames) {
        unsigned consumed = clock.read(out, channels, frames, used, reserve, gaps,
            [&](unsigned i) { return data[(head + i) % capacity]; });
        head = (head + consumed) % capacity;
        used -= consumed;
    }
};
} // namespace mic
