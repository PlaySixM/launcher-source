#pragma once
// Installations: the player chose a folder beside the right one (LarpCity's bin, the folder around the game, the other
// program's folder, a folder that holds only the ZIP). Names the right folder when there is exactly one, so the page can
// offer it; nothing is changed without the player's click. Reads names only, two folders down at most, and follows no
// shortcut or junction. The search runs on its own thread, once for each folder the player chooses, for a second at most;
// until it answers, and on network folders, the page only says which folder to choose. tests/folder_hint_test.cpp.
#include "install_discovery.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <utility>

namespace sixm::launcher::folders {
namespace fs = std::filesystem;

struct Hint {
    std::string text;  // empty: nothing to say
    fs::path path;     // the folder to offer, or empty
};

inline bool is_game(const fs::path& d) { return discovery::regular(d / L"game_scarlett_master.exe"); }
inline bool is_larp(const fs::path& d) { return discovery::regular(d / L"bin" / L"larp.exe"); }
inline bool is_vodka(const fs::path& d) { return discovery::regular(d / L"vodka.exe") || discovery::regular(d / L"vodka-continued.exe"); }

// `kind`: "game", or the host of the installation. Other hosts than these have no known layout: no hint.
inline bool known(const std::string& kind) { return kind == "game" || kind == "larp" || kind == "larp-amd" || kind == "vodka" || kind == "other-port"; }
inline bool matches(const std::string& kind, const fs::path& d) {
    return kind == "game" ? is_game(d) : kind == "vodka" ? is_vodka(d) : kind == "other-port" ? discovery::port_folder(d) : is_larp(d);
}

inline std::string wanted(const std::string& kind) {
    return kind == "game" ? "the folder with game_scarlett_master.exe"
         : kind == "vodka" ? "the folder with vodka.exe or vodka-continued.exe"
         : kind == "other-port" ? "the folder of your port, the one with its launcher in it" : "the folder that contains bin\\larp.exe";
}
inline Hint plain(const std::string& kind) { return {"Choose " + wanted(kind) + ".", {}}; }

// A share or a mapped network drive can take seconds for each folder: it is never searched.
inline bool searchable(const fs::path& chosen, UINT (WINAPI* drive_type)(LPCWSTR) = GetDriveTypeW) {
    const auto& name = chosen.native();
    if (name.size() < 3 || name[1] != L':') return false;  // a share, a device path or a relative path
    const UINT type = drive_type(chosen.root_path().c_str());
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
}

// `stop`: true when the time is up. Asked before every folder and every name.
using Stop = std::function<bool()>;
inline std::vector<fs::path> children(const fs::path& d, std::size_t most, const Stop& stop) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && out.size() < most && !stop(); it.increment(ec)) {
        const auto a = GetFileAttributesW(it->path().c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)))
            out.push_back(it->path());
    }
    return out;
}

inline bool release_zip(const fs::path& d, const Stop& stop) {
    std::error_code ec;
    int seen = 0;
    for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && seen < 500 && !stop(); it.increment(ec), ++seen) {
        std::wstring name = it->path().filename().wstring();
        CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
        if (name.size() > 4 && name.ends_with(L".zip") && (name.starts_with(L"larp") || name.starts_with(L"vodka"))) return true;
    }
    return false;
}

// SixM's own prepared copy (<...>\SixM\Launcher\hosts\<installation>\...). The page shows it after Prepare, so a copy that
// lost its program (an antivirus, a stopped Prepare) sent players looking for larp.exe in there (2026-12-30 report).
inline bool own_copy(const fs::path& d) {
    int step = 0;
    for (const auto& part : d) {
        const auto name = part.wstring();
        const wchar_t* next = step == 0 ? L"SixM" : step == 1 ? L"Launcher" : L"hosts";
        if (_wcsicmp(name.c_str(), next) == 0) { if (++step == 3) return true; }
        else step = _wcsicmp(name.c_str(), L"SixM") == 0 ? 1 : 0;
    }
    return false;
}
// The source download of a port's release page: it holds code and no program.
inline bool source_code(const fs::path& d) { return discovery::regular(d / L"Cargo.toml") || discovery::regular(d / L"CMakeLists.txt"); }

