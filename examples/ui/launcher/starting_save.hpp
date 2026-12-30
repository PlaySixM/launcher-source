#pragma once
// Starting save (Installations > Starting save): a community save at the start of chapter 1, 2 or 3, so a new
// player does not begin the story from the first mission. It goes into SixM's prepared copy only, never the player's
// own host folder: <prepared>\Larp\data\7952987A (LARP_DATA_DIR\7952987A on LarpCity, larp-amd and VODKA alike).
//   * saves\0009000000000001\00000000-0000-0000-0000-00007952987a\: every Player~ and SARC container is replaced (a
//     merge would keep a newer container of the player's, or one the chapter save lacks); SettingsProfileSettings~
//     (the player's in-game settings) stays.
//   * storage\: the GA<n>_<n> files (the phone's photos, part of the save) are replaced; settings\settings.xml (the
//     player's graphics) and the cloud folders stay.
// The player's saves and storage are copied first to <profile>\save-backups\<id>\<time>, and Restore puts the newest back.
// The ZIPs are downloaded from SixM's own server on demand and checked against the SHA-256 below before use.
// std::filesystem only, no Windows calls: tests/starting_save_test.cpp.
#include "service.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace sixm::launcher::starting_save {

struct Save {
    const char* id;      // chapter-1 ...
    const char* label;   // what the player picks
    const char* detail;  // where in the story it starts
    const char* url;     // where this distribution keeps it
    const char* sha256;  // of the ZIP, lower case
    std::uint64_t size;
};
inline const std::vector<Save>& saves() {
    static const std::vector<Save> list = {SERVICE_STARTING_SAVES}; // service.json starting_saves
    return list;
}
inline const Save* find(std::string_view id) {
    for (const auto& s : saves())
        if (id == s.id) return &s;
    return nullptr;
}

inline constexpr std::string_view kSlot = "saves/0009000000000001/00000000-0000-0000-0000-00007952987a/";

