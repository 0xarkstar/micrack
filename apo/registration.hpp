#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace micsetup {
using String = std::wstring;
enum class Problem { invalid, missing, occupied, disabled, conflict, account };
enum class Outcome { install, remove, last, absent, changed };

constexpr wchar_t clsid[] = L"{9844F93B-CAC2-4721-8E66-3745AE83714D}";
constexpr wchar_t friendly[] = L"MicRack Capture";
constexpr wchar_t sfx[] = L"{D04E05A6-594B-4FB6-A80D-01AF5EED7D1D},5";
constexpr wchar_t composite[] = L"{D04E05A6-594B-4FB6-A80D-01AF5EED7D1D},13";
constexpr wchar_t legacy[] = L"{D04E05A6-594B-4FB6-A80D-01AF5EED7D1D},1";
constexpr wchar_t legacyPost[] = L"{D04E05A6-594B-4FB6-A80D-01AF5EED7D1D},2";
constexpr wchar_t modes[] = L"{D3993A3F-99C2-4402-B5EC-A92A0367664B},5";
constexpr wchar_t disabled[] = L"{1DA5D803-D492-4EDD-8C23-E0C0FFEE7F0E},5";
constexpr wchar_t root[] = L"SOFTWARE\\MicRack";
constexpr wchar_t capture[] = L"SOFTWARE\\MicRack\\Capture";
inline const String com = String(L"SOFTWARE\\Classes\\CLSID\\") + clsid;
inline const String server = com + L"\\InprocServer32";
inline const String engine = String(L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\") + clsid;

inline bool validGuid(const String& id) {
    if (id.size() != 38 || id.front() != L'{' || id.back() != L'}') return false;
    for (unsigned i = 1; i < 37; ++i) {
        wchar_t c = id[i];
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (c != L'-') return false;
        } else if (!(c >= L'0' && c <= L'9') && !(c >= L'A' && c <= L'F')) return false;
    }
    return id != L"{00000000-0000-0000-0000-000000000000}";
}

inline String record(const String& id) { return String(capture) + L"\\" + id; }
inline String endpoint(const String& id) {
    return L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Capture\\" + id;
}

// Keep registry types and content distinct. A present but malformed or
// zero-length slot is never treated as an empty slot available for use.
struct Value {
    uint32_t type = UINT32_MAX;
    std::vector<uint8_t> bytes;
    explicit operator bool() const { return type != UINT32_MAX; }
    bool operator==(const Value& b) const { return type == b.type && bytes == b.bytes; }
    bool operator!=(const Value& b) const { return !(*this == b); }
};

inline Value stringValue(const String& s, uint32_t type = 1) {
    auto* p = reinterpret_cast<const uint8_t*>(s.c_str());
    return {type, {p, p + (s.size() + 1) * sizeof(wchar_t)}};
}
inline Value number(uint32_t n) {
    auto* p = reinterpret_cast<const uint8_t*>(&n);
    return {4, {p, p + sizeof(n)}};
}
inline Value modeList() {
    // REG_MULTI_SZ. DEFAULT and COMMUNICATIONS only. Leave RAW unprocessed.
    constexpr wchar_t ids[] = L"{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}\0"
                              L"{98951333-B9CD-48B1-A0A3-FF40682D73F7}\0";
    return stringValue(String(ids, sizeof(ids) / sizeof(wchar_t) - 1), 7);
}

template<class Registry>
Outcome configure(Registry& db, const String& id, const String& userSid, const String& path) {
    if (!validGuid(id)) throw Problem::invalid;
    const String key = record(id), ep = endpoint(id), fx = ep + L"\\FxProperties";
    const bool installing = !userSid.empty();
    auto account = db.get(key, L"UserSid");
    if (!installing && !account) return Outcome::absent;
    unsigned registered = 0;
    for (auto& child : db.children(capture))
        if (validGuid(child) && db.get(record(child), L"UserSid")) ++registered;
    if (installing && !registered && (db.exists(com) || db.exists(server) || db.exists(engine)))
        throw Problem::conflict;
    const Value slot = db.get(fx, sfx), list = db.get(fx, modes);
    const Value ours = stringValue(clsid);
    if (installing) {
        if (!db.exists(ep) || db.get(ep, L"DeviceState") != number(1)) throw Problem::missing;
        if (account && account != stringValue(userSid)) throw Problem::account;
        if ((!account && db.exists(key)) || (account && !db.get(key, L"CreatedFxKey")))
            throw Problem::conflict;
        if (db.get(fx, legacy) || db.get(fx, legacyPost) || db.get(fx, composite) ||
            (slot && (!account || slot != ours)) || (list && (!account || list != modeList())))
            throw Problem::occupied;
        for (auto& location : {fx, ep + L"\\Properties"}) {
            auto state = db.get(location, disabled);
            if (state && state != number(0)) throw Problem::disabled;
        }
        if (!account) {
            db.put(key, L"CreatedFxKey", number(!db.exists(fx)));
            db.put(key, L"UserSid", stringValue(userSid));
        }
        if (!list) db.put(fx, modes, modeList());
        if (!slot) db.put(fx, sfx, ours);
    } else {
        // A device update can change the slot between installation and removal.
        // Discard only values still owned by us. Leave a replacement APO intact.
        if (slot == ours) db.erase(fx, sfx);
        if ((slot == ours || !slot) && !db.get(fx, composite) && list == modeList())
            db.erase(fx, modes);
        if (db.get(key, L"CreatedFxKey") == number(1)) db.prune(fx);
        db.erase(key, L"CreatedFxKey");
        db.erase(key, L"UserSid");
        db.prune(key);
        if (registered != 1) return Outcome::remove;
        db.prune(capture);
        db.prune(root);
        auto currentServer = db.get(server, L"");
        if (currentServer && currentServer != stringValue(path)) return Outcome::changed;
    }

    // System-wide COM and AudioEngine registration is shared across mics.
    auto field = [&](const String& k, const String& name, const Value& value) {
        auto current = db.get(k, name);
        if (installing) {
            if (!current) db.put(k, name, value);
            else if (current != value) throw Problem::conflict;
        } else if (current == value) db.erase(k, name);
    };
    field(com, L"", stringValue(friendly));
    field(server, L"", stringValue(path));
    field(server, L"ThreadingModel", stringValue(L"Both"));
    field(engine, L"FriendlyName", stringValue(friendly));
    field(engine, L"Copyright", stringValue(L"Copyright (c) 2026 MicRack contributors"));
    field(engine, L"MajorVersion", number(1));
    field(engine, L"MinorVersion", number(0));
    field(engine, L"Flags", number(15));
    for (auto name : {L"MinInputConnections", L"MaxInputConnections", L"MinOutputConnections",
                      L"MaxOutputConnections", L"NumAPOInterfaces"})
        field(engine, name, number(1));
    field(engine, L"MaxInstances", number(UINT32_MAX));
    field(engine, L"APOInterface0", stringValue(L"{FD7F2B29-24D0-4B5C-B177-592C39F9CA10}"));
    if (installing) return Outcome::install;
    db.prune(server);
    db.prune(com);
    db.prune(engine);
    return Outcome::last;
}
} // namespace micsetup
