#include "model.hpp"
#include "vst2.hpp"
#include <new>

#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#endif

namespace {
using namespace rackfx;
struct Plugin : Audio {
    vst::Effect fx{};
    vst::Dispatch host{};
#ifdef _WIN32
    vst::Rect bounds{0, 0, int16_t(28 + count * 39), 468};
    HWND panel = nullptr;
    HWND sliders[count]{}, labels[count]{};
    float shown[count]{};

    void sync() {
        for (int i = 0; i < count; ++i) {
            float v = get(i);
            if (v == shown[i]) continue;
            char number[24], text[40];
            format(i, v, number, sizeof(number));
            std::snprintf(text, sizeof(text), "%s %s", number, specs[i].unit);
            SetWindowTextA(labels[i], text);
            SendMessageW(sliders[i], TBM_SETPOS, TRUE, std::lround(v * 10000));
            shown[i] = v;
        }
    }

    static LRESULT CALLBACK events(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
        auto* self = reinterpret_cast<Plugin*>(ref);
        if (msg == WM_NCDESTROY) {
            self->panel = nullptr;
            RemoveWindowSubclass(w, events, id);
        }
        if (msg == WM_HSCROLL && lp) {
            for (int i = 0; i < count; ++i) {
                if (reinterpret_cast<HWND>(lp) != self->sliders[i]) continue;
                float v = SendMessageW(self->sliders[i], TBM_GETPOS, 0, 0) / 10000.f;
                self->set(i, v);
                self->sync();
                self->host(&self->fx, 0, i, 0, nullptr, self->get(i)); // audioMasterAutomate
                return 0;
            }
        }
        return DefSubclassProc(w, msg, wp, lp);
    }

    bool open(HWND parent) {
        if (!parent || panel) return false;
        INITCOMMONCONTROLSEX cc{sizeof(cc), ICC_BAR_CLASSES};
        if (!InitCommonControlsEx(&cc)) return false;
        panel = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_VISIBLE, 0, 0, bounds.right,
                                bounds.bottom, parent, nullptr, nullptr, nullptr);
        if (!panel || !SetWindowSubclass(panel, events, 1, reinterpret_cast<DWORD_PTR>(this))) {
            close();
            return false;
        }
        for (int i = 0; i < count; ++i) {
            int y = 14 + 39 * i;
            auto label = [&](int x, int width, const char* text) {
                HWND w = CreateWindowExA(0, "STATIC", text, WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                                         x, y, width, 28, panel, nullptr, nullptr, nullptr);
                if (w) SendMessageW(w, WM_SETFONT, WPARAM(GetStockObject(DEFAULT_GUI_FONT)), FALSE);
                return w;
            };
            HWND title = label(14, 74, specs[i].name);
            sliders[i] = CreateWindowExW(0, TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE |
                WS_TABSTOP | TBS_NOTICKS, 88, y+3, 259, 26, panel, nullptr, nullptr, nullptr);
            labels[i] = label(358, 106, "");
            if (!title || !sliders[i] || !labels[i]) { close(); return false; }
            SendMessageW(sliders[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 10000));
            shown[i] = -1;
        }
        sync();
        return true;
    }
    void close() {
        if (panel) DestroyWindow(panel);
        panel = nullptr;
    }
    ~Plugin() { close(); }
#endif
};

Plugin& instance(vst::Effect* fx) { return *static_cast<Plugin*>(fx->object); }

intptr_t dispatch(vst::Effect* fx, int32_t op, int32_t i, intptr_t value, void* data, float opt) {
    auto& self = instance(fx);
    char* text = static_cast<char*>(data);
    switch (op) {
        case vst::open: return 1;
        case vst::close: delete &self; return 1;
        case vst::sampleRate:
            if (!Audio::supports(opt)) return 0;
            self.prepare(opt);
            fx->latency = self.engine.latency();
            return 1;
        case vst::power:
            if (value) self.prepare(self.rate);
            return 1;
        case vst::blockSize:
        case vst::start: return 1;
        case vst::stop:
            if constexpr (std::is_same_v<Engine, RNNoise>) self.prepare(self.rate);
            return 1;
        case vst::paramName:
        case vst::paramUnit:
        case vst::paramDisplay:
            if (!text || i < 0 || i >= count) return 0;
            if (op == vst::paramDisplay) format(i, self.get(i), text, 8);
            else std::snprintf(text, 8, "%s", op == vst::paramName ? specs[i].name : specs[i].unit);
            return 1;
        case 26: return i >= 0 && i < count; // can be automated
        case 35: return 1; // audio effect
        case 52: return self.tail(); // tail in samples
        case vst::vendor:
        case vst::effectName:
        case vst::product:
            if (!text) return 0;
            std::strcpy(text, op == vst::vendor ? "MicRack" : rackfx::product);
            return 1;
        case vst::pluginVersion: return 100;
        case vst::vstVersion: return 2400;
#ifdef _WIN32
        case vst::editorRect:
            if (!data) return 0;
            *static_cast<vst::Rect**>(data) = &self.bounds;
            return 1;
        case vst::editorOpen: return self.open(static_cast<HWND>(data));
        case vst::editorClose: self.close(); return 1;
        case vst::editorIdle: if (self.panel) self.sync(); return 1;
#endif
        default: return 0;
    }
}
} // namespace

#ifdef _WIN32
#define MR_EXPORT __declspec(dllexport)
#else
#define MR_EXPORT __attribute__((visibility("default")))
#endif
extern "C" MR_EXPORT vst::Effect* VSTPluginMain(vst::Dispatch host) {
    if (!host || !host(nullptr, vst::version, 0, 0, nullptr, 0)) return nullptr;
    auto* self = new (std::nothrow) Plugin;
    if (!self) return nullptr;
    self->host = host;
    auto& fx = self->fx;
    fx.magic = vst::magic;
    fx.dispatch = dispatch;
    fx.get = [](vst::Effect* f, int i) { return instance(f).get(i); };
    fx.set = [](vst::Effect* f, int i, float v) { instance(f).set(i, v); };
    fx.programs = 1;
    fx.parameters = rackfx::count;
    fx.inputs = fx.outputs = 2;
    fx.flags = vst::canReplace;
#ifdef _WIN32
    fx.flags |= vst::hasEditor;
#endif
    fx.latency = self->engine.latency();
    fx.object = self;
    fx.id = rackfx::uid;
    fx.version = 100;
    fx.replace = [](vst::Effect* f, float** in, float** out, int n) {
        instance(f).render(in, out, 2, 0, n);
    };
    return &fx;
}
