#include "registration.hpp"
#include <windows.h>
#include <aclapi.h>
#include <ktmw32.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstring>
#include <cwchar>
#include <iterator>

namespace {
using namespace micsetup;
constexpr wchar_t title[] = L"MicRack 마이크 효과 등록";
struct Failure { DWORD code; const wchar_t* message; };
void check(LSTATUS status) {
    if (status != ERROR_SUCCESS)
        throw Failure{DWORD(status), L"장치 설정에 접근할 수 없습니다. Windows 권한 또는 다른 프로그램의 설정을 확인하세요."};
}
void require(BOOL ok, const wchar_t* message) {
    if (!ok) throw Failure{GetLastError(), message};
}

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

struct Local {
    void* p = nullptr;
    ~Local() { if (p) LocalFree(p); }
};

struct Key {
    HKEY h = nullptr;
    ~Key() { if (h) RegCloseKey(h); }
};

struct Security {
    Local sd;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, FALSE};
    explicit Security(const wchar_t* descriptor) {
        require(ConvertStringSecurityDescriptorToSecurityDescriptorW(descriptor, SDDL_REVISION_1,
                                                                      &sd.p, nullptr),
                L"Windows 보안 설명자를 만들 수 없습니다.");
        sa.lpSecurityDescriptor = sd.p;
    }
};

bool trusted(PSID sid) {
    return IsWellKnownSid(sid, WinBuiltinAdministratorsSid) || IsWellKnownSid(sid, WinLocalSystemSid);
}

// Reject user-writable account bindings and DLL paths. Existing ACLs are
// never modified, even when an endpoint denies access to an administrator.
void checkAccess(HANDLE handle, SE_OBJECT_TYPE kind, DWORD safe) {
    Local descriptor;
    PSID owner = nullptr;
    PACL acl = nullptr;
    check(GetSecurityInfo(handle, kind, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                          &owner, nullptr, &acl, nullptr, &descriptor.p));
    if (!owner || !trusted(owner) || !acl) throw Problem::conflict;
    for (DWORD i = 0; i < acl->AceCount; ++i) {
        void* item = nullptr;
        require(GetAce(acl, i, &item), L"설치 권한을 확인할 수 없습니다.");
        auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(item);
        if (ace->Header.AceType == ACCESS_DENIED_ACE_TYPE) continue;
        if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE) throw Problem::conflict;
        if ((ace->Mask & ~safe) && !trusted(&ace->SidStart)) throw Problem::conflict;
    }
}

// Load the Windows transaction manager from System32, even when Setup
// itself is run from a writable download directory.
struct TransactionManager {
    HMODULE module = LoadLibraryExW(L"ktmw32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ~TransactionManager() { if (module) FreeLibrary(module); }
    FARPROC symbol(const char* name) const {
        FARPROC address = module ? GetProcAddress(module, name) : nullptr;
        require(address != nullptr, L"Windows 트랜잭션 관리자를 사용할 수 없습니다.");
        return address;
    }
};

// Registry writes for the selected capture endpoint, account binding, COM
// server and APO metadata must become visible together, including on failure.
class Registry {
    TransactionManager manager;
    decltype(&RollbackTransaction) rollback =
        reinterpret_cast<decltype(&RollbackTransaction)>(manager.symbol("RollbackTransaction"));
    Handle tx;
    bool finished = false;
    Security accounts{L"O:BAD:P(A;;KA;;;BA)(A;;KA;;;SY)(A;;KR;;;AU)(A;;KR;;;LS)"};

