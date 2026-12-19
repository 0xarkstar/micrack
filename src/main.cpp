#include "wasapi.hpp"
#include "editor.hpp"
#include "voice_chain.hpp"
#include <commdlg.h>
#include <cwchar>
#include <shobjidl.h>
#include <shellapi.h>

namespace {
using namespace mic;

class App {
    HWND window = nullptr;
    Rack rack;
    Stream stream{rack};
    Editor editor;
    std::vector<Device> inputs, headphones;
    ComPtr<IMMDeviceEnumerator> deviceSource;
    ComPtr<DeviceEvents> changes;
    HANDLE setupProcess = nullptr;

    LRESULT send(int control, UINT msg, WPARAM w = 0, LPARAM l = 0) const {
        return SendDlgItemMessageW(window, control, msg, w, l);
    }
    void label(int control, const wchar_t* text) const {
        SetDlgItemTextW(window, control, text);
    }
    void enable(int control, bool value) const {
        EnableWindow(GetDlgItem(window, control), value);
    }
    void error(const wchar_t* text, HRESULT hr = S_OK) const {
        wchar_t code[32]{};
        if (FAILED(hr)) std::swprintf(code, 32, L"\n0x%08lX", static_cast<unsigned long>(hr));
        MessageBoxW(window, (std::wstring(text) + code).c_str(), L"MicRack", MB_ICONERROR);
    }

    int selection() const { return static_cast<int>(send(EFFECTS, LB_GETCURSEL)); }
    int chosen(int id) const { return static_cast<int>(send(id, CB_GETCURSEL)); }

    bool apply() const {
        return IsDlgButtonChecked(window, APPLY_APO) == BST_CHECKED;
    }

    const Device* selectedDevice(int control) const {
        const auto& items = control == INPUT_DEVICE ? inputs : headphones;
        int i = chosen(control) - (control == INPUT_DEVICE ? 0 : 1);
        return i >= 0 && i < static_cast<int>(items.size()) ? &items[i] : nullptr;
    }

    void monitorStatus() {
        const wchar_t* info = L"꺼짐";
        if (selectedDevice(HEADPHONES) && stream.active() && FAILED(stream.monitorResult.load()))
            info = L"연결 오류";
        else if (stream.monitorMode != MonitorMode::off && selectedDevice(HEADPHONES)) {
            if (!stream.active()) info = L"준비됨";
            else if (stream.monitorGain == 0) info = L"음소거";
            else if (stream.monitorResult == S_FALSE) info = L"연결 중";
            else info = L"듣는 중";
        }
        label(MONITOR_STATE, info);
        double fx = rack.latencySamples() * 1000.0 / rate;
        unsigned us = stream.monitorDelayUs.load();
        wchar_t delay[120]{};
        if (us && stream.ready && stream.monitorResult == S_OK && stream.monitorGain > 0 &&
            stream.monitorMode != MonitorMode::off && (stream.monitorMode == MonitorMode::dry || !rack.failed())) {
            double listen = us / 1000.0 + (stream.monitorMode == MonitorMode::wet ? fx : 0.0);
            std::swprintf(delay, 120, L"효과 지연 %.1f ms  ·  예상 듣기 지연 %.1f ms", fx, listen);
        } else {
            std::swprintf(delay, 120, L"효과 지연 %.1f ms  ·  예상 듣기 지연 —", fx);
        }
        label(LATENCY_INFO, delay);
    }

