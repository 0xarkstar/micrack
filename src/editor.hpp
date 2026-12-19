#pragma once

#include "rack.hpp"
#include "resource.h"
#include <commctrl.h>
#include <string>

namespace mic {
class Editor : private vst3::Borrowed<vst3::Frame> {
    HWND window = nullptr;
    Plugin* plugin = nullptr;
    bool native = false;
    vst3::View* view = nullptr;
    bool attached = false;

    vst3::Result resizeView(vst3::View* sender, vst3::Rect* rect) override {
        if (!window || !view || sender != view || !rect) return vst3::no;
        vst3::Rect previous{};
        bool same = view->getSize(&previous) == vst3::ok &&
            int64_t(previous.right) - previous.left == int64_t(rect->right) - rect->left &&
            int64_t(previous.bottom) - previous.top == int64_t(rect->bottom) - rect->top;
        if (!resize(int64_t(rect->right) - rect->left, int64_t(rect->bottom) - rect->top))
            return vst3::no;
        return same ? vst3::ok : view->onSize(rect);
    }

    void releaseView() {
        if (!view) return;
        if (attached) view->removed();
        view->setFrame(nullptr);
        view->release();
        view = nullptr;
        attached = false;
    }

    static INT_PTR CALLBACK dialog(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(hwnd, DWLP_USER));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<Editor*>(l);
            SetWindowLongPtrW(hwnd, DWLP_USER, l);
            self->window = hwnd;
            self->init();
            return TRUE;
        }
        if (!self || !self->plugin) return FALSE;
        switch (msg) {
        case Plugin::resizeMessage:
            self->resize(static_cast<int>(w), static_cast<int>(l));
            return TRUE;
        case WM_TIMER:
            self->plugin->call(vst::editorIdle);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(w) == IDCANCEL) {
                self->close();
                return TRUE;
            }
            if (LOWORD(w) == PARAMETER && HIWORD(w) == CBN_SELCHANGE) {
                self->parameter(false);
                return TRUE;
            }
            return FALSE;
        case WM_HSCROLL:
            if (!self->native && reinterpret_cast<HWND>(l) == GetDlgItem(hwnd, PARAM_SLIDER)) {
                self->parameter(true);
                return TRUE;
            }
            return FALSE;
        case WM_CLOSE:
            self->close();
            return TRUE;
        case WM_DESTROY:
            if (self->view) {
                self->releaseView();
            } else if (self->native) {
                KillTimer(hwnd, 1);
                self->plugin->editor = nullptr;
                self->plugin->call(vst::editorClose);
            }
            self->plugin = nullptr;
            self->window = nullptr;
            return TRUE;
        }
        return FALSE;
    }

    bool resize(int64_t width, int64_t height) {
        if (width <= 0 || width > INT_MAX || height <= 0 || height > INT_MAX) return false;
        RECT r{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        if (!AdjustWindowRectEx(&r, GetWindowLongW(window, GWL_STYLE), FALSE,
                                GetWindowLongW(window, GWL_EXSTYLE))) return false;
        width = int64_t(r.right) - r.left;
        height = int64_t(r.bottom) - r.top;
        if (width <= 0 || width > INT_MAX || height <= 0 || height > INT_MAX) return false;
        return SetWindowPos(window, nullptr, 0, 0, static_cast<int>(width), static_cast<int>(height),
                            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    std::wstring text(int op, int index) const {
        if (auto* fx = plugin->vst3Effect()) {
            auto label = op == vst::paramDisplay ? fx->display(index) : fx->label(index, op == vst::paramUnit);
            return std::wstring(label.begin(), label.end());
        }
        char raw[128]{};
        plugin->call(op, index, 0, raw);
        raw[sizeof(raw) - 1] = 0;
        wchar_t label[128]{};
        MultiByteToWideChar(CP_ACP, 0, raw, -1, label, 128);
        return label;
    }

    void parameter(bool write) {
        int index = static_cast<int>(SendDlgItemMessageW(window, PARAMETER, CB_GETCURSEL, 0, 0));
        if (index < 0) return;
        HWND slider = GetDlgItem(window, PARAM_SLIDER);
        if (write) plugin->set(index, SendMessageW(slider, TBM_GETPOS, 0, 0) / 1000.f);
        float value = std::clamp(finite(plugin->get(index)), 0.f, 1.f);
        SendMessageW(slider, TBM_SETPOS, TRUE, std::lround(value * 1000));
        auto display = text(vst::paramDisplay, index);
        if (display.empty()) display = std::to_wstring(std::lround(value * 100)) + L"%";
        else display += L" " + text(vst::paramUnit, index);
        SetDlgItemTextW(window, PARAM_VALUE, display.c_str());
    }

    void init() {
        if (view) {
            view->setFrame(this);
            attached = view->attached(window, "HWND") == vst3::ok;
            vst3::Rect rect{};
            if (attached && view->getSize(&rect) == vst3::ok)
                resize(int64_t(rect.right) - rect.left, int64_t(rect.bottom) - rect.top);
            return;
        }
        if (native) {
            plugin->editor = window;
            plugin->call(vst::editorOpen, 0, 0, window);
            vst::Rect* rect = nullptr;
            plugin->call(vst::editorRect, 0, 0, &rect);
            if (rect) resize(rect->right - rect->left, rect->bottom - rect->top);
            SetTimer(window, 1, 33, nullptr);
            return;
        }
        for (int i = 0; i < plugin->count(); ++i) {
            auto name = std::to_wstring(i + 1) + L". " + text(vst::paramName, i);
            SendDlgItemMessageW(window, PARAMETER, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        }
        SendDlgItemMessageW(window, PARAMETER, CB_SETCURSEL, 0, 0);
        SendDlgItemMessageW(window, PARAM_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
        parameter(false);
    }

public:
    HWND handle() const { return window; }
    void close() {
        if (window) DestroyWindow(window);
    }

    void open(HWND owner, Plugin& fx, const std::wstring& name) {
        if (&fx == plugin && window) {
            SetForegroundWindow(window);
            return;
        }
        close();
        auto* modern = fx.vst3Effect();
        view = modern ? modern->createView() : nullptr;
        native = modern ? view != nullptr : fx.hasEditor();
        if (!native && fx.count() <= 0) {
            MessageBoxW(owner, L"이 효과에는 조절할 설정이 없습니다.", L"MicRack", MB_OK);
            return;
        }
        auto create = [&] {
            plugin = &fx;
            int id = native ? PLUGIN_WINDOW : PARAM_WINDOW;
            return CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner,
                                      dialog, reinterpret_cast<LPARAM>(this)) != nullptr;
        };
        bool opened = create();
        if (view && !attached) {
            close();
            releaseView();
            native = false;
            opened = fx.count() > 0 && create();
        }
        if (!opened) {
            plugin = nullptr;
            MessageBoxW(owner, L"설정 창을 열지 못했습니다.", L"MicRack", MB_ICONERROR);
            return;
        }
        SetWindowTextW(window, name.c_str());
        ShowWindow(window, SW_SHOW);
    }
};
} // namespace mic