    bool open(Key& key, const String& path, REGSAM access = KEY_READ) {
        const bool binding = path.find(capture) == 0 && path.size() > std::size(capture);
        if (binding) access |= READ_CONTROL;
        auto status = RegOpenKeyTransactedW(HKEY_LOCAL_MACHINE, path.c_str(), 0,
                                            access | KEY_WOW64_64KEY, &key.h, tx.h, nullptr);
        if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) return false;
        check(status);
        if (binding) checkAccess(key.h, SE_REGISTRY_KEY, KEY_READ | GENERIC_READ);
        return true;
    }
public:
    Registry() {
        auto create = reinterpret_cast<decltype(&CreateTransaction)>(manager.symbol("CreateTransaction"));
        tx.h = create(nullptr, nullptr, 0, 0, 0, 0, nullptr);
        require(tx.h != INVALID_HANDLE_VALUE, L"Windows 레지스트리 트랜잭션을 시작할 수 없습니다.");
    }
    ~Registry() { if (!finished) rollback(tx.h); }
    void commit() {
        auto apply = reinterpret_cast<decltype(&CommitTransaction)>(manager.symbol("CommitTransaction"));
        require(apply(tx.h), L"등록 정보 변경을 완료하지 못했습니다.");
        finished = true;
    }
    bool exists(const String& path) {
        Key key;
        return open(key, path);
    }
    std::vector<String> children(const String& path) {
        Key key;
        std::vector<String> names;
        if (!open(key, path)) return names;
        for (DWORD i = 0; ; ++i) {
            wchar_t name[256];
            DWORD n = std::size(name);
            auto status = RegEnumKeyExW(key.h, i, name, &n, nullptr, nullptr, nullptr, nullptr);
            if (status == ERROR_NO_MORE_ITEMS) break;
            check(status);
            names.emplace_back(name, n);
        }
        return names;
    }
    Value get(const String& path, const String& name) {
        Key key;
        if (!open(key, path, KEY_QUERY_VALUE)) return {};
        DWORD type = 0, length = 0;
        auto status = RegQueryValueExW(key.h, name.c_str(), nullptr, &type, nullptr, &length);
        if (status == ERROR_FILE_NOT_FOUND) return {};
        check(status);
        if (type == UINT32_MAX) throw Problem::conflict;
        Value result{type, std::vector<uint8_t>(length)};
        check(RegQueryValueExW(key.h, name.c_str(), nullptr, nullptr, result.bytes.data(), &length));
        return result;
    }
    void put(const String& path, const String& name, const Value& value) {
        Key key;
        // ACL applies only when creating a new MicRack user binding.
        auto* attrs = path.find(capture) == 0 ? &accounts.sa : nullptr;
        const REGSAM rights = KEY_SET_VALUE | KEY_WOW64_64KEY | (attrs ? READ_CONTROL : 0);
        check(RegCreateKeyTransactedW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr,
                                     REG_OPTION_NON_VOLATILE, rights,
                                     attrs, &key.h, nullptr, tx.h, nullptr));
        if (attrs) checkAccess(key.h, SE_REGISTRY_KEY, KEY_READ | GENERIC_READ);
        check(RegSetValueExW(key.h, name.c_str(), 0, value.type, value.bytes.data(), DWORD(value.bytes.size())));
    }
    void erase(const String& path, const String& name) {
        Key key;
        if (!open(key, path, KEY_SET_VALUE)) return;
        auto status = RegDeleteValueW(key.h, name.c_str());
        if (status != ERROR_FILE_NOT_FOUND) check(status);
    }
    void prune(const String& path) {
        DWORD subkeys = 0, values = 0;
        {
            Key key;
            if (!open(key, path)) return;
            check(RegQueryInfoKeyW(key.h, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr,
                                   &values, nullptr, nullptr, nullptr, nullptr));
        }
        if (!subkeys && !values)
            check(RegDeleteKeyTransactedW(HKEY_LOCAL_MACHINE, path.c_str(), KEY_WOW64_64KEY,
                                         0, tx.h, nullptr));
    }
};

// Never register a DLL in a user-writable location or follow a junction.
void protectedObject(HANDLE file, bool directory) {
    BY_HANDLE_FILE_INFORMATION info{};
    require(GetFileInformationByHandle(file, &info), L"설치 경로를 확인할 수 없습니다.");
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory ||
        (!directory && info.nNumberOfLinks != 1)) throw Problem::conflict;
    checkAccess(file, SE_FILE_OBJECT, FILE_GENERIC_READ | FILE_GENERIC_EXECUTE | GENERIC_READ | GENERIC_EXECUTE);
}

class Library {
    String folder;
    Handle dir;
    const void* bytes = nullptr;
    DWORD size = 0;
    bool created = false, copied = false;
    bool validImage() const {
        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS64 nt{};
        if (!bytes || size < sizeof(dos) + sizeof(nt)) return false;
        std::memcpy(&dos, bytes, sizeof(dos));
        if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < LONG(sizeof(dos)) ||
            DWORD(dos.e_lfanew) > size - sizeof(nt)) return false;
        std::memcpy(&nt, static_cast<const BYTE*>(bytes) + dos.e_lfanew, sizeof(nt));
        return nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
               (nt.FileHeader.Characteristics & IMAGE_FILE_DLL) && nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    }
    bool openFolder() {
        dir.h = CreateFileW(folder.c_str(), FILE_READ_ATTRIBUTES | READ_CONTROL,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (dir.h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND) return false;
        require(dir.h != INVALID_HANDLE_VALUE, L"설치 폴더를 열 수 없습니다.");
        protectedObject(dir.h, true);
        return true;
    }
    bool matches() {
        Handle file;
        file.h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file.h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND) return false;
        require(file.h != INVALID_HANDLE_VALUE, L"설치 파일을 확인할 수 없습니다.");
        protectedObject(file.h, false);
        LARGE_INTEGER n{};
        DWORD got = 0;
        std::vector<uint8_t> buffer(size);
        if (!GetFileSizeEx(file.h, &n) || n.QuadPart != size ||
            !ReadFile(file.h, buffer.data(), size, &got, nullptr) ||
            got != size || std::memcmp(buffer.data(), bytes, size))
            throw Failure{ERROR_REVISION_MISMATCH, L"기존 DLL이 이 설치 도구와 다릅니다. 기존 버전에서 먼저 등록을 해제하세요."};
        return true;
    }
    void closeFolder() {
        if (dir.h && dir.h != INVALID_HANDLE_VALUE) CloseHandle(dir.h);
        dir.h = nullptr;
    }
