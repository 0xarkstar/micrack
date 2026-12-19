#undef NDEBUG
#include "dynamics.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

int main() {
    for (int sr : {44100, 48000, 96000}) {
        rackfx::Limit limit;
        rackfx::Gate gate;
        limit.reset(sr);
        gate.reset(sr);
        assert(limit.latency() == 0 && gate.latency() == 0);
        int n = sr;
        std::vector<float> a(n, .1f), b(n, -.05f), out(n), right(n);
        float lp[] = {-12, -1, 50};
        float peak = std::pow(10.f, -.05f);
        a[n/4] = 2;
        b[n/4] = -1;
        limit.process(a.data(), b.data(), out.data(), right.data(), n, lp);
        assert(std::abs(out[0] - .1f * std::pow(10.f, .55f)) < .0001f);
        assert(std::abs(out[n/4] - peak) < .00001f);
        assert(out[n/4+1] < .06f && out.back() > .35f);
        for (int i=0; i<n; i++) {
            assert(std::abs(out[i]) <= peak + 1e-6 && std::abs(right[i]+out[i]*.5f)<1e-6);
        }
        limit.reset(sr);
        limit.process(a.data(),b.data(),a.data(),b.data(),n,lp);
        assert(a==out && b==right);
        float gp[] = {-40, 3, 2, 70, 35, 60};
        std::fill(a.begin(), a.end(), .001f);
        std::fill(b.begin(), b.end(), .0005f);
        std::fill(a.begin()+n/4, a.begin()+n/2, .25f);
        for (int i=0; i<n; i+=117) {
            gate.process(a.data()+i,b.data()+i,out.data()+i,right.data()+i,std::min(117,n-i),gp);
        }
        assert(out[n/5]<.00002f && out[n/3]>.249f && right[n/3]>.00049f);
        assert(out[n/2+sr/20]>.00099f && out.back()<.00002f);
        gate.reset(sr);
        gate.process(a.data(),b.data(),a.data(),b.data(),n,gp);
        assert(a==out && b==right);
    }
    std::puts("PASS: stereo ceiling, limiter recovery, expander slope, hold and in-place reset");
}
