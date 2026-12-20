#undef NDEBUG
#include "rnnoise.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

// Use the C API independently to catch wrong PCM scaling, channel mixing,
// missing frame compensation and off-by-one errors across host callbacks.
using Buffer = std::vector<float>;
static void reference() {
    constexpr int frames = 480 * 48;
    Buffer left(frames), right(frames), expected(frames);
    for (int i = 0; i < frames; ++i)
        left[i] = .08f*std::sin(.043*i+.000001*i*i) + .014f*std::sin(.085*i);
    auto* state = rnnoise_create(nullptr);
    assert(state && rnnoise_get_frame_size() == 480);
    float pcm[480], out[480];
    for (int i = 0; i+480 < frames; i+=480) {
        for (int j = 0; j < 480; ++j) pcm[j] = left[i+j] * 32767.f;
        rnnoise_process_frame(state, out, pcm);
        for (int j = 0; j < 480; ++j) expected[i+480+j] = out[j] / 32767.f;
    }
    rnnoise_destroy(state);
    rackfx::RNNoise fx;
    fx.reset(48000);
    const float p[] = {0, 300, 100};
    for (int i = 0; i < frames;) {
        int n = std::min(frames-i, i % 541 + 1);
        fx.process(&left[i], &right[i], &left[i], &right[i], n, p);
        i += n;
    }
    assert(*std::max_element(expected.begin(),expected.end()) > .001f);
    for (int i = 0; i < frames; ++i) {
        assert(std::abs(left[i]-expected[i]) < 1e-6f);
        assert(std::abs(right[i]) < 1e-6f);
    }
}
static void resetAndGate(int hz) {
    rackfx::RNNoise fx;
    fx.reset(hz);
    int delay = (hz*30 + 999)/1000;
    assert(fx.latency() == delay);
    Buffer l(hz/3), r(hz/3);
    for (size_t i=0;i<l.size();i++) l[i]=.03f*std::sin(1280.0*i/hz);
    const float off[] = {0, 0, 0};
    Buffer dry = l;
    fx.process(l.data(), r.data(), l.data(), r.data(), int(l.size()), off);
    for (int i=0;i<int(l.size());++i) assert(l[i]==(i<delay ? 0 : dry[i-delay]));
    fx.reset(hz);
    const float detect[] = {1, 0, 100};
    fx.process(l.data(), r.data(), l.data(), r.data(), int(l.size()), detect);
    for (float a:l) assert(std::abs(a)<1e-6f);
    fx.reset(hz);
    const float wet[] = {0, 0, 100};
    fx.process(l.data(), r.data(), l.data(), r.data(), int(l.size()), wet);
    for (float a:l) assert(std::abs(a)<1e-6f);
    std::fill(l.begin(),l.end(),0.f);
    l[0] = INFINITY;
    l[10] = NAN;
    l[11] = 1e32f;
    fx.process(l.data(), r.data(), l.data(), r.data(), int(l.size()), wet);
    for (float a:l) assert(std::isfinite(a));
}
static double highRatePower(double tone) {
    rackfx::RNNoise fx;
    fx.reset(96000);
    Buffer l(48000), r(l.size());
    const float p[] = {0,300,100};
    for (size_t i=0;i<l.size();++i) l[i]=.2f*std::sin(6.283185307179586*tone*i/96000.);
    fx.process(l.data(),r.data(),l.data(),r.data(),int(l.size()),p);
    double power=0;
    for (size_t i=l.size()/2;i<l.size();++i) power+=l[i]*l[i];
    return power;
}
int main() {
    double audible = highRatePower(1600);
    assert(audible > .1 && highRatePower(46400) < audible * .001);
    reference();
    for (int rate : {8000,11025,16000,22050,44100,48000,88200,96000,192000}) resetAndGate(rate);
    std::puts("PASS: RNNoise reference PCM, framing, stereo, VAD, aligned mix, state reset and rate conversion");
}
