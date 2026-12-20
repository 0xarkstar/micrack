#pragma once

#include "rnnoise.hpp"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace micapo {

// Fixed layout shared between x64 processes, one writer and one reader per
// capture stream. No addresses, handles, file names or executable data here.
enum class VoiceFx : uint32_t { empty, limit, clean, gate, tune, echo, space, rnnoise };
enum class Route : uint32_t { local = 1, stream = 2 };
struct Slot {
    VoiceFx id = VoiceFx::empty;
    uint32_t bypass = 0;
    float values[9]{};
};
struct Program {
    Route route = Route::local;
    float gain = 1;
    uint32_t streamDelay = 0;
    Slot slot[7]{};
    static constexpr unsigned reserve = 480;
    uint64_t delay100ns(unsigned hz) const noexcept {
        if (hz < 8000 || hz > 192000) return 0;
        uint64_t frames = 0;
        if (route == Route::stream) {
            hz = 48000;
            frames = uint64_t(streamDelay) + reserve;
        } else for (const auto& s : slot) {
            if (s.bypass) continue;
            if (s.id == VoiceFx::clean) frames += hz > 60000 ? 1024 : 512;
            if (s.id == VoiceFx::tune) frames += (hz * 14 + 500) / 1000;
            if (s.id == VoiceFx::rnnoise) frames += rackfx::RNNoise::latencyAt(hz);
        }
        return (frames * 10000000 + hz/2) / hz;
    }
    bool valid() const noexcept {
        if (!(gain >= 0 && gain <= 4) || (route != Route::local && route != Route::stream))
            return false;
        constexpr unsigned count = static_cast<unsigned>(VoiceFx::rnnoise) + 1;
        unsigned seen[count]{};
        for (const auto& s : slot) {
            auto n = static_cast<unsigned>(s.id);
            if (n >= count || s.bypass > 1) return false;
            if (n && ++seen[n] > (s.id == VoiceFx::limit ? 2u : 1u)) return false;
            for (float v : s.values) if (!(v >= 0 && v <= 1)) return false;
        }
        return true;
    }
};

using Word = std::atomic<uint64_t>;
static_assert(Word::is_always_lock_free && sizeof(Word) == 8);
static_assert(std::atomic<uint32_t>::is_always_lock_free && sizeof(Program) == 320);

struct Channel {
    static constexpr unsigned capacity = 8192;
    Word sequence{0}, generation{0}, refresh{0}, heard{0};
    std::atomic<uint32_t> settings[sizeof(Program)/4]{};
    Word audioGeneration{0}, end{0}, submitted{0}, received{0}, underruns{0};
    Word audio[capacity]{};

    void publish(const Program& p, uint64_t id, uint64_t now) noexcept {
        uint32_t values[sizeof(Program)/4];
        std::memcpy(values, &p, sizeof(p));
        // An interrupted writer can leave the old sequence odd.
        auto v = sequence.load() | 1;
        sequence.store(v);
        for (unsigned i=0; i<sizeof(p)/4; ++i) settings[i].store(values[i]);
        generation.store(id);
        refresh.store(now);
        sequence.store(v+1);
    }
    void stop() noexcept {
        generation.store(0);
        audioGeneration.store(0);
        end.store(0);
        refresh.store(0);
        heard.store(0);
        received.store(0);
        submitted.store(0);
        underruns.store(0);
        for (auto& s : audio) s.store(0);
    }
    bool read(Program& p, uint64_t& id, uint64_t now) const noexcept {
        const auto seq = sequence.load();
        const auto stamp = refresh.load();
        if ((seq & 1) || !stamp || (now > stamp && now-stamp > 1000)) return false;
        const auto session = generation.load();
        if (!session) return false;
        uint32_t values[sizeof(Program)/4];
        for (unsigned i=0; i<sizeof(p)/4; ++i) values[i] = settings[i].load();
        if (seq != sequence.load() || session != generation.load()) return false;
        Program next;
        std::memcpy(&next, values, sizeof(next));
        if (!next.valid()) return false;
        id = session;
        p = next;
        return true;
    }
};

// The app publishes only the processed result of an independent WASAPI RAW
// capture. It never publishes a capture that could include the stream effect.
class Writer {
    Channel* channel = nullptr;
    uint64_t generation = 0, index = 0;
public:
    void begin(Channel* shared, uint64_t id) noexcept {
        if (channel == shared && generation == id) return;
        channel = shared;
        generation = id;
        index = 0;
        if (channel) {
            channel->audioGeneration.store(0);
            channel->end.store(0);
        }
    }
    struct Pair { float left, right; };
    void push(Pair pair) noexcept {
        if (!channel) return;
        static_assert(sizeof(pair) == 8);
        uint64_t word;
        std::memcpy(&word, &pair, 8);
        channel->audio[index++ % Channel::capacity].store(word, std::memory_order_relaxed);
    }
    void commit(uint64_t now) noexcept {
        if (!channel) return;
        channel->end.store(index);
        channel->submitted.store(now);
        channel->audioGeneration.store(generation);
    }
};
} // namespace micapo
