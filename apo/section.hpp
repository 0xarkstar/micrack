#pragma once

#include "channel.hpp"
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <cwchar>

namespace micapo {

inline bool guidText(const GUID& guid, wchar_t (&text)[39]) {
    return StringFromGUID2(guid, text, 39)==39 && !IsEqualGUID(guid, GUID_NULL);
}

inline bool registeredUser(const wchar_t* guid, wchar_t (&sid)[192]) {
    wchar_t path[100];
    if (std::swprintf(path,100,L"SOFTWARE\\MicRack\\Capture\\%ls",guid)<0) return false;
    DWORD size = sizeof(sid);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,path,L"UserSid",RRF_RT_REG_SZ,nullptr,sid,&size)
        != ERROR_SUCCESS || size<8 || size>sizeof(sid)) return false;
    if (std::wcsncmp(sid,L"S-1-",4)!=0 || std::wcsspn(sid+4,L"0123456789-")!=std::wcslen(sid+4))
        return false;
    PSID user = nullptr;
    if (!ConvertStringSidToSidW(sid,&user)) return false;
    LocalFree(user);
    return true;
}

inline bool currentUser(wchar_t (&sid)[192]) {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return false;
    alignas(TOKEN_USER) BYTE bytes[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
    DWORD n;
    BOOL ok = GetTokenInformation(token,TokenUser,bytes,sizeof(bytes),&n);
    CloseHandle(token);
    LPWSTR text = nullptr;
    if (!ok || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes)->User.Sid,&text)) return false;
    int result = std::swprintf(sid,192,L"%ls",text);
    LocalFree(text);
    return result > 0;
}

class Section {
    HANDLE handle = nullptr;
    Channel* mapped = nullptr;
    bool locked = false;

    // A name alone is not sufficient evidence of who created the object.
    static bool systemOwner(HANDLE mapping) {
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        PSID owner = nullptr;
        if (GetSecurityInfo(mapping,SE_KERNEL_OBJECT,OWNER_SECURITY_INFORMATION,
            &owner,nullptr,nullptr,nullptr,&descriptor)!=ERROR_SUCCESS) return false;
        bool trusted = owner && (IsWellKnownSid(owner,WinLocalServiceSid) ||
            IsWellKnownSid(owner,WinLocalSystemSid) || IsWellKnownSid(owner,WinNetworkServiceSid));
        LocalFree(descriptor);
        return trusted;
    }
public:
    Section() = default;
    ~Section() { close(); }
    Section(const Section&) = delete;
    Section& operator=(const Section&) = delete;
    void close() {
        if (locked) VirtualUnlock(mapped,sizeof(Channel));
        locked = false;
        if (mapped) UnmapViewOfFile(mapped);
        if (handle) CloseHandle(handle);
        mapped = nullptr;
        handle = nullptr;
    }
    Channel* get() const noexcept { return mapped; }

    // Only a service-hosted APO creates the pagefile-backed section. Its
    // sole non-service consumer is the account approved during registration.
    bool open(const GUID& endpoint, bool create) {
        close();
        wchar_t guid[39]{}, sid[192]{}, name[320]{};
        if (!guidText(endpoint,guid) || !registeredUser(guid,sid) ||
            std::swprintf(name,320,L"Global\\MicRack.Capture.v1.%ls.%ls",guid,sid)<0) return false;
        if (create) {
            wchar_t policy[384];
            if (std::swprintf(policy,384,L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;NS)(A;;0x20006;;;%ls)",sid)<0)
                return false;
            PSECURITY_DESCRIPTOR descriptor = nullptr;
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(policy,SDDL_REVISION_1,
                                                                      &descriptor,nullptr)) return false;
            SECURITY_ATTRIBUTES sa{sizeof(sa),descriptor,FALSE};
            handle = CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(Channel),name);
            LocalFree(descriptor);
        } else {
            wchar_t me[192];
            if (!currentUser(me) || std::wcscmp(me,sid)) return false;
            handle = OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE|READ_CONTROL,FALSE,name);
        }
        if (handle && systemOwner(handle)) mapped = static_cast<Channel*>(
            MapViewOfFile(handle,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(Channel)));
        if (create && mapped) locked = VirtualLock(mapped,sizeof(Channel)) != FALSE;
        if (!mapped || (create && !locked)) close();
        return mapped != nullptr;
    }
};
} // namespace micapo
