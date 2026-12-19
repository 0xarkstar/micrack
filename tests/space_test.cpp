#undef NDEBUG
#include "space.hpp"
#include <cassert>
#include <iterator>
#include <memory>
#include <vector>

using namespace rackfx;

using Samples = std::vector<float>;

template<class Effect>
void render(Effect& effect, Samples& l, Samples& r, const float* p) {
    int n = static_cast<int>(l.size());
    for (int i = 0; i < n;) {
        int frames = std::min(n - i, 1 + i % 509);
        effect.process(&l[i], &r[i], &l[i], &r[i], frames, p);
        i += frames;
    }
}

void echoTest(int rate) {
    auto echo = std::make_unique<Echo>();
    assert(echo->latency() == 0);
    for (int ms : {10, 123, 1500}) {
        int delay = static_cast<int>(std::lround(rate * ms / 1000.));
        for (int ping : {0, 1}) {
            float p[] = {float(ms), 50, 75, float(ping)};
            echo->reset(rate);
            Samples l(3 * delay + 1), r(l.size());
            l[0] = 1;
            r[0] = -.5f;
            render(*echo, l, r, p);
            assert(l[0] == .25f && r[0] == -.125f);
            float wet = .75f;
            for (int i = 1; i <= 3 * delay; ++i) {
                if (i % delay == 0) {
                    assert(l[i] == (ping ? (i == 2 * delay ? 0 : .25f * wet) : wet));
                    assert(r[i] == (ping ? (i == 2 * delay ? .25f * wet : 0) : -.5f * wet));
                    wet *= .5f;
                } else assert(l[i] == 0 && r[i] == 0);
            }
        }
    }

    // Build up the highest feedback setting, then cut the send.
    echo->reset(rate);
    float high[] = {10, 90, 100, 0};
    Samples dc(3 * rate), wet(dc.size()), other(dc.size());
    std::fill_n(dc.data(), rate, .125f);
    echo->process(dc.data(), dc.data(), wet.data(), other.data(), int(dc.size()), high);
    assert(std::abs(wet[rate] - 1.25f) < .001f);
    assert(std::abs(wet.back()) < 1e-7f);

    // Switching between taps on a constant tone must not splice waveforms.
    float p[] = {50, 0, 100, 0};
    echo->reset(rate);
    Samples tone(rate), l(rate), r(rate);
    for (int i = 0; i < rate; ++i) tone[i] = std::sin(100 * 6.2831853 * i / rate);
    echo->process(tone.data(), tone.data(), l.data(), r.data(), rate / 2, p);
    p[0] = 105;
    int mid = rate / 2;
    echo->process(&tone[mid], &tone[mid], &l[mid], &r[mid], mid, p);
    for (int i = mid; i < rate; ++i) {
        assert(std::abs(l[i] - l[i-1]) < .03f);
        if (i > mid + rate / 20) assert(l[i] == tone[i - std::lround(rate * .105)]);
    }
}

double energy(const Samples& x, int begin, int end) {
    double sum = 0;
    for (int i = begin; i < end; ++i) sum += double(x[i]) * x[i];
    return sum;
}

void spaceTest(int rate) {
    auto space = std::make_unique<Space>();
    assert(space->latency() == 0);
    double bright = 0;
    for (int size : {0, 100}) {
        space->reset(rate);
        float p[] = {float(size), 100};
        Samples l(rate * 6), r(l.size());
        l[0] = r[0] = 1;
        render(*space, l, r, p);
        int first = int(std::lround(rate * (size ? .031 : .003)));
        assert(energy(l, 0, first) == 0 && energy(r, 0, first) == 0);
        assert(l[first] != 0 && r[first] != 0);
        double early = energy(l, 0, rate / 4);
        double tail = energy(l, rate, 2 * rate);
        // A fixed-Hz bandwidth captures less impulse energy at higher rates.
        assert(early * rate > 480 && early < 4);
        assert(energy(r, 0, rate / 4) * rate > 480);
        double slope = 0;
        for (int i = 1; i < rate / 4; ++i) {
            double diff = l[i] - l[i-1];
            slope += diff * diff;
        }
        if (size == 0) bright = slope / early;
        else assert(slope / early < bright * .5);
        if (size == 0) assert(tail < early * 1e-9);
        else assert(tail > early * 1e-4 && tail < early);
        assert(energy(l, 5 * rate, 6 * rate) < early * 1e-5);
        for (size_t i = 0; i < l.size(); ++i) r[i] -= l[i];
        assert(energy(r, 0, rate) > .1 * early);
    }
}

template<class Effect>
void sweep() {
    auto effect = std::make_unique<Effect>();
    effect->reset(96000);
    float l[113], r[113], p[std::size(Effect::params)];
    for (int block = 0; block < 7000; ++block) {
        for (size_t k = 0; k < std::size(p); ++k) {
            const auto& param = Effect::params[k];
            p[k] = (block >> k) & 1 ? param.hi : param.lo;
        }
        std::fill_n(l, 113, .5f);
        std::fill_n(r, 113, -.125f);
        effect->process(l, r, l, r, 113, p);
        for (int i = 0; i < 113; ++i) {
            assert(std::abs(l[i]) < 6 && std::abs(r[i]) < 6);
            if (!block) assert(l[i] == .5f && r[i] == -.125f);
        }
    }
}

int main() {
    for (int rate : {44100, 48000, 96000, 192000}) {
        echoTest(rate);
        spaceTest(rate);
    }
    sweep<Echo>();
    sweep<Space>();
}
