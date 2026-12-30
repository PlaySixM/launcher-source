// SixM launcher 0.2.41: which graphics card SixM's own prepared host copy runs on.
//
// Mechanism (reviewed 2026-12-16 against skuza-oss/vodka main):
//  * VODKA/LarpCity pick their D3D12 device themselves (crates/larp-gpu/src/host.rs select_device): adapters in
//    Windows' high-performance order (IDXGIFactory6::EnumAdapterByGpuPreference(HIGH_PERFORMANCE)), software and
//    WARP dropped, then the first dedicated card that passes their checks. There is no LARP_* variable or setting
//    that names an adapter, so nothing can be passed through launch-env.json.
//  * VODKA's own launcher ("PC Setup", launcher/src-tauri/src/platform/windows/checks.rs set_gpu_pref_high) sets
//    HKCU\Software\Microsoft\DirectX\UserGpuPreferences, value name = full path of vodka.exe, REG_SZ
//    "GpuPreference=2;" followed by the other fields already there. That only covers its own vodka.exe, never
//    SixM's copy at <profile>\hosts\<install>\Larp\bin\vodka.exe, so SixM writes the same value for its copy.
//  * A per-app "specific GPU" value format is not documented anywhere we could confirm, so it is not written.
//    On a PC with two dedicated cards, "High performance" means the card Windows ranks first; picking the other
//    card tells the player how to make Windows rank it first, and the game log shows the card actually used.
//
// Everything here except list_adapters() and WindowsPrefStore is pure and covered by tests/gpu_choice_test.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace sixm_launcher::gpu {

struct Gpu {
    std::string name;
    std::uint32_t vendor = 0, device = 0, subsys = 0, flags = 0; // DXGI_ADAPTER_DESC1
    std::uint64_t vram = 0;                                        // DedicatedVideoMemory, bytes
    std::uint64_t luid = 0;                                        // changes every boot: never stored
    int high_rank = -1; // position in Windows' high-performance order (-1: not reported)
    std::string id;     // stable across boots: "10de-2702-470219da", "-2" for a second identical card
};

inline constexpr std::uint32_t kSoftwareFlag = 2; // DXGI_ADAPTER_FLAG_SOFTWARE
inline constexpr char kAutomatic[] = "auto";
inline constexpr char kLogMarker[] = "host device: selected hardware adapter";

/// Microsoft Basic Render Driver, WARP and anything flagged software: never a choice.
inline bool software(const Gpu& g) { return (g.flags & kSoftwareFlag) != 0 || g.vendor == 0x1414; }

inline std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/// Integrated (shares system memory): Intel graphics other than Arc, AMD's unnamed "Radeon(TM) Graphics" APUs,
/// and anything with under 2 GiB of its own memory.
inline bool integrated(const Gpu& g) {
    const auto n = lower(g.name);
    if (g.vram < (2ull << 30)) return true;
    if (g.vendor == 0x8086 && n.find("arc") == std::string::npos) return true;
    if (g.vendor == 0x1002 && (n == "amd radeon(tm) graphics" || n == "amd radeon graphics")) return true;
    return false;
}

inline const char* vendor_name(std::uint32_t v) {
    return v == 0x10de ? "nvidia" : v == 0x1002 ? "amd" : v == 0x8086 ? "intel" : "other";
}

/// The cards a player can choose: software adapters dropped, one entry per LUID, in Windows' high-performance
/// order (cards without a rank keep their enumeration order after the ranked ones), each with a stable id.
inline std::vector<Gpu> usable(std::vector<Gpu> all) {
    std::vector<Gpu> out;
    for (auto& g : all) {
        if (software(g)) continue;
        if (g.luid && std::any_of(out.begin(), out.end(), [&](const Gpu& o) { return o.luid == g.luid; })) continue;
        out.push_back(std::move(g));
    }
    std::stable_sort(out.begin(), out.end(), [](const Gpu& a, const Gpu& b) {
        if ((a.high_rank < 0) != (b.high_rank < 0)) return a.high_rank >= 0;
        return a.high_rank >= 0 && a.high_rank < b.high_rank;
    });
    std::map<std::string, int> seen;
    for (auto& g : out) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%04x-%04x-%08x", g.vendor & 0xffff, g.device & 0xffff, g.subsys);
        const int n = ++seen[buf];
        g.id = n == 1 ? std::string(buf) : std::string(buf) + "-" + std::to_string(n);
    }
    return out;
}

inline const Gpu* find(const std::vector<Gpu>& gpus, const std::string& id) {
    for (const auto& g : gpus) if (g.id == id) return &g;
    return nullptr;
}