    void controls() {
        bool live = stream.active();
        const auto* in = selectedDevice(INPUT_DEVICE);
        const auto* hp = selectedDevice(HEADPHONES);
        bool applying = in && in->owned && apply();
        bool post = applying && !in->raw;
        if (post && stream.monitorMode == MonitorMode::dry) {
            send(LISTEN_MODE, CB_SETCURSEL, 2);
            stream.monitorMode = MonitorMode::wet;
        }
        bool unsupported = post && micapo::plan(rack).route == micapo::Route::stream;
        bool canStart = in && !setupProcess && !unsupported &&
            (applying || (hp && stream.monitorMode != MonitorMode::off));
        for (int id : {INPUT_DEVICE, HEADPHONES, REFRESH_DEVICES, ADD_EFFECT,
                       ADD_BUNDLE, LOAD_VOICE, LOAD_GAME, LOAD_CAFE})
            enable(id, !live && !setupProcess);
        enable(APPLY_APO, !live && !setupProcess && in && in->owned);
        enable(SETUP_APO, !live && !setupProcess && in && in->guid != GUID_NULL);
        label(SETUP_APO, in && in->registered ? L"등록 해제" : L"마이크 등록");
        enable(LISTEN_MODE, hp != nullptr);
        enable(LISTEN_GAIN, hp != nullptr);
        monitorStatus();
        if (setupProcess)
            label(ROUTE_HINT, L"마이크 설정 중입니다. 관리자 확인 창을 확인하세요.");
        else if (!in)
            label(ROUTE_HINT, L"연결된 마이크를 선택하세요.");
        else if (in->guid == GUID_NULL)
            label(ROUTE_HINT, L"마이크 ID를 확인할 수 없어 미리 듣기만 가능합니다.");
        else if (in->registered && !in->owned)
            label(ROUTE_HINT, L"다른 계정에 등록된 마이크입니다. 관리자에게 문의하세요.");
        else if (!in->registered)
            label(ROUTE_HINT, L"음성 채팅에 적용하려면 이 마이크를 한 번 등록하세요. 관리자 권한 필요");
        else if (!applying)
            label(ROUTE_HINT, L"미리 듣기만 합니다. 음성 채팅에는 효과가 적용되지 않습니다.");
        else if (post)
            label(ROUTE_HINT, L"RAW 미지원  ·  내장 프리셋과 효과음 듣기만 지원합니다.");
        else label(ROUTE_HINT, L"디스코드나 게임에서 위와 같은 마이크를 입력으로 선택하세요.");
        int index = selection(), count = static_cast<int>(rack.plugins.size());
        bool selected = index >= 0 && index < count;
        enable(EDIT_EFFECT, selected);
        enable(BYPASS_EFFECT, selected);
        enable(REMOVE_EFFECT, selected && !live);
        enable(MOVE_UP, selected && !live && index > 0);
        enable(MOVE_DOWN, selected && !live && index + 1 < count);
        label(BYPASS_EFFECT, selected && rack.plugins[index]->bypass ? L"효과 켜기" : L"효과 끄기");
        enable(RUN_AUDIO, live || canStart);
        label(RUN_AUDIO, live ? L"중지" : L"시작");
        if (!live) {
            if (setupProcess) label(STATUS_LINE, L"마이크 등록 상태를 확인하는 중입니다.");
            else if (!in) label(STATUS_LINE, L"입력 마이크를 선택하세요.");
            else if (unsupported) label(STATUS_LINE, L"외부 VST에는 RAW 입력이 필요합니다. 미리 듣기는 가능합니다.");
            else if (!canStart) label(STATUS_LINE, L"마이크에 적용하거나 헤드폰에서 듣기를 켜세요.");
            else if (applying) label(STATUS_LINE, L"시작을 누르고 디스코드나 게임에서 같은 마이크를 여세요.");
            else label(STATUS_LINE, L"미리 듣기 준비 완료  ·  처음에는 듣기 음량을 낮추세요.");
        }
    }

    void chooseMic() {
        auto* in = selectedDevice(INPUT_DEVICE);
        CheckDlgButton(window, APPLY_APO, in && in->owned ? BST_CHECKED : BST_UNCHECKED);
    }

