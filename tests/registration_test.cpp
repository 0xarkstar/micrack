#undef NDEBUG
#include "../apo/registration.hpp"
#include <cassert>
#include <cstdio>
#include <map>

using namespace micsetup;

namespace {
const String a = L"{01234567-89AB-CDEF-0123-456789ABCDEF}";
const String b = L"{01234567-89AB-CDEF-0123-456789ABCDE0}";
const String sid = L"S-1-5-21-1-2-3-1001", other = L"S-1-5-21-1-2-3-1002";
const String dll = L"C:\\Program Files\\MicRack\\MicRackAPO.dll";
using Keys = std::map<String, std::map<String, Value>>;

struct Fake {
    Keys committed, current;
    int fail = -1, step = 0;
    void attempt() { if (++step == fail) throw 1; }
    bool exists(const String& path) const { return current.count(path); }
    Value get(const String& path, const String& name) const {
        if (!exists(path) || !current.at(path).count(name)) return {};
        return current.at(path).at(name);
    }
    std::vector<String> children(const String& path) const {
        std::vector<String> names;
        for (auto& pair : current)
            if (pair.first.find(path + L"\\") == 0 && pair.first.find(L'\\', path.size()+1) == String::npos)
                names.push_back(pair.first.substr(path.size()+1));
        return names;
    }
    void put(const String& path, const String& name, const Value& value) {
        attempt();
        current[path][name] = value;
    }
    void erase(const String& path, const String& name) {
        attempt();
        current.at(path).erase(name);
    }
    void prune(const String& path) {
        attempt();
        if (exists(path) && current.at(path).empty() && children(path).empty()) current.erase(path);
    }
    void commit() { attempt(); committed = current; }
    Outcome run(const String& id, const String& account, int fault = -1) {
        fail = fault;
        step = 0;
        current = committed;
        Outcome result = configure(*this, id, account, dll);
        commit();
        return result;
    }
};

void reject(Fake& reg, const String& id, const String& account, Problem why) {
    auto before = reg.committed;
    try { reg.run(id, account); assert(false); }
    catch (Problem error) { assert(error == why); }
    assert(before == reg.committed);
}

// Simulate a transaction failure on each mutation, and on commit.
void faults(Fake original, const String& account) {
    auto before = original.committed;
    Fake clean = original;
    clean.run(a, account);
    int count = clean.step;
    assert(count > 6);
    for (int i = 1; i <= count; ++i) {
        try { original.run(a, account, i); assert(false); }
        catch (int) {}
        assert(original.committed == before);
        Fake retry = original;
        retry.run(a, account);
        assert(retry.committed == clean.committed);
    }
}
}

int main() {
    Fake reg;
    reject(reg, a, sid, Problem::missing);
    reject(reg, a + L"\\Other", sid, Problem::invalid);
    reject(reg, L"{1234567X-89AB-CDEF-0123-456789ABCDEF}", sid, Problem::invalid);
    reject(reg, L"{00000000-0000-0000-0000-000000000000}", sid, Problem::invalid);
    auto fx = endpoint(a) + L"\\FxProperties";
    reg.committed[endpoint(a)][L"DeviceState"] = number(2);
    reject(reg, a, sid, Problem::missing);
    reg.committed[endpoint(a)][L"DeviceState"] = number(1);
    reg.committed[endpoint(b)][L"DeviceState"] = number(1);
    reg.committed[fx][L"Unrelated"] = stringValue(L"retain");
    for (auto name : {sfx, composite, legacy, L"{D04E05A6-594B-4FB6-A80D-01AF5EED7D1D},2", modes}) {
        reg.committed[fx][name] = stringValue(L"OEM");
        reject(reg, a, sid, Problem::occupied);
        reg.committed[fx][name] = Value{0, {}};
        reject(reg, a, sid, Problem::occupied);
        reg.committed[fx].erase(name);
    }
    reg.committed[fx][sfx] = stringValue(clsid);
    reject(reg, a, sid, Problem::occupied);
    reg.committed[fx].erase(sfx);
    reg.committed[fx][disabled] = number(1);
    reject(reg, a, sid, Problem::disabled);
    reg.committed[fx].erase(disabled);
    auto props = endpoint(a) + L"\\Properties";
    reg.committed[props][disabled] = number(1);
    reject(reg, a, sid, Problem::disabled);
    reg.committed.erase(props);
    reg.committed[server][L""] = stringValue(L"Foreign.dll");
    reject(reg, a, sid, Problem::conflict);
    reg.committed.erase(server);

    auto original = reg.committed;
    faults(reg, sid);
    assert(reg.run(a, sid) == Outcome::install);
    assert(reg.get(fx, sfx) == stringValue(clsid));
    assert(reg.get(fx, modes) == modeList());
    assert(reg.get(server, L"") == stringValue(dll));
    assert(reg.get(engine, L"Flags") == number(15));
    assert(reg.get(record(a), L"UserSid") == stringValue(sid));
    auto installed = reg.committed;
    auto suppliedModes = reg.get(fx, modes);
    assert(suppliedModes.type == 7 && suppliedModes.bytes.size() == 79 * sizeof(wchar_t));
    assert(reg.run(a, sid) == Outcome::install && reg.committed == installed);
    reject(reg, a, other, Problem::account);
    faults(reg, L"");
    reg.committed[fx].erase(sfx);
    assert(reg.run(a, sid) == Outcome::install && reg.committed == installed);
    assert(reg.run(b, other) == Outcome::install);
    assert(reg.run(a, L"") == Outcome::remove);
    assert(reg.exists(server) && reg.exists(engine));
    assert(reg.run(b, L"") == Outcome::last);
    assert(reg.committed == original);
    assert(reg.run(a, L"") == Outcome::absent && reg.committed == original);

    reg.committed = installed;
    reg.committed[String(capture) + L"\\Unknown"][L"Other"] = number(123);
    reg.committed[record(b)][L"Other"] = number(200);
    assert(reg.run(a, L"") == Outcome::last);
    assert(!reg.exists(server) && !reg.exists(engine));
    assert(reg.get(String(capture) + L"\\Unknown", L"Other") == number(123));
    assert(reg.get(record(b), L"Other") == number(200));

    reg.committed = installed;
    reg.committed[server][L""] = stringValue(L"foreign.dll");
    auto changedServer = reg.committed.at(server);
    reject(reg, b, sid, Problem::conflict);
    reg.run(a, L"");
    assert(reg.committed.at(server) == changedServer && !reg.exists(record(a)));

    reg.committed = installed;
    reg.committed.erase(endpoint(a));
    reg.committed.erase(fx);
    assert(reg.run(a, L"") == Outcome::last);
    assert(!reg.exists(server) && !reg.exists(engine) && !reg.exists(record(a)));
    reg.committed = original;

    reg.run(a, sid);
    reg.committed[fx][sfx] = stringValue(L"new OEM");
    reg.committed[fx][modes] = stringValue(L"new modes");
    reg.committed[engine][L"Other"] = number(42);
    reject(reg, a, sid, Problem::occupied);
    assert(reg.run(a, L"") == Outcome::last);
    assert(reg.get(fx, sfx) == stringValue(L"new OEM"));
    assert(reg.get(fx, modes) == stringValue(L"new modes"));
    assert(reg.get(engine, L"Other") == number(42));
    std::puts("PASS: capture-only registration, SID isolation, coexistence, rollback and last-mic removal");
}
