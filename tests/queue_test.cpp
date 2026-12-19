#undef NDEBUG
#include "queue.hpp"
#include <cassert>
#include <cstdio>

using namespace mic;
int main() {
    AudioQueue q(480);
    float out[960];
    for (int i = 0; i < 480; ++i) q.push({0.25f, 0.75f});
    q.read(out, 1, 480);
    assert(out[0] == 0 && out[479] == 0 && q.size() == 480);
    for (int i = 0; i < 480; ++i) q.push({0.3f, -0.6f});
    q.read(out, 1, 480);
    assert(out[0] == 0.5f && out[479] == 0.5f);
    q.read(out, 2, 480);
    assert(out[0] == 0.3f && out[1] == -0.6f);
    q.read(out, 2, 480);
    assert(out[0] == 0 && out[959] == 0 && q.gaps == 1);
    for (int i = 0; i < rate; ++i) q.push({0.2f, 0.2f});
    assert(q.size() < rate && q.gaps > 1);
    q.read(out, 1, 480);
    assert(out[0] == 0.2f && out[479] == 0.2f);

    for (int sign : {-1, 1}) {
        AudioQueue stream(480);
        for (int i = 0; i < 480; ++i) stream.push({0.5f, -0.5f});
        for (int tick = 0; tick < 12000; ++tick) {
            int packet = 480 + (tick % 10 == 9 ? sign : 0);
            for (int i = 0; i < packet; ++i) stream.push({0.5f, -0.5f});
            stream.read(out, 2, 480);
            assert(out[0] == 0.5f && out[959] == -0.5f);
        }
        assert(stream.size() >= 300 && stream.size() <= 660 && stream.gaps == 0);
        std::printf("input drift %+d frame/100ms: %u queued, %u gaps\n",
                    sign, stream.size(), stream.gaps);
    }
}
