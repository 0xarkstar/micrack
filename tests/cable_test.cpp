#undef NDEBUG
#include "../driver/cable.hpp"
#include <cassert>
#include <cstdio>

using namespace cable;

int main() {
    assert(bufferFrames(1921, 0) == 481 && bufferFrames(1921, 1) == 481);
    assert(bufferFrames(1921, 2) == 482 && !bufferFrames(1920, 3));
    assert(!bufferFrames(0, 2) && !bufferFrames(~0u, 0));
    assert(nextNotification(240, 480) == 50000);
    assert(nextNotification(480, 480) == 100000);
    assert(nextNotification(959, 480) == 209);
    assert(Link::clock(10000000) == 48000);
    assert(Link::clock(208) == 0 && Link::clock(209) == 1);
    Frame source[7] = {1,2,3,4,5,6,7};
    Frame sink[5] = {9,9,9,9,9};
    Link line;
    line.capture = {sink, 5, 0, true};
    line.render = {source, 7, 0, false};
    line.advance(625);
    assert(line.capture.cursor == 3 && !sink[0] && !sink[1] && !sink[2]);
    assert(sink[3] == 9 && line.render.cursor == 0);
    line.render.running = true;
    line.advance(1250);
    assert(sink[3] == 1 && sink[4] == 2 && sink[0] == 3);
    line.advance(1250);
    assert(line.capture.cursor == 1 && line.render.cursor == 3);
    line.advance(1875);
    line.advance(2500);
    assert(sink[1] == 2 && sink[2] == 5 && sink[3] == 6 && sink[4] == 7 && sink[0] == 1);
    line.capture.running = false;
    line.advance(3125);
    assert(line.capture.cursor == 2 && line.render.cursor == 5);
    line.capture.running = true;
    line.advance(1000000000000ULL);
    for (auto sample : sink) assert(sample == 0);
    assert(line.capture.cursor == (4800000000ULL - 3) % 5);

    // A single-notification callback that runs one frame late still
    // carries the last 479 valid frames of the 480-frame render buffer.
    Frame source10[480]{}, mic10[480]{};
    for (unsigned i = 0; i < 480; ++i) source10[i] = i + 1;
    Link late;
    late.render = {source10, 480, 0, true};
    late.capture = {mic10, 480, 0, true};
    late.advance(100209);
    assert(late.capture.cursor == 1 && late.render.cursor == 1);
    assert(mic10[0] == 0);
    for (unsigned i = 1; i < 480; ++i) assert(mic10[i] == i + 1);

    // Independent 10 ms and 7 ms callbacks, interleaved at irregular times.
    Frame play[960]{}, mic[672]{};
    Link audio;
    audio.render = {play, 960, 0, true};
    audio.capture = {mic, 672, 0, true};
    unsigned consumed = 0;
    for (unsigned i = 1; i <= 30000; ++i) {
        if (i % 7 && i % 10) continue;
        auto t = i * 10000ULL + (i % 7) * 137;
        auto end = static_cast<unsigned>(Link::clock(t));
        for (unsigned j = consumed; j < end; ++j) play[j % 960] = j + 1;
        audio.advance(t);
        if (i % 7 == 0) audio.advance(t);
        for (unsigned j = consumed; j < end; ++j) assert(mic[j % 672] == j + 1);
        consumed = end;
    }
    std::printf("PASS: %u exact PCM frames, wrapping, pause, silence and clock recovery\n", consumed);
}