    void setup() {
        const auto* in = selectedDevice(INPUT_DEVICE);
        if (setupProcess || stream.active() || !in) return;
        wchar_t path[32768]{}, guid[39]{}, sid[192]{};
        DWORD len = GetModuleFileNameW(nullptr, path, 32768);
        if (!len || len >= 32768 || !micapo::guidText(in->guid, guid) || !micapo::currentUser(sid)) {
            error(L"설치 도구 경로 또는 마이크와 사용자 ID를 확인하지 못했습니다.");
            return;
        }
        auto exe = vst3::Path(path).parent_path() / L"MicRackSetup.exe";
        std::wstring args = in->registered ? std::wstring(L"/remove ") + guid :
                            std::wstring(L"/install ") + guid + L" " + sid;
        SHELLEXECUTEINFOW launch{ };
        launch.cbSize = sizeof(launch);
        launch.hwnd = window;
        launch.lpVerb = L"runas";
        launch.lpFile = exe.c_str();
        launch.lpParameters = args.c_str();
        launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        launch.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&launch)) {
            DWORD code = GetLastError();
            if (code != ERROR_CANCELLED)
                error(L"앱 폴더의 MicRackSetup.exe와 관리자 권한을 확인하세요.", HRESULT_FROM_WIN32(code));
            return;
        }
        setupProcess = launch.hProcess;
        controls();
    }

    void refresh(bool afterSetup = false) {
        bool wasApplied = apply();
        for (int control : {INPUT_DEVICE, HEADPHONES}) {
            auto& items = control == INPUT_DEVICE ? inputs : headphones;
            auto* old = selectedDevice(control);
            std::wstring previous = old ? old->id : L"";
            bool initial = send(control, CB_GETCOUNT) == 0;
            bool previousOwner = old && old->owned;
            send(control, CB_RESETCONTENT);
            HRESULT hr = devices(control == INPUT_DEVICE ? eCapture : eRender, items);
            if (FAILED(hr)) error(L"오디오 장치 목록을 읽지 못했습니다.", hr);
            if (control == HEADPHONES) {
                send(control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"기기 선택 안 함"));
                send(control, CB_SETCURSEL, 0);
            }
            for (auto& device : items) {
                LRESULT row = send(control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(device.name.c_str()));
                bool prefer = initial && control == INPUT_DEVICE && (device.preferred || items.size() == 1);
                if (device.id == previous || prefer) send(control, CB_SETCURSEL, row);
            }
            if (control == INPUT_DEVICE) {
                chooseMic();
                if (!wasApplied && previousOwner && !afterSetup)
                    CheckDlgButton(window, APPLY_APO, BST_UNCHECKED);
            }
        }
        if (!selectedDevice(HEADPHONES)) {
            send(LISTEN_MODE, CB_SETCURSEL, 0);
            stream.monitorMode = MonitorMode::off;
        }
        controls();
    }

    void list(int index) {
        send(EFFECTS, LB_RESETCONTENT);
        int row = 0;
        for (auto& plugin : rack.plugins) {
            auto title = std::to_wstring(++row) + (plugin->bypass ? L"   [끔]  " : L"   ") + plugin->name;
            send(EFFECTS, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(title.c_str()));
        }
        send(EFFECTS, LB_SETCURSEL, std::min(index, row - 1));
        controls();
    }

    void bundle() {
        ComPtr<IFileOpenDialog> dialog;
        HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(dialog.GetAddressOf()));
        if (SUCCEEDED(hr)) hr = dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (SUCCEEDED(hr)) hr = dialog->SetTitle(L"이름이 .vst3로 끝나는 플러그인 폴더를 선택하세요");
        if (SUCCEEDED(hr)) hr = dialog->Show(window);
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        ComPtr<IShellItem> item;
        if (SUCCEEDED(hr)) hr = dialog->GetResult(&item);
        PWSTR path = nullptr;
        if (SUCCEEDED(hr)) hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (FAILED(hr)) { error(L"VST3 폴더를 선택하지 못했습니다.", hr); return; }
        std::wstring folder(path);
        CoTaskMemFree(path);
        if (folder.size() < 5 || _wcsicmp(folder.c_str() + folder.size() - 5, L".vst3")) {
            error(L"플러그인 하나의 .vst3 폴더를 선택하세요.");
            return;
        }
        load(folder);
    }

    void add() {
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter = L"64비트 VST 효과 (*.dll, *.vst3)\0*.dll;*.vst3\0VST3\0*.vst3\0VST2\0*.dll\0";
        dialog.lpstrTitle = L"신뢰하는 64비트 VST2 또는 VST3 효과를 선택하세요";
        dialog.lpstrFile = path;
        dialog.nMaxFile = 32768;
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (!GetOpenFileNameW(&dialog)) {
            DWORD status = CommDlgExtendedError();
            if (status) error(L"파일 선택 창을 열지 못했습니다.", HRESULT_FROM_WIN32(status));
            return;
        }
        load(path);
    }
    void load(const std::wstring& path) {
        auto fx = std::make_unique<Plugin>();
        using Status = Plugin::Error;
        switch (fx->load(path.c_str())) {
        case Status::load:
            error(L"효과를 열지 못했습니다. Windows x64용 파일과 필요한 구성 요소를 확인하세요.");
            return;
        case Status::entry:
        case Status::invalid:
            error(L"플러그인을 초기화하지 못했습니다. 64비트 VST2 또는 VST3 효과를 선택하세요.");
            return;
        case Status::format:
            error(L"모노 또는 스테레오 입출력과 32비트 실수 처리를 지원하는 효과를 선택하세요.");
            return;
        case Status::ok: break;
        }
        fx->name = path.substr(path.find_last_of(L"\\/") + 1);
        rack.plugins.push_back(std::move(fx));
        list(static_cast<int>(rack.plugins.size()) - 1);
    }

    void loadVoice(VoicePreset preset) {
        if (!rack.plugins.empty() &&
            MessageBoxW(window, L"현재 효과 목록을 선택한 프리셋으로 교체할까요?",
                        L"MicRack", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
        wchar_t file[32768]{};
        DWORD length = GetModuleFileNameW(nullptr, file, 32768);
        if (!length || length >= 32768) { error(L"앱 폴더를 찾지 못했습니다."); return; }
        auto dir = vst3::Path(file).parent_path();
        editor.close();
        auto missing = loadVoiceChain(rack, [&](const char* name) {
            return dir / (std::string("MicRack-") + name + ".dll");
        }, preset);
        if (!missing.empty()) {
            error((missing.filename().wstring() + L" 효과를 열 수 없습니다. 앱과 동봉된 DLL을 같은 폴더에 풀어 주세요.").c_str());
            return;
        }
        CheckDlgButton(window, BYPASS_ALL, BST_UNCHECKED);
        list(0);
    }

    void gain(int db) {
        rack.gain = std::pow(10.f, db / 20.f);
        auto value = std::to_wstring(db) + L" dB";
        label(GAIN_VALUE, value.c_str());
        send(GAIN, TBM_SETPOS, TRUE, db + 48);
    }

    void toggle() {
        HRESULT hr;
        if (stream.active()) {
            hr = stream.stop();
        } else {
            auto* in = selectedDevice(INPUT_DEVICE);
            auto* hp = selectedDevice(HEADPHONES);
            if (!in || !IsWindowEnabled(GetDlgItem(window, RUN_AUDIO))) return;
            hr = stream.start(*in, apply(), hp ? hp->id : L"");
            if (SUCCEEDED(hr)) label(STATUS_LINE, L"장치 연결 중…");
        }
        controls();
        if (FAILED(hr)) {
            if (hr == HRESULT_FROM_WIN32(ERROR_BUSY)) error(L"다른 MicRack 창에서 이 마이크를 사용 중입니다.");
            else if (hr == AUDCLNT_E_RAW_MODE_UNSUPPORTED) error(L"RAW 캡처를 시작할 수 없습니다. 미리 듣기로 확인하세요.", hr);
            else if (hr == E_ACCESSDENIED) error(L"Windows 개인정보 설정에서 데스크톱 앱의 마이크 사용을 허용하세요.", hr);
            else error(L"장치 연결을 확인하고 새로 고침 후 다시 시작하세요.", hr);
        }
    }

    void meter(int id, float peak) {
        int db = peak > 0 ? static_cast<int>(20 * std::log10(peak)) : -60;
        send(id, PBM_SETPOS, std::clamp(db + 60, 0, 60));
    }

    void tick() {
        if (setupProcess && WaitForSingleObject(setupProcess, 0) == WAIT_OBJECT_0) {
            DWORD code = 1;
            GetExitCodeProcess(setupProcess, &code);
            CloseHandle(setupProcess);
            setupProcess = nullptr;
            refresh(code == 0);
        }
        if (stream.ended()) toggle();
        if (!stream.active() && !setupProcess && changes && changes->changed.exchange(false)) refresh();
        float peak = rack.outputPeak.load();
        meter(INPUT_METER, rack.inputPeak);
        meter(OUTPUT_METER, peak);
        if (!stream.ready) return;
        auto state = stream.update();
        monitorStatus();
        if (state == Stream::State::waiting)
            label(STATUS_LINE, L"APO 대기 중  ·  원음이 전달될 수 있습니다. 마이크와 향상 기능을 확인하세요.");
        else if (rack.failed()) label(STATUS_LINE, L"VST3 오류로 효과음이 무음입니다. 원음이 전달될 수 있습니다.");
        else if (FAILED(stream.monitorResult.load()))
            label(STATUS_LINE, state == Stream::State::preview ? L"헤드폰 연결이 끊겼습니다." :
                  L"헤드폰 연결이 끊겼습니다. 마이크 효과는 유지됩니다.");
        else if (state == Stream::State::silent)
            label(STATUS_LINE, L"APO 연결됨  ·  입력 신호 또는 처리된 소리를 기다리는 중입니다.");
        else if (peak > 1) label(STATUS_LINE, L"출력이 너무 큽니다. 출력 음량을 낮추세요.");
        else {
            auto status = std::wstring(state == Stream::State::preview ? L"미리 듣기" : L"마이크 APO 처리 확인") +
                          (rack.dry ? L"  ·  효과 우회" : L"  ·  효과 " + std::to_wstring(rack.plugins.size()) + L"개");
            auto gaps = stream.gaps.load() + stream.underruns;
            if (gaps) status += L"  ·  누락 " + std::to_wstring(gaps);
            if (stream.monitorGaps) status += L"  ·  듣기 누락 " + std::to_wstring(stream.monitorGaps.load());
            label(STATUS_LINE, status.c_str());
        }
    }

    void command(int id, int action) {
        if (id == LISTEN_MODE && action == CBN_SELCHANGE) {
            int choice = chosen(LISTEN_MODE);
            stream.monitorMode = choice == 1 ? MonitorMode::dry : choice == 2 ? MonitorMode::wet : MonitorMode::off;
            controls();
            return;
        }
        if (id == APPLY_APO) { controls(); return; }
        if (id == SETUP_APO) { setup(); return; }
        if (id == INPUT_DEVICE || id == HEADPHONES || id == EFFECTS) {
            if (id == EFFECTS && action == LBN_DBLCLK) id = EDIT_EFFECT;
            else {
                if (id == INPUT_DEVICE && action == CBN_SELCHANGE) chooseMic();
                if (id == HEADPHONES && action == CBN_SELCHANGE) {
                    send(LISTEN_MODE, CB_SETCURSEL, 0);
                    stream.monitorMode = MonitorMode::off;
                }
                controls();
                return;
            }
        }
        if (id == RUN_AUDIO) { toggle(); return; }
        if (id == UNITY) { gain(0); return; }
        if (id == BYPASS_ALL) {
            rack.dry = IsDlgButtonChecked(window, BYPASS_ALL) == BST_CHECKED;
            monitorStatus();
            return;
        }
        int index = selection();
        bool valid = index >= 0 && index < static_cast<int>(rack.plugins.size());
        if (valid && id == EDIT_EFFECT) {
            auto& fx = *rack.plugins[index];
            editor.open(window, fx, fx.name);
            return;
        }
        if (valid && id == BYPASS_EFFECT) {
            auto& fx = *rack.plugins[index];
            fx.bypass = !fx.bypass.load();
            list(index);
            return;
        }
        if (stream.active()) return;
        if (id == REFRESH_DEVICES) { refresh(); return; }
        if (id == LOAD_GAME) { loadVoice(VoicePreset::game); return; }
        if (id == LOAD_CAFE) { loadVoice(VoicePreset::cafe); return; }
        if (id == LOAD_VOICE) { loadVoice(VoicePreset::full); return; }
        if (id == ADD_EFFECT) { add(); return; }
        if (id == ADD_BUNDLE) { bundle(); return; }
        if (!valid) return;
        if (id == REMOVE_EFFECT) {
            editor.close();
            rack.plugins.erase(rack.plugins.begin() + index);
            list(index);
        } else if (id == MOVE_UP || id == MOVE_DOWN) {
            int next = index + (id == MOVE_UP ? -1 : 1);
            if (next < 0 || next >= static_cast<int>(rack.plugins.size())) return;
            std::swap(rack.plugins[index], rack.plugins[next]);
            list(next);
        }
    }

    static INT_PTR CALLBACK dialog(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, DWLP_USER));
        if (msg == WM_INITDIALOG) {
            app = reinterpret_cast<App*>(l);
            SetWindowLongPtrW(hwnd, DWLP_USER, l);
            app->window = hwnd;
            app->send(GAIN, TBM_SETRANGE, TRUE, MAKELPARAM(0, 60));
            app->gain(0);
            if (SUCCEEDED(enumerator(app->deviceSource.GetAddressOf()))) {
                app->changes.Attach(new (std::nothrow) DeviceEvents());
                if (app->changes && FAILED(app->deviceSource->RegisterEndpointNotificationCallback(app->changes.Get())))
                    app->changes.Reset();
            }
            for (auto text : {L"꺼짐", L"원음 듣기", L"효과음 듣기"})
                app->send(LISTEN_MODE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
            app->send(LISTEN_MODE, CB_SETCURSEL, 0);
            app->send(LISTEN_GAIN, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
            app->send(LISTEN_GAIN, TBM_SETPOS, TRUE, 25);
            for (int id : {INPUT_METER, OUTPUT_METER}) app->send(id, PBM_SETRANGE32, 0, 60);
            app->refresh();
            SetTimer(hwnd, 1, 60, nullptr);
            return TRUE;
        }
        if (!app) return FALSE;
        switch (msg) {
        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(l) == GetDlgItem(hwnd, GAIN))
                app->gain(static_cast<int>(app->send(GAIN, TBM_GETPOS)) - 48);
            if (reinterpret_cast<HWND>(l) == GetDlgItem(hwnd, LISTEN_GAIN)) {
                int percent = static_cast<int>(app->send(LISTEN_GAIN, TBM_GETPOS));
                app->stream.monitorGain = percent / 100.f;
                app->label(LISTEN_VALUE, (std::to_wstring(percent) + L"%").c_str());
            }
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(w) == IDCANCEL) SendMessageW(hwnd, WM_CLOSE, 0, 0);
            else app->command(LOWORD(w), HIWORD(w));
            return TRUE;
        case WM_TIMER: app->tick(); return TRUE;
        case WM_CLOSE:
            KillTimer(hwnd, 1);
            if (app->changes) app->deviceSource->UnregisterEndpointNotificationCallback(app->changes.Get());
            if (app->setupProcess) CloseHandle(app->setupProcess);
            app->stream.stop();
            app->editor.close();
            DestroyWindow(hwnd);
            return TRUE;
        case WM_DESTROY: PostQuitMessage(0); return TRUE;
        }
        return FALSE;
    }
public:
    int run(HINSTANCE instance, int show) {
        if (!CreateDialogParamW(instance, MAKEINTRESOURCEW(MAIN_WINDOW), nullptr, dialog,
                                reinterpret_cast<LPARAM>(this))) {
            error(L"메인 창을 열지 못했습니다.", HRESULT_FROM_WIN32(GetLastError()));
            return 1;
        }
        ShowWindow(window, show);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (editor.handle() && IsDialogMessageW(editor.handle(), &msg)) continue;
            if (IsDialogMessageW(window, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return 0;
    }
};
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS};
    if (!InitCommonControlsEx(&controls) || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        MessageBoxW(nullptr, L"Windows 오디오 앱을 초기화할 수 없습니다.", L"MicRack", MB_ICONERROR);
        return 1;
    }
    int code = App().run(instance, show);
    CoUninitialize();
    return code;
}
