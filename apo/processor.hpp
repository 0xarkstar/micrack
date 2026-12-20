#pragma once

#include "channel.hpp"
#include "clean.hpp"
#include "dynamics.hpp"
#include "space.hpp"
#include "tune.hpp"

namespace micapo {
inline float sample(float x) noexcept { return std::isfinite(x) ? std::clamp(x,-1.f,1.f) : 0.f; }

// Independent cursors let two communication apps request different sizes
// and sample rates from the same captured signal. Never wait for the host.
class StreamReader {
    uint64_t pos = 0, discardThrough = 0;
    double phase = 0;
    bool playing = false;
    static Writer::Pair at(Channel& ch, uint64_t i) noexcept {
        uint64_t bits = ch.audio[i % Channel::capacity].load(std::memory_order_relaxed);
        Writer::Pair pair;
        std::memcpy(&pair, &bits, 8);
        return {sample(pair.left), sample(pair.right)};
    }
public:
    void discard(uint64_t end) noexcept {
        playing = false;
        discardThrough = end;
    }
    bool read(Channel& ch, uint64_t gen, float* out, unsigned frames, unsigned channels,
              unsigned hz, uint64_t now) noexcept {
        uint64_t until = ch.end.load();
        auto time = ch.submitted.load();
        if (ch.audioGeneration.load()!=gen) return false;
        if (!time || (time < now && now-time > 150)) {
            discard(until);
            return false;
        }
        double step = 48000.0 / hz;
        uint64_t need = uint64_t(std::ceil(frames*step));
        if (need > Channel::capacity/2) return false;
        if (!playing || pos > until || until-pos > Channel::capacity/2) {
            // Keep one 10 ms period ahead of a normally scheduled callback.
            if (until < discardThrough || until-discardThrough < need+Program::reserve) return false;
            pos = until - (need+Program::reserve);
            phase = 0;
            playing = true;
        }
        auto first = pos;
        for (unsigned i=0; i<frames; ++i) {
            if (pos >= until || (phase > 1e-7 && until-pos < 2)) {
                discard(until);
                ch.underruns.fetch_add(1);
                return false;
            }
            auto a = at(ch, pos);
            auto b = pos+1 < until ? at(ch,pos+1) : a;
            float l = a.left + (b.left-a.left)*float(phase);
            float r = a.right + (b.right-a.right)*float(phase);
            if (channels==1) out[i] = (l+r)*.5f;
            else { out[2*i] = l; out[2*i+1] = r; }
            phase += step;
            auto whole = static_cast<unsigned>(phase);
            phase -= whole;
            pos += whole;
        }
        if (ch.end.load()-first >= Channel::capacity || ch.audioGeneration.load()!=gen) {
            discard(until);
            return false;
        }
        return true;
    }
};

// No factories, file access, user DLLs or allocation in APOProcess. Each
// instance owns its filter history. A preset has at most two limiters and
// one instance of every other DSP, verified by Program::valid().
class Processor {
    rackfx::Limit limit[2];
    rackfx::Clean clean;
    rackfx::Gate gate;
    rackfx::Tune tune;
    rackfx::Echo echo;
    rackfx::Space space;
    rackfx::RNNoise rnnoise;
    StreamReader stream;
    Program p{};
    unsigned rate = 0;
    bool muted = false;
    uint64_t generation = 0, updated = 0, previousStream = 0;