/// What a Larp-family host takes by itself: the first dedicated card in Windows' high-performance order, else the
/// first card. `gpus` as returned by usable().
inline const Gpu* host_pick(const std::vector<Gpu>& gpus) {
    for (const auto& g : gpus) if (!integrated(g)) return &g;
    return gpus.empty() ? nullptr : &gpus.front();
}

/// With more than one dedicated card: the one with the most memory (a suggestion only). "" otherwise.
inline std::string suggested(const std::vector<Gpu>& gpus) {
    const Gpu* best = nullptr;
    int discrete = 0;
    for (const auto& g : gpus) {
        if (integrated(g)) continue;
        ++discrete;
        if (!best || g.vram > best->vram) best = &g;
    }
    return discrete > 1 && best ? best->id : std::string();
}

struct Plan {
    int preference = 0;  // the GpuPreference SixM writes: 0 none (value removed), 1 power saving, 2 high performance
    bool exact = false;  // the host will take the chosen card with this preference, as far as Windows reports
    bool missing = false; // the saved card is not in this PC now
    std::string expected; // the card the host should take
    std::string note;
};

inline Plan plan_for(const std::vector<Gpu>& gpus, const std::string& choice) {
    Plan p;
    const Gpu* first = host_pick(gpus);
    if (choice.empty() || choice == kAutomatic) {
        p.exact = true;
        if (first) p.expected = first->name;
        p.note = "Windows decides. The game takes the first dedicated card in Windows' high-performance order" +
                 (first ? ": " + first->name + "." : std::string("."));
        return p;
    }
    const Gpu* chosen = find(gpus, choice);
    if (!chosen) {
        p.missing = true;
        if (first) p.expected = first->name;
        p.note = "The card you chose is not in this PC any more. Automatic is used until you choose again.";
        return p;
    }
    p.expected = chosen->name;
    if (integrated(*chosen)) {
        p.preference = 1;
        p.exact = first == chosen;
        if (!p.exact)
            p.note = "Windows is asked for the power-saving card, but the game prefers a dedicated card and may still use " +
                     (first ? first->name : std::string("it")) + ".";
        return p;
    }
    p.preference = 2;
    p.exact = first == chosen;
    if (!p.exact)
        p.note = "Windows ranks " + (first ? first->name : std::string("another card")) +
                 " as its high-performance card. To run on " + chosen->name +
                 ", make it the default high-performance GPU in Windows Settings > System > Display > Graphics, "
                 "then reopen this page.";
    return p;
}

// ---- the registry value ---------------------------------------------------------------------------------------
/// The value data with GpuPreference set to `preference` (first, like VODKA's launcher writes it) and every other
/// field kept in order. preference 0 removes the field; "" means nothing is left and the value can be deleted.
inline std::string with_preference(const std::string& current, int preference) {
    std::string out = preference > 0 ? "GpuPreference=" + std::to_string(preference) + ";" : std::string();
    std::size_t start = 0;
    while (start <= current.size()) {
        auto end = current.find(';', start);
        if (end == std::string::npos) end = current.size();
        std::string field = current.substr(start, end - start);
        const auto eq = field.find('=');
        std::string key = lower(field.substr(0, eq));
        key.erase(0, key.find_first_not_of(" \t"));
        if (const auto last = key.find_last_not_of(" \t"); last != std::string::npos) key.erase(last + 1);
        const bool blank = field.find_first_not_of(" \t\r\n") == std::string::npos;
        if (!blank && !(eq != std::string::npos && key == "gpupreference")) out += field + ";";
        start = end + 1;
    }
    return out;
}

/// The GpuPreference in a value, or 0.
inline int preference_in(const std::string& value) {
    std::size_t start = 0;
    while (start < value.size()) {
        auto end = value.find(';', start);
        if (end == std::string::npos) end = value.size();
        const std::string field = value.substr(start, end - start);
        if (const auto eq = field.find('='); eq != std::string::npos && lower(field.substr(0, eq)) == "gpupreference") {
            const std::string v = field.substr(eq + 1);
            return v == "1" ? 1 : v == "2" ? 2 : 0;
        }
        start = end + 1;
    }
    return 0;
}

/// The value name Windows matches for an executable: an absolute, normalised path with backslashes, without the
/// \\?\ prefix, drive letter in upper case. "" for anything that is not an absolute path to an .exe.
inline std::wstring exe_value_name(const std::filesystem::path& exe) {
    std::wstring s = exe.wstring();
    if (s.rfind(L"\\\\?\\", 0) == 0 && s.rfind(L"\\\\?\\UNC\\", 0) != 0) s.erase(0, 4);
    for (auto& c : s) if (c == L'/') c = L'\\';
    std::filesystem::path p(s);
    if (!p.is_absolute() || !p.has_filename()) return {};
    p = p.lexically_normal();
    std::wstring out = p.wstring();
    if (out.size() < 5 || _wcsicmp(out.c_str() + out.size() - 4, L".exe") != 0) return {};
    if (out.size() > 1 && out[1] == L':') out[0] = static_cast<wchar_t>(std::towupper(out[0]));
    return out;
}