public:
    String path;
    Library() {
        PWSTR base = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64, 0, nullptr, &base)))
            throw Failure{ERROR_PATH_NOT_FOUND, L"64비트 Program Files 폴더를 확인할 수 없습니다."};
        folder = String(base) + L"\\MicRack";
        CoTaskMemFree(base);
        path = folder + L"\\MicRackAPO.dll";
        auto res = FindResourceW(nullptr, MAKEINTRESOURCEW(101), RT_RCDATA);
        if (res) {
            size = SizeofResource(nullptr, res);
            bytes = LockResource(LoadResource(nullptr, res));
        }
    }
    void stage() {
        if (!validImage()) throw Failure{ERROR_INVALID_DATA, L"설치 도구에 포함된 APO 파일이 손상되었습니다."};
        Security access(L"O:BAD:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)(A;OICI;GRGX;;;AU)(A;OICI;GRGX;;;LS)");
        created = CreateDirectoryW(folder.c_str(), &access.sa);
        require(created || GetLastError() == ERROR_ALREADY_EXISTS, L"설치 폴더를 만들 수 없습니다.");
        require(openFolder(), L"설치 폴더를 열 수 없습니다.");
        if (matches()) return;
        // Stage only the embedded data. The elevated process never loads or
        // copies DLLs from the caller's writable extraction directory.
        GUID unique{};
        wchar_t id[39]{};
        if (FAILED(CoCreateGuid(&unique)) || !StringFromGUID2(unique, id, 39))
            throw Failure{ERROR_INVALID_DATA, L"임시 파일 이름을 만들 수 없습니다."};
        String temp = folder + L"\\" + id + L".tmp";
        Security fileAccess(L"O:BAD:P(A;;FA;;;BA)(A;;FA;;;SY)(A;;GRGX;;;AU)(A;;GRGX;;;LS)");
        Handle file;
        file.h = CreateFileW(temp.c_str(), GENERIC_WRITE | READ_CONTROL | FILE_READ_ATTRIBUTES,
                             0, &fileAccess.sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(file.h != INVALID_HANDLE_VALUE, L"APO 임시 파일을 만들 수 없습니다.");
        DWORD written = 0;
        bool ok = WriteFile(file.h, bytes, size, &written, nullptr) && written == size && FlushFileBuffers(file.h);
        CloseHandle(file.h);
        file.h = nullptr;
        if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
            DWORD err = GetLastError();
            DeleteFileW(temp.c_str());
            throw Failure{err, L"APO 파일을 설치할 수 없습니다."};
        }
        copied = true;
        if (!matches()) throw Problem::conflict;
    }
    void keep() { copied = created = false; }
    ~Library() {
        if (copied) DeleteFileW(path.c_str());
        closeFolder();
        if (created) RemoveDirectoryW(folder.c_str());
    }
    bool remove() {
        if (!validImage()) return false;
        if (!openFolder() || !matches()) return true;
        if (!DeleteFileW(path.c_str())) return false;
        closeFolder();
        RemoveDirectoryW(folder.c_str()); // Only succeeds for an empty folder.
        return true;
    }
};

String accountName(const String& text) {
    Local account, canonical;
    if (!ConvertStringSidToSidW(text.c_str(), &account.p) || !IsValidSid(account.p) ||
        !ConvertSidToStringSidW(account.p, reinterpret_cast<LPWSTR*>(&canonical.p)) ||
        text != static_cast<const wchar_t*>(canonical.p)) throw Problem::invalid;
    wchar_t name[512]{}, domain[512]{};
    DWORD n = 512, d = 512;
    SID_NAME_USE kind;
    require(LookupAccountSidW(nullptr, account.p, name, &n, domain, &d, &kind),
            L"등록할 Windows 계정을 찾지 못했습니다.");
    if (kind != SidTypeUser) throw Problem::invalid;
    return String(domain) + L"\\" + name;
}

