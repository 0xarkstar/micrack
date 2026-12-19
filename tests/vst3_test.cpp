#undef NDEBUG
#include "rack.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>

namespace fs = std::filesystem;
using namespace mic;

struct Output {
    int count = 0;
    float left, right;
    void push(Stereo sample) {
        assert(sample.left == left && sample.right == right);
        ++count;
    }
};

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    assert(argc == 4);
    using Error = Plugin::Error;
    fs::path file = argv[1];
    // Exercise Windows bundle resolution with an actual dynamically loaded
    // module even when running the test on the development Mac.
    auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    auto bundle = file.parent_path() / ("MicRack-" + std::to_string(id) + ".VST3");
    assert(fs::create_directory(bundle));
    auto inside = bundle / "Contents" / "x86_64-win";
    assert(fs::create_directories(inside));
    assert(Plugin().load(bundle.c_str()) == Error::load);
    auto binary = inside / bundle.filename();
    assert(fs::copy_file(argv[2], binary));
    assert(Plugin().load(bundle.c_str()) == Error::entry);
    assert(fs::remove(binary));
    assert(fs::copy_file(file, binary));

    Rack rack;
    auto add = [&](const fs::path& path) -> Plugin& {
        auto plugin = std::make_unique<Plugin>();
        assert(plugin->load(path.c_str()) == Error::ok);
        rack.plugins.push_back(std::move(plugin));
        return *rack.plugins.back();
    };
    auto& first = add(file);
    assert(!first.hasEditor() && first.count() == 1 && first.get(0) == 0.25f);
    assert(first.vst3Effect()->label(0, false) == u"마이크 음량");
    assert(first.vst3Effect()->label(0, true) == u"%");
    assert(first.vst3Effect()->display(0) == u"50.0");

    constexpr int n = block * 2 + 17;
    float input[2 * n];
    for (int i = 0; i < n; ++i) {
        input[2*i] = 0.5f;
        input[2*i+1] = -0.25f;
    }
    auto check = [&](int frames, float left, float right) {
        Output out{0, left, right};
        rack.process(input, 2, frames, out);
        assert(out.count == frames);
    };
    rack.activate(true);
    check(n, 0.25f, -0.125f);
    // The native editor sends parameter IDs through IComponentHandler.
    auto* handler = vst3::query<vst3::Handler>(first.vst3Effect());
    assert(handler && handler->performEdit(0x100, 0.5) == vst3::ok);
    handler->release();
    check(n, 0.5f, -0.25f);
    first.set(0, 0);
    first.set(0, 0.75f);
    first.set(0, std::numeric_limits<float>::quiet_NaN());
    assert(first.get(0) == 0.75f);
    check(n, 0.75f, -0.375f);
    first.bypass = true;
    first.set(0, 1);
    check(n, 0.5f, -0.25f);
    first.bypass = false;
    check(n, 1, -0.5f);
    rack.activate(false);
    auto& second = add(bundle);
    second.set(0, 0.125f);
    rack.activate(true);
    check(n, 0.25f, -0.125f);
    assert(!rack.failed());
    rack.activate(false);
    rack.plugins.clear();
    assert(fs::remove(binary));
    assert(fs::remove(inside));
    assert(fs::remove(inside.parent_path()));
    assert(fs::remove(bundle));

    auto& fault = add(argv[3]);
    assert(!fault.hasEditor() && fault.count() == 0);
    rack.activate(true);
    check(5, 0.125f, 0.125f);
    check(5, 0, 0);
    assert(rack.failed());
    fault.bypass = true;
    check(5, 0.5f, -0.25f);
    assert(!rack.failed());
    fault.bypass = false;
    rack.activate(false);
    rack.activate(true);
    check(5, 0.125f, 0.125f);
    assert(!rack.failed());
    rack.plugins.clear(); // Verify stop, terminate and ExitDll on destruction.
    std::puts("PASS: VST3 file/bundle, gain, split controller, edits, chain, mono, sidechain, failure and restart");
}
