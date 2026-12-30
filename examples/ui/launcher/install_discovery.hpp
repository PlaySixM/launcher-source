#pragma once
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <filesystem>
#include <set>
#include <istream>
#include <string>
#include <vector>

// The discovery worker only enumerates local folders. It never follows shortcuts,
// junctions, offline cloud files, or a program named by an install record.
namespace sixm::launcher::discovery {
namespace fs = std::filesystem;
struct Less {
    bool operator()(const fs::path& a, const fs::path& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; }
};
inline bool regular(const fs::path& file) {
    const auto a = GetFileAttributesW(file.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE));
}
// The programs of the other ports SixM prepares (host_catalog.hpp, other_port), by where they are in the port's folder. Not here:
// the ones with LarpCity's bin/larp.exe, found as LarpCity and told apart by the catalogue.
inline constexpr const wchar_t* kPortFiles[] = {
    L"native/coroq-engine.exe", L"native/bogdy-engine.exe", L"native/kelvaroq-engine.exe", L"native/indica-engine.exe", L"bin/pegasus.exe",
    L"revive-runtime.exe", L"bin/vespera.exe", L"tequila.exe", L"runner/bin/larp.exe", L"bin/clancy.exe", L"bin/Thanos Larp.exe", L"bandaid.exe",
    L"bin/bandaid.exe", L"whiskey.exe", L"DukkanGamesEngine.exe", L"victory.exe", L"victory-amd.exe", L"port-gellhorn.exe", L"darner.exe",
    L"runtime/bin/hustler_game.dll", L"bin/beer.exe", L"Hyperport.exe", L"leonida.exe", L"suspect-classic.exe", L"RYUKI.exe",
    L"HustlerAMD.exe", L"bin/hustler_game.dll", L"arc-cointosser/bin/hustler_game.dll", L"release-manifest.json"};
inline bool port_folder(const fs::path& d) {
    for (const auto* rel : kPortFiles)
        if (regular(d / rel) && (wcscmp(rel, L"release-manifest.json") || regular(d / L"larp-launcher.exe"))) return true;
    return false;
}
// The port's folder for a file found in a scan, or empty.
inline fs::path port_root(const fs::path& file) {
    for (const auto* rel : kPortFiles) {
        fs::path root = file, part(rel);
        bool same = true;
        for (; same && !part.empty(); part = part.parent_path(), root = root.parent_path())
            same = !_wcsicmp(root.filename().c_str(), part.filename().c_str());
        if (same && port_folder(root)) return root;
    }
    return {};
}
inline bool safe(const fs::path& p) {
    if (!p.is_absolute() || p.root_name().native().size() != 2 ||
        GetDriveTypeW(p.root_path().c_str()) != DRIVE_FIXED) return false;
    auto part = p.root_path();
    for (const auto& name : p.relative_path()) {
        if (name == L"..") return false;
        part /= name;
        const auto a = GetFileAttributesW(part.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY) ||
            (a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE))) return false;
    }
    return true;
}
inline void install_records(std::vector<fs::path>& roots) {
    const auto value = [](HKEY hive, const std::wstring& key, const wchar_t* name, DWORD view) {
        wchar_t data[1024]{};
        DWORD size = sizeof data;
        return RegGetValueW(hive, key.c_str(), name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | view,
                            nullptr, data, &size) == ERROR_SUCCESS ? std::wstring(data) : std::wstring();
    };
    for (HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        for (DWORD view : {DWORD(RRF_SUBKEY_WOW6464KEY), DWORD(RRF_SUBKEY_WOW6432KEY)}) {
            const std::wstring base = L"Software\\Microsoft\\Windows\\CurrentVersion\\";
            for (const auto* exe : {L"vodka-continued.exe", L"vodka.exe", L"larp.exe", L"game_scarlett_master.exe"}) {
                auto path = value(hive, base + L"App Paths\\" + exe, nullptr, view);
                if (path.size() > 2 && path.front() == L'"' && path.back() == L'"') path = path.substr(1,path.size()-2);
                const auto folder = fs::path(path).parent_path();
                if (safe(folder)) roots.push_back(folder.filename() == L"bin" ? folder.parent_path() : folder);
            }
            const auto key = base + L"Uninstall";
            HKEY k{};
            if (RegOpenKeyExW(hive, key.c_str(), 0, KEY_ENUMERATE_SUB_KEYS |
                (view == RRF_SUBKEY_WOW6464KEY ? KEY_WOW64_64KEY : KEY_WOW64_32KEY), &k) != ERROR_SUCCESS) continue;
            for (DWORD i=0; i<1024; ++i) {
                wchar_t name[256]{};
                DWORD len=256;
                if (RegEnumKeyExW(k,i,name,&len,nullptr,nullptr,nullptr,nullptr) != ERROR_SUCCESS) break;
                const auto sub = key + L"\\" + name;
                auto label = value(hive,sub,L"DisplayName",view);
                CharLowerBuffW(label.data(),static_cast<DWORD>(label.size()));
                if (label.find(L"vodka")==std::wstring::npos && label.find(L"larpcity")==std::wstring::npos &&
                    label.find(L"grand theft auto vi")==std::wstring::npos) continue;
                const fs::path folder(value(hive,sub,L"InstallLocation",view));
                if (safe(folder)) roots.push_back(folder);
            }
            RegCloseKey(k);
        }
    }
}