inline bool digits(std::string_view s) {
    return !s.empty() && s.size() <= 10 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
inline bool hex16(std::string_view s) {
    return s.size() == 16 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
// A save container's folder: Player~<16 hex> or SARC<4 digits>~<16 hex>.
inline bool container(std::string_view name) {
    const auto tilde = name.find('~');
    if (tilde == std::string_view::npos || !hex16(name.substr(tilde + 1))) return false;
    const auto head = name.substr(0, tilde);
    return head == "Player" || (head.size() == 8 && head.substr(0, 4) == "SARC" && digits(head.substr(4)));
}
// The containers SixM replaces in the player's slot: the save's own (and a half-written "*.new" left by the game).
inline bool replaced_container(std::string_view name) {
    std::string_view base = name;
    if (base.size() > 4 && base.substr(base.size() - 4) == ".new") base.remove_suffix(4);
    return base.rfind("Player~", 0) == 0 || base.rfind("SARC", 0) == 0;
}
// Does the prepared copy hold a story save? Without one a server drops the player into the first mission. Names and file
// sizes only; no save file is opened. `no` only when it is certain: the game has written its containers (the player's
// settings or profile) and none of them is a story save. A folder that cannot be read, or a layout SixM does not know, is
// `unknown`, and so is a save made during the first mission (it looks like any other): neither stops a player. Not on the
// UI thread: `stop` (asked before every folder) ends it as `unknown`.
enum class Story { unknown, no, yes };
inline Story story(const std::filesystem::path& prepared_root, const std::function<bool()>& stop = [] { return false; }) {
    namespace fs = std::filesystem;
    const auto folders = [&stop](const fs::path& dir, std::vector<fs::path>& out) {
        if (stop()) return false;
        std::error_code ec;
        fs::directory_iterator it(dir, ec), end;
        for (; !ec && it != end; it.increment(ec))
            if (it->is_directory(ec) && !ec) out.push_back(it->path());
        return !ec;
    };
    bool known = false;
    std::vector<fs::path> slots, users, containers;
    if (!folders(prepared_root / L"Larp" / L"data" / L"7952987A" / L"saves", slots)) return Story::unknown;
    for (const auto& s : slots) if (!folders(s, users)) return Story::unknown;
    for (const auto& u : users) if (!folders(u, containers)) return Story::unknown;
    for (const auto& c : containers) {
        const std::u8string wide_name = c.filename().u8string();
        const std::string name(wide_name.begin(), wide_name.end());
        std::vector<fs::path> versions;
        if (!folders(c, versions)) return Story::unknown;
        for (const auto& v : versions) {
            std::error_code ec;
            if (const auto size = fs::file_size(v / L"manifest", ec); ec || size == 0) continue;
            if (name.rfind("SARC", 0) == 0) return Story::yes;
            known = known || name.rfind("Player~", 0) == 0 || name.rfind("SettingsProfileSettings~", 0) == 0;
        }
    }
    return known ? Story::no : Story::unknown;
}
// A storage file that belongs to the save: GA<digits>_<digits> (photos).
inline bool storage_photo(std::string_view name) {
    if (name.size() < 5 || name.substr(0, 2) != "GA") return false;
    const auto us = name.find('_');
    return us != std::string_view::npos && digits(name.substr(2, us - 2)) && digits(name.substr(us + 1));
}

enum class Entry { save, photo, skip, refuse };
// What a ZIP entry is. `save`: saves/.../<container>/v<n>/{0,1,manifest}; `photo`: storage/GA..; `skip`: kept as the
// player has it (storage/settings/settings.xml, empty cloud folders, folder entries); `refuse`: anything else, which
// refuses the whole ZIP.
inline Entry classify(std::string_view name) {
    if (name.empty() || name.find('\\') != std::string_view::npos || name.find("..") != std::string_view::npos || name.front() == '/' ||
        name.find(':') != std::string_view::npos)
        return Entry::refuse;
    if (name.back() == '/') return Entry::skip;
    if (name == "storage/settings/settings.xml") return Entry::skip;
    if (name.rfind("storage/", 0) == 0) {
        const auto rest = name.substr(8);
        return rest.find('/') == std::string_view::npos && storage_photo(rest) ? Entry::photo : Entry::refuse;
    }
    if (name.rfind(kSlot, 0) != 0) return Entry::refuse;
    auto rest = name.substr(kSlot.size());
    const auto a = rest.find('/');
    if (a == std::string_view::npos || !container(rest.substr(0, a))) return Entry::refuse;
    rest = rest.substr(a + 1);
    const auto b = rest.find('/');
    if (b == std::string_view::npos || rest.size() < 2 || rest[0] != 'v' || !digits(rest.substr(1, b - 1))) return Entry::refuse;
    const auto file = rest.substr(b + 1);
    return file == "0" || file == "1" || file == "manifest" ? Entry::save : Entry::refuse;
}

using Files = std::vector<std::pair<std::string, std::string>>;
// Checks a whole ZIP's files: at least a Player container and one SARC container, nothing refused.
inline bool check(const Files& files, std::string& why) {
    bool player = false, sarc = false;
    for (const auto& [name, body] : files) {
        const auto kind = classify(name);
        if (kind == Entry::refuse) return why = "the save contains a file SixM does not expect", false;
        if (kind == Entry::save) {
            const auto c = std::string_view(name).substr(kSlot.size());
            player = player || c.rfind("Player~", 0) == 0;
            sarc = sarc || c.rfind("SARC", 0) == 0;
        }
    }
    if (!player || !sarc) return why = "the save is incomplete", false;
    return true;
}

namespace fs = std::filesystem;
inline fs::path data_dir(const fs::path& prepared_root) { return prepared_root / L"Larp" / L"data" / L"7952987A"; }
// Backups live beside the prepared copies, not in one: Prepare may rebuild a copy, and the backups must outlast it.
// <profile>\hosts\<id> -> <profile>\save-backups\<id>.
inline fs::path backups_dir(const fs::path& prepared_root) {
    return prepared_root.parent_path().parent_path() / L"save-backups" / prepared_root.filename();
}
// Which starting save is in place ("chapter-2"), beside the backups.
inline fs::path marker_file(const fs::path& prepared_root) { return backups_dir(prepared_root) / L"current.txt"; }

// A backup folder name that sorts by time: 20261217-193512.
inline std::string backup_name(std::int64_t unix_seconds) {
    const std::time_t t = static_cast<std::time_t>(unix_seconds);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char out[32];
    std::snprintf(out, sizeof out, "%04d%02d%02d-%02d%02d%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    return out;
}
// The backups, newest first.
inline std::vector<fs::path> backups(const fs::path& prepared_root) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(backups_dir(prepared_root), ec))
        if (e.is_directory(ec) && e.path().filename().wstring().size() == 15) out.push_back(e.path());
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return a.filename() > b.filename(); });
    return out;
}

