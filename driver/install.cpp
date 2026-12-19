#include <windows.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <newdev.h>
#include <cwchar>
#include <string>

namespace {
constexpr wchar_t hardwareId[] = L"Root\\MicRackAudio\0";
constexpr wchar_t title[] = L"MicRack 가상 마이크";

int fail(const wchar_t* message, DWORD code) {
    wchar_t text[512]{};
    std::swprintf(text, 512, L"%ls\n\nWindows 오류 0x%08lX", message, code);
    MessageBoxW(nullptr, text, title, MB_ICONERROR);
    return 1;
}

struct Devices {
    HDEVINFO set;
    ~Devices() { if (set != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(set); }
};

DWORD findAdapter(HDEVINFO set, bool& present) {
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &device); ++i) {
        wchar_t ids[4096]{};
        DWORD type = 0;
        if (!SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_HARDWAREID, &type,
                reinterpret_cast<BYTE*>(ids), sizeof(ids) - sizeof(wchar_t), nullptr)) {
            DWORD err = GetLastError();
            if (err == ERROR_INVALID_DATA) continue;
            return err;
        }
        if (type != REG_MULTI_SZ) continue;
        for (auto* id = ids; *id; id += std::wcslen(id) + 1) {
            if (_wcsicmp(id, hardwareId) == 0) {
                present = true;
                return ERROR_SUCCESS;
            }
        }
    }
    DWORD err = GetLastError();
    return err == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : err;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t exe[MAX_PATH]{};
    DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!length || length >= MAX_PATH) return fail(L"설치 경로를 확인할 수 없습니다.", GetLastError());
    std::wstring folder(exe);
    folder.resize(folder.find_last_of(L"\\/") + 1);
    std::wstring inf = folder + L"MicRackAudio.inf";
    // Never create a device node for a development package lacking a signed catalog.
    SP_INF_SIGNER_INFO_W signer{};
    signer.cbSize = sizeof(signer);
    if (GetFileAttributesW((folder + L"MicRackAudio.cat").c_str()) == INVALID_FILE_ATTRIBUTES ||
        !SetupVerifyInfFileW(inf.c_str(), nullptr, &signer)) {
        return fail(L"서명된 드라이버 패키지가 필요합니다. 장치를 변경하지 않았습니다.", GetLastError());
    }
    GUID deviceClass{};
    wchar_t className[MAX_CLASS_NAME_LEN]{};
    if (!SetupDiGetINFClassW(inf.c_str(), &deviceClass, className, MAX_CLASS_NAME_LEN, nullptr))
        return fail(L"드라이버 정보를 읽을 수 없습니다.", GetLastError());
    Devices devices{SetupDiGetClassDevsW(&deviceClass, L"ROOT", nullptr, DIGCF_PRESENT)};
    if (devices.set == INVALID_HANDLE_VALUE) return fail(L"장치 목록을 읽을 수 없습니다.", GetLastError());
    bool present = false;
    DWORD err = findAdapter(devices.set, present);
    if (err) return fail(L"기존 장치를 확인할 수 없습니다.", err);
    if (MessageBoxW(nullptr, present ? L"MicRack Audio 드라이버를 업데이트하시겠습니까?" :
                    L"MicRack Audio 가상 마이크와 송출 장치를 설치하시겠습니까?",
                    title, MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    SP_DEVINFO_DATA node{};
    node.cbSize = sizeof(node);
    if (!present) {
        if (!SetupDiCreateDeviceInfoW(devices.set, className, &deviceClass, L"MicRack Audio",
                                       nullptr, DICD_GENERATE_ID, &node) ||
            !SetupDiSetDeviceRegistryPropertyW(devices.set, &node, SPDRP_HARDWAREID,
                reinterpret_cast<const BYTE*>(hardwareId), sizeof(hardwareId)) ||
            !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, devices.set, &node))
            return fail(L"MicRack Audio 장치를 만들지 못했습니다.", GetLastError());
    }
    BOOL reboot = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, hardwareId, inf.c_str(),
                                            INSTALLFLAG_NONINTERACTIVE, &reboot)) {
        err = GetLastError();
        if (!present && !SetupDiCallClassInstaller(DIF_REMOVE, devices.set, &node))
            return fail(L"설치 실패 후 새 장치 등록을 취소하지 못했습니다.", err);
        return fail(L"드라이버를 설치하지 못했습니다. 패키지 서명과 관리자 권한을 확인하세요.", err);
    }
    MessageBoxW(nullptr, reboot ? L"설치가 끝났습니다. Windows를 다시 시작하세요." :
                L"설치가 끝났습니다. MicRack에서 새로 고침을 누르세요.", title, MB_OK);
    return 0;
}