// Keep a partial marker between blocks so a directory full of different
// versions can be inspected without buffering an entire executable.
inline std::string build_id(std::istream& in) {
    static const std::string tag = "VODKA-BUILD-ID:";
    const auto width = tag.size() + 28;
    std::string bytes, commit;
    char block[64 * 1024];
    bytes.reserve(sizeof block + width);
    while (in.read(block, sizeof block) || in.gcount()) {
        bytes.append(block, static_cast<size_t>(in.gcount()));
        for (auto at = bytes.find(tag); at != std::string::npos; at = bytes.find(tag, at + tag.size())) {
            if (bytes.size() - at < width) break;
            const auto start = at + tag.size();
            const auto id = bytes.substr(start, 12);
            if (id.find_first_not_of("0123456789abcdef") != std::string::npos || bytes[start+12] != '-' ||
                bytes.substr(start+13, 14).find_first_not_of("0123456789") != std::string::npos ||
                bytes[start+27] != ';') continue;
            if (!commit.empty() && id != commit) return {};
            commit = id;
        }
        if (bytes.size() >= width) bytes.erase(0, bytes.size() - width + 1);
    }
    return in.bad() ? std::string() : commit;
}

struct Matches {
    std::vector<fs::path> vodka, larp, games, archives, ports;
    bool limited = false;
};
inline Matches scan(const std::vector<fs::path>& roots, bool deep, const std::vector<fs::path>& excluded = {}) {
    using Clock = std::chrono::steady_clock;
    const auto stop = Clock::now()+std::chrono::milliseconds(deep ? 6500 : 2200);
    const unsigned maxDirs=deep ? 16000 : 4500;
    const unsigned maxEntries=deep ? 240000 : 70000;
    Matches m;
    std::set<fs::path,Less> seen, skip;
    for (const auto& p:excluded) if (!p.empty()) skip.insert(p.lexically_normal());
    std::deque<std::pair<fs::path,int>> quick,other;
    auto enqueue=[&](const fs::path& p, int depth, bool preferred) {
        if (p.native().size()>960 || skip.count(p) || !seen.insert(p).second) return;
        (preferred ? quick : other).emplace_back(p,depth);
    };
    for (const auto& p:roots) if (safe(p)) enqueue(p.lexically_normal(),0,true);
    unsigned dirs=0,entries=0;
    while (!quick.empty() || !other.empty()) {
        if (++dirs>maxDirs || entries>=maxEntries || Clock::now()>=stop) {m.limited=true;break;}
        auto& next=quick.empty()?other:quick;
        auto [path,depth]=std::move(next.front());
        next.pop_front();
        WIN32_FIND_DATAW f{};
        const HANDLE h=FindFirstFileExW((path / L"*").c_str(),FindExInfoBasic,&f,FindExSearchNameMatch,nullptr,0);
        if(h==INVALID_HANDLE_VALUE) continue;
        do {
            if (++entries>maxEntries || ((entries%128)==0 && Clock::now()>=stop)) {m.limited=true;break;}
            if (f.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_SYSTEM)) continue;
            std::wstring n(f.cFileName);
            CharLowerBuffW(n.data(),static_cast<DWORD>(n.size()));
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                // Once for a folder that holds both programs (Vodka Continued installed over VODKA).
                if ((n==L"vodka.exe" || n==L"vodka-continued.exe") && m.vodka.size()<32 &&
                    std::find(m.vodka.begin(),m.vodka.end(),path)==m.vodka.end()) m.vodka.push_back(path);
                if (n==L"larp.exe" && !_wcsicmp(path.filename().c_str(),L"bin") && port_root(path/f.cFileName).empty() &&
                    !port_folder(path.parent_path()) && !regular(path.parent_path().parent_path() / L"RYUKI.exe") && m.larp.size()<32)
                    m.larp.push_back(path.parent_path());
                if (m.ports.size()<32 && (n.ends_with(L".exe") || n==L"hustler_game.dll" || n==L"release-manifest.json")) {
                    const auto root=port_root(path/f.cFileName);
                    if (!root.empty() && std::find(m.ports.begin(),m.ports.end(),root)==m.ports.end()) m.ports.push_back(root);
                }
                if (n==L"game_scarlett_master.exe" && m.games.size()<24) m.games.push_back(path);
                if (n.find(L"larp-v")==0 && n.ends_with(L"-full.zip") && m.archives.size()<32)
                    m.archives.push_back(path/f.cFileName);
                continue;
            }
            if (depth >= (deep?7:4) || n.empty() || n.front()==L'.' || n.front()==L'$' || n==L"windows" ||
                n==L"users" || n==L"programdata" || n==L"appdata" || n==L"windowsapps" || n==L"sixm" ||
                n==L"node_modules" || n==L"cache" || n==L"logs" || n==L"build" || n==L"diagnostics" ||
                n==L"ui_host" || n==L"saves" || n==L"temp" || n==L"venv" || n==L"packages" || n==L"winsxs") continue;
            const bool preferred=n==L"bin" || n==L"content" || n==L"common" || n==L"steamapps" ||
                n.find(L"game")!=std::wstring::npos || n.find(L"larp")!=std::wstring::npos ||
                n.find(L"vodka")!=std::wstring::npos || n.find(L"gta")!=std::wstring::npos ||
                n.find(L"grand theft")!=std::wstring::npos || n.find(L"port")!=std::wstring::npos;
            if (seen.size()<maxDirs*3u || preferred) enqueue(path/f.cFileName,depth+1,preferred);
        } while (FindNextFileW(h,&f));
        FindClose(h);
    }
    return m;
}
} // namespace sixm::launcher::discovery