    template<class Effect>
    static void run(Effect& fx, const Slot& slot, float* a, float* b, int n) noexcept {
        float values[9];
        int i = 0;
        for (auto& spec : Effect::params) {
            values[i] = spec.plain(slot.values[i]);
            ++i;
        }
        if (slot.bypass) {
            float l[256]{}, r[256]{};
            fx.process(l,r,l,r,n,values);
        } else fx.process(a,b,a,b,n,values);
    }
    void native(const float* in, float* out, unsigned frames, unsigned channels) noexcept {
        float l[256], r[256];
        while (frames) {
            unsigned n = std::min(frames,256u);
            for (unsigned i=0; i<n; ++i) {
                l[i] = sample(in[i*channels]);
                r[i] = channels==2 ? sample(in[2*i+1]) : l[i];
            }
            unsigned limiter=0;
            for (const auto& s : p.slot) {
                switch (s.id) {
                    case VoiceFx::limit: run(limit[limiter++],s,l,r,n); break;
                    case VoiceFx::gate: run(gate,s,l,r,n); break;
                    case VoiceFx::clean: run(clean,s,l,r,n); break;
                    case VoiceFx::tune: run(tune,s,l,r,n); break;
                    case VoiceFx::echo: run(echo,s,l,r,n); break;
                    case VoiceFx::space: run(space,s,l,r,n); break;
                    case VoiceFx::rnnoise: if (!s.bypass) run(rnnoise,s,l,r,n); break;
                    case VoiceFx::empty: break;
                }
            }
            for (unsigned i=0; i<n; ++i) {
                if (channels==1) out[i] = sample(.5f*(l[i]+r[i])*p.gain);
                else { out[2*i] = sample(l[i]*p.gain); out[2*i+1] = sample(r[i]*p.gain); }
            }
            in += n*channels;
            out += n*channels;
            frames -= n;
        }
    }
    void start(unsigned hz, uint64_t gen) noexcept {
        stream = {};
        unsigned limiter = 0;
        if (p.route == Route::local) for (auto& s : p.slot) {
            switch(s.id) {
                case VoiceFx::limit: limit[limiter++].reset(hz); break;
                case VoiceFx::gate: gate.reset(hz); break;
                case VoiceFx::clean: clean.reset(hz); break;
                case VoiceFx::tune: tune.reset(hz); break;
                case VoiceFx::echo: echo.reset(hz); break;
                case VoiceFx::space: space.reset(hz); break;
                case VoiceFx::rnnoise: rnnoise.reset(hz); break;
                case VoiceFx::empty: break;
            }
        }
        rate = hz;
        generation = gen;
    }
public:
    void prepare(unsigned hz) noexcept { clean.reset(hz); rnnoise.reset(hz); }
    void reset() noexcept { generation=updated=0; muted=false; }
    bool process(Channel* ch, const float* in, float* out, unsigned frames, unsigned channels,
                 unsigned hz, bool silent, uint64_t now) noexcept {
        if (!out || !frames) return false;
        size_t count = size_t(frames)*channels;
        auto silence = [&]() { std::fill_n(out,count,0.f); return false; };
        auto pass = [&]() {
            reset();
            if (!in || silent) return silence();
            if (in!=out) std::memmove(out,in,count*sizeof(float));
            return true;
        };
        if (!ch || !channels || channels>2 || hz<8000 || hz>192000) return pass();
        Program latest;
        uint64_t gen = 0;
        if (ch->read(latest,gen,now)) {
            bool change = latest.route!=p.route || rate!=hz || gen!=generation;
            for (int i=0; i<7; ++i) {
                change |= latest.slot[i].id!=p.slot[i].id;
                // A short bypass must discard the entire buffered speech frame.
                if (p.slot[i].id==VoiceFx::rnnoise && !p.slot[i].bypass && latest.slot[i].bypass)
                    rnnoise.reset(hz);
            }
            p=latest;
            if (change) {
                start(hz,gen);
                if (p.route==Route::stream) {
                    if (previousStream==gen) stream.discard(ch->end.load());
                    previousStream=gen;
                }
            }
            updated=now;
        } else if (!generation || ch->generation.load()!=generation || now-updated>250 || rate!=hz) {
            return pass();
        }
        ch->heard.store(now);
        // Respect silence supplied by the engine, including device mute.
        if (!in || silent) {
            if (p.route==Route::stream) stream.discard(ch->end.load());
            muted = true;
            return silence();
        }
        if (muted && p.route==Route::local) start(hz,generation);
        muted = false;
        if (p.route==Route::local) native(in,out,frames,channels);
        else if (!stream.read(*ch,generation,out,frames,channels,hz,now)) return silence();
        if (ch->generation.load()!=generation) return silence();
        ch->received.store(now);
        return true;
    }
};
} // namespace micapo