String microphoneName(const String& id) {
    // PKEY_Device_FriendlyName is display-only. The GUID always identifies
    // the capture endpoint, including removal after a device disappears.
    wchar_t name[256]{};
    DWORD size = sizeof(name);
    auto result = RegGetValueW(HKEY_LOCAL_MACHINE, (endpoint(id) + L"\\Properties").c_str(),
                               L"{A45C254E-DF1C-4EFD-8020-67D146A850E0},14",
                               RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, name, &size);
    if (result != ERROR_SUCCESS || !name[0]) return L"마이크 장치 ID";
    for (auto& c : name) {
        if (!c) break;
        if (c < 32 || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) c = L' ';
    }
    return name;
}

int perform(int argc, wchar_t** argv) {
    bool installing = argc == 4 && !std::wcscmp(argv[1], L"/install");
    if (!installing && !(argc == 3 && !std::wcscmp(argv[1], L"/remove"))) throw Problem::invalid;
    String id = argv[2], sid = installing ? argv[3] : L"";
    for (auto& c : id) if (c >= L'a' && c <= L'f') c -= L'a' - L'A';
    if (!validGuid(id)) throw Problem::invalid;
    if (!IsUserAnAdmin()) throw Failure{ERROR_ELEVATION_REQUIRED, L"관리자 권한이 필요합니다."};
    String prompt = installing
        ? L"선택한 마이크에 MicRack을 등록할까요? 이 마이크를 사용하는 다른 앱에도 효과가 적용될 수 있습니다.\n\n효과 제어 계정  " +
          accountName(sid) + L"\n" + sid
        : L"선택한 마이크에서 MicRack 등록을 해제할까요?";
    prompt += L"\n\n" + microphoneName(id) + L"\n" + id;
    if (MessageBoxW(nullptr, prompt.c_str(), title, MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES)
        return ERROR_CANCELLED;

    Handle lock;
    lock.h = CreateMutexW(nullptr, FALSE, L"Global\\MicRackSetup-{9844F93B-CAC2-4721-8E66-3745AE83714D}");
    require(lock.h && GetLastError() != ERROR_ALREADY_EXISTS, L"다른 등록 작업이 끝난 뒤 다시 시도하세요.");
    Registry registry;
    Library file;
    auto result = configure(registry, id, sid, file.path);
    if (result == Outcome::install) file.stage();
    registry.commit();
    file.keep();

    String message = installing
        ? L"마이크 효과를 등록했습니다. MicRack에서 연결 상태를 확인하세요.\nWindows 보안 정책에 따라 효과가 로드되지 않을 수 있습니다."
        : L"마이크 효과 등록을 해제했습니다.";
    if (result == Outcome::absent) message = L"이 마이크는 등록되어 있지 않습니다.";
    if (result == Outcome::changed) message += L"\n다른 프로그램이 변경한 공용 등록 정보와 DLL은 남겨 두었습니다.";
    if (result == Outcome::last) {
        bool removed = false;
        try { removed = file.remove(); } catch (...) {}
        if (!removed) message += L"\n사용 중이거나 확인할 수 없는 DLL은 남겨 두었습니다.\n" + file.path;
    }
    if (result != Outcome::absent)
        message += L"\n\n마이크를 사용하던 앱을 다시 여세요. 변경이 반영되지 않으면 Windows를 다시 시작하세요.";
    MessageBoxW(nullptr, message.c_str(), title, MB_ICONINFORMATION);
    return 0;
}

int fail(const wchar_t* message) {
    MessageBoxW(nullptr, message, title, MB_ICONERROR);
    return 1;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32))
        return fail(L"Windows 시스템 파일 경로를 설정할 수 없습니다.");
    int argc = 0;
    Local args;
    args.p = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!args.p) return fail(L"명령을 확인할 수 없습니다.");
    try { return perform(argc, static_cast<wchar_t**>(args.p)); }
    catch (Problem p) {
        switch (p) {
        case Problem::invalid: return fail(L"MicRack에서 마이크를 선택한 뒤 등록 또는 해제하세요.");
        case Problem::missing: return fail(L"마이크가 연결되어 있지 않거나 비활성 상태입니다.");
        case Problem::occupied: return fail(L"기존 마이크 효과가 사용 중입니다. 다른 효과를 덮어쓰지 않았습니다.");
        case Problem::disabled: return fail(L"이 마이크의 Windows 오디오 향상 기능이 꺼져 있습니다.");
        case Problem::account: return fail(L"다른 Windows 계정에 등록된 마이크입니다. 기존 등록을 먼저 해제하세요.");
        case Problem::conflict: return fail(L"기존 파일이나 등록 정보와 충돌해 작업을 중단했습니다.");
        }
    } catch (Failure f) {
        wchar_t message[512]{};
        std::swprintf(message, 512, L"%ls\n\nWindows 오류 0x%08lX", f.message, f.code);
        return fail(message);
    } catch (...) {}
    return fail(L"등록 정보를 처리할 수 없습니다.");
}