// ---- where the values live ------------------------------------------------------------------------------------
/// HKCU\Software\Microsoft\DirectX\UserGpuPreferences, one REG_SZ per executable. Abstract so tests never touch it.
struct PrefStore {
    virtual ~PrefStore() = default;
    /// false on an error; `value` empty when the executable has no value.
    virtual bool read(const std::wstring& exe, std::optional<std::string>& value, std::string& error) = 0;
    virtual bool write(const std::wstring& exe, const std::string& value, std::string& error) = 0;
    virtual bool erase(const std::wstring& exe, std::string& error) = 0;
};

struct MemoryPrefStore final : PrefStore {
    struct Less {
        bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; }
    };
    std::map<std::wstring, std::string, Less> values;
    int writes = 0;
    bool read(const std::wstring& exe, std::optional<std::string>& value, std::string&) override {
        const auto it = values.find(exe);
        value = it == values.end() ? std::nullopt : std::optional<std::string>(it->second);
        return true;
    }
    bool write(const std::wstring& exe, const std::string& value, std::string&) override { values[exe] = value; ++writes; return true; }
    bool erase(const std::wstring& exe, std::string&) override { values.erase(exe); ++writes; return true; }
};

/// Sets (1, 2) or removes (0) the GpuPreference field of one executable's value; other fields are kept, and a
/// value left empty is deleted. Nothing is written when the value already says this.
inline bool set_preference(PrefStore& store, const std::wstring& exe, int preference, std::string& error) {
    if (exe.empty()) return error = "No program to set the graphics card for.", false;
    std::optional<std::string> current;
    if (!store.read(exe, current, error)) return false;
    if (!current && preference == 0) return true;
    const std::string next = with_preference(current.value_or(""), preference);
    if (current && *current == next) return true;
    if (next.empty()) return store.erase(exe, error);
    return store.write(exe, next, error);
}

/// Applies a choice to the copy's program, and removes SixM's GpuPreference from the program it last set it for
/// when that path changed. `last` is what SixM set it for (empty: nothing); it becomes `exe` or empty.
inline bool apply(PrefStore& store, const std::wstring& exe, int preference, std::wstring& last, std::string& error) {
    if (!last.empty() && _wcsicmp(last.c_str(), exe.c_str()) != 0) {
        if (!set_preference(store, last, 0, error)) return false;
        last.clear();
    }
    if (preference == 0 && last.empty()) return true; // never remove a value the player set themselves
    if (!set_preference(store, exe, preference, error)) return false;
    last = preference ? exe : std::wstring();
    return true;
}

// ---- what the game used ---------------------------------------------------------------------------------------
struct Used {
    std::string name, vendor; // vendor as logged ("0x10de")
    std::uint64_t vram_mib = 0;
};
/// The last "host device: selected hardware adapter name=\"…\" vendor=0x10de … vram_mib=…" line of a VODKA or
/// LarpCity log (tracing, NO_COLOR), or nothing.
inline std::optional<Used> used_from_log(const std::string& text) {
    const auto at = text.rfind(kLogMarker);
    if (at == std::string::npos) return std::nullopt;
    auto eol = text.find('\n', at);
    const std::string line = text.substr(at, eol == std::string::npos ? std::string::npos : eol - at);
    Used u;
    if (const auto n = line.find("name=\""); n != std::string::npos) {
        std::string name;
        for (auto i = n + 6; i < line.size() && line[i] != '"'; ++i) {
            if (line[i] == '\\' && i + 1 < line.size()) ++i;
            name += line[i];
        }
        u.name = name.substr(0, 128);
    }
    const auto field = [&](const char* key) {
        const auto k = line.find(key);
        if (k == std::string::npos) return std::string();
        auto v = k + std::char_traits<char>::length(key);
        auto e = line.find_first_of(" \r\t", v);
        return line.substr(v, e == std::string::npos ? std::string::npos : e - v).substr(0, 18);
    };
    u.vendor = field(" vendor=");
    const auto mib = field(" vram_mib=");
    if (!mib.empty() && mib.find_first_not_of("0123456789") == std::string::npos && mib.size() < 12) u.vram_mib = std::stoull(mib);
    if (u.name.empty()) return std::nullopt;
    return u;
}

// ---- Windows (gpu_choice.cpp) ---------------------------------------------------------------------------------
/// Every adapter DXGI reports, with its high-performance rank; empty when DXGI is unavailable.
std::vector<Gpu> list_adapters();
/// The real HKCU store.
std::unique_ptr<PrefStore> windows_store();

} // namespace sixm_launcher::gpu