inline bool write_file(const fs::path& file, const std::string& body) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    return static_cast<bool>(out.flush());
}

// Copies the player's saves and storage to a new backup (keeping the newest `keep`). Returns the backup, or empty.
inline fs::path back_up(const fs::path& prepared_root, std::int64_t unix_seconds, std::string& why, std::size_t keep = 5) {
    std::error_code ec;
    const fs::path data = data_dir(prepared_root);
    fs::path dest = backups_dir(prepared_root) / backup_name(unix_seconds);
    for (int n = 1; fs::exists(dest, ec) && n < 10; ++n) dest = backups_dir(prepared_root) / backup_name(unix_seconds + n);
    fs::create_directories(dest, ec);
    if (ec) return why = "could not make a backup folder", fs::path();
    for (const wchar_t* part : {L"saves", L"storage"}) {
        if (!fs::exists(data / part, ec)) continue;
        fs::copy(data / part, dest / part, fs::copy_options::recursive, ec);
        if (ec) {
            fs::remove_all(dest, ec);
            return why = "could not back up your save", fs::path();
        }
    }
    const auto all = backups(prepared_root);
    for (std::size_t i = keep; i < all.size(); ++i) fs::remove_all(all[i], ec);
    return dest;
}

// Puts a checked save in place (check() first; back_up() first). The player's other containers and files stay.
inline bool install(const fs::path& prepared_root, const Files& files, std::string& why) {
    std::error_code ec;
    const fs::path data = data_dir(prepared_root);
    const fs::path slot = data / fs::path(std::string(kSlot));
    for (const auto& e : fs::directory_iterator(slot, ec))
        if (replaced_container(e.path().filename().string())) fs::remove_all(e.path(), ec);
    ec.clear();
    for (const auto& e : fs::directory_iterator(data / L"storage", ec))
        if (e.is_regular_file(ec) && storage_photo(e.path().filename().string())) fs::remove(e.path(), ec);
    for (const auto& [name, body] : files) {
        const auto kind = classify(name);
        if (kind != Entry::save && kind != Entry::photo) continue;
        if (!write_file(data / fs::path(name), body)) return why = "could not write the save", false;
    }
    return true;
}

// Puts a backup back: the saves and storage folders as they were when it was made.
inline bool restore(const fs::path& prepared_root, const fs::path& backup, std::string& why) {
    std::error_code ec;
    if (!fs::is_directory(backup / L"saves", ec)) return why = "the backup has no save", false;
    const fs::path data = data_dir(prepared_root);
    for (const wchar_t* part : {L"saves", L"storage"}) {
        if (!fs::exists(backup / part, ec)) continue;
        const fs::path staged = data / (std::wstring(part) + L".restoring");
        fs::remove_all(staged, ec);
        fs::copy(backup / part, staged, fs::copy_options::recursive, ec);
        if (ec) { fs::remove_all(staged, ec); return why = "could not copy the backup", false; }
        fs::remove_all(data / part, ec);
        fs::rename(staged, data / part, ec);
        if (ec) return why = "could not put the backup in place", false;
    }
    return true;
}

}  // namespace sixm::launcher::starting_save