// The search. Not on the UI thread. Out of time: the plain text, whatever was found so far.
inline Hint search(const std::string& kind, const fs::path& chosen, const Stop& stop) {
    std::error_code ec;
    if (!known(kind) || chosen.empty() || !fs::is_directory(chosen, ec) || matches(kind, chosen)) return {};
    if (stop()) return plain(kind);  // a disk that had to wake up first
    const std::string right = wanted(kind);
    // Inside the right folder (LarpCity's bin), one or two levels down.
    fs::path up = chosen.has_filename() ? chosen : chosen.parent_path();
    for (int i = 0; i < 2 && up.has_relative_path(); ++i) {
        up = up.parent_path();
        if (up.has_relative_path() && matches(kind, up)) return {"This is one folder too deep. Choose " + right + ".", up};
    }
    // Around it: exactly one match, or the player has to choose.
    std::vector<fs::path> found;
    if (chosen.has_relative_path()) {
        for (const auto& a : children(chosen, 200, stop)) {
            if (stop()) break;
            if (matches(kind, a)) { found.push_back(a); continue; }
            for (const auto& b : children(a, 60, stop))
                if (matches(kind, b)) found.push_back(b);
        }
    }
    if (stop()) return plain(kind);  // before "exactly one": the rest was not looked at
    if (found.size() == 1) return {"The files are one step further in. Choose " + right + ".", found.front()};
    if (found.size() > 1) return {"This folder holds more than one copy. Choose " + right + ".", {}};
    if (kind == "game" && (is_vodka(chosen) || is_larp(chosen) || is_larp(chosen.parent_path())))
        return {"This is your host folder. The game folder is the one with game_scarlett_master.exe.", {}};
    if (kind != "game" && is_game(chosen)) return {"This is the game folder. The host folder is " + right + ".", {}};
    if (kind != "game" && own_copy(chosen))
        return {"This is SixM's own copy and it is incomplete. Choose the folder you unzipped your port into, then press Prepare again.", {}};
    if (kind != "game" && source_code(chosen))
        return {"This is the port's source code, it can't be started. Download the ready-made release (not the source) and choose its folder.", {}};
    if (kind != "game" && release_zip(chosen, stop)) return {"Only the ZIP is here. Extract it (right-click > Extract All), then choose " + right + ".", {}};
    return plain(kind);
}

// What the page shows for each chosen folder. UI thread only; it never searches itself. `slot` is one folder field of one
// installation. `start` is called once for each choice, with a ticket; the answer comes back through finish(), and one for
// an older choice is dropped.
class Hints {
public:
    using Start = std::function<void(std::uint64_t ticket)>;
    // `right`: the last look at the folder (folder_checks.hpp) found the right files; the player may have extracted the
    // ZIP here since the search.
    Hint get(const std::string& slot, const std::string& kind, const fs::path& chosen, bool right, const Start& start) {
        if (!known(kind) || chosen.empty() || right) { slots_.erase(slot); return {}; }
        auto& s = slots_[slot];
        if (s.ticket == 0 || s.kind != kind || s.chosen != chosen) {
            s = {kind, chosen, ++last_, plain(kind)};
            if (searchable(chosen)) start(s.ticket);
        }
        return s.hint;
    }
    // False when the player has chosen another folder since, or there is nothing new to show.
    bool finish(const std::string& slot, std::uint64_t ticket, Hint hint) {
        const auto it = slots_.find(slot);
        if (it == slots_.end() || it->second.ticket != ticket) return false;
        if (hint.text == it->second.hint.text && hint.path == it->second.hint.path) return false;
        it->second.hint = std::move(hint);
        return true;
    }
    void forget(const std::string& slot) { slots_.erase(slot); }  // Browse: search again, also for the same folder
    void forget_all() { slots_.clear(); }                         // Detect

private:
    struct Slot {
        std::string kind;
        fs::path chosen;
        std::uint64_t ticket = 0;
        Hint hint;
    };
    std::map<std::string, Slot> slots_;
    std::uint64_t last_ = 0;
};

}  // namespace sixm::launcher::folders
