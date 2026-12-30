#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace sixm::launcher::storage {
namespace fs = std::filesystem;

inline void plain(const fs::path& p) {
    const auto a = GetFileAttributesW(p.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Choose a local folder without links or cloud placeholders.");
}

inline fs::path blocker(const fs::path& target) {
    if (!fs::exists(target)) return {};
    plain(target);
    if (!fs::is_directory(target)) return target.filename();
    for (const auto& item : fs::directory_iterator(target)) {
        plain(item.path());
        const auto name = item.path().filename();
        if (!item.is_regular_file() || (_wcsicmp(name.c_str(), L"desktop.ini") && _wcsicmp(name.c_str(), L"Thumbs.db") &&
            _wcsicmp(name.c_str(), L".DS_Store") && _wcsicmp(name.c_str(), L".odignore"))) return name;
    }
    return {};
}

inline void rename_new(const fs::path& from, const fs::path& to) {
    if (!MoveFileW(from.c_str(), to.c_str()))
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Close anything using the folder and try again");
}

// All paths except the original live on the destination volume. Never copy into or recursively clear the
// selected folder. A file arriving between the picker and final rename must survive, even after a failed move.
inline void publish(const fs::path& ready, const fs::path& target, const fs::path& metadata) {
    const bool existed = fs::exists(target);
    if (existed) {
        if (!blocker(target).empty()) throw std::runtime_error("The destination changed. Choose an empty folder.");
        rename_new(target, metadata);
    }
    try {
        if (existed && !blocker(metadata).empty()) throw std::runtime_error("The destination changed during the move.");
        rename_new(ready, target);
    } catch (...) {
        if (existed && !fs::exists(target)) rename_new(metadata, target);
        throw;
    }
    if (existed) {
        // Publication succeeded. Shell files in use or also present in the source stay in the sibling folder.
        std::error_code ec;
        for (const auto* name : {L"desktop.ini", L"Thumbs.db", L".DS_Store", L".odignore"}) {
            if (fs::is_regular_file(metadata / name, ec))
                (void)MoveFileW((metadata / name).c_str(), (target / name).c_str());
        }
        fs::remove(metadata, ec);
    }
}

inline bool move(const fs::path& from, const fs::path& target, bool same_volume, const std::wstring& nonce) {
    fs::create_directories(target.parent_path());
    for (auto p = target.parent_path(); !p.empty(); p = p.parent_path()) {
        plain(p);
        if (p == p.root_path()) break;
    }
    const auto metadata = target.parent_path() / (L".sixm-metadata-" + nonce);
    const bool copying = fs::exists(from);
    if (copying) plain(from);
    if (copying && same_volume) {
        publish(from, target, metadata);
        return true;
    }
    const auto stage = target.parent_path() / (L".sixm-move-" + nonce);
    if (!fs::create_directory(stage)) throw std::runtime_error("Another move is in progress.");
    struct Entry { fs::path path; bool directory; fs::file_time_type modified; };
    std::vector<Entry> copied;
    try {
        if (copying) {
            for (const auto& item : fs::recursive_directory_iterator(from)) {
                plain(item.path());
                const auto dest = stage / item.path().lexically_relative(from);
                const bool dir = item.is_directory();
                const auto before = item.last_write_time();
                if (dir) fs::create_directory(dest);
                else if (!fs::copy_file(item.path(), dest) || fs::file_size(dest) != fs::file_size(item.path()) ||
                         before != fs::last_write_time(item.path())) throw std::runtime_error("A prepared file changed. Please retry.");
                copied.push_back({item.path(), dir, before});
            }
        }
        publish(stage, target, metadata);
    } catch (...) {
        std::error_code ignore;
        fs::remove_all(stage, ignore); // only the new private staging directory
        throw;
    }
    // Delete only the entries we copied. Preserve new and modified files even if this leaves an old directory.
    if (!copying) return true;
    std::error_code ec;
    for (auto it = copied.rbegin(); it != copied.rend(); ++it)
        if (it->directory || (fs::last_write_time(it->path, ec) == it->modified && !ec)) fs::remove(it->path, ec);
    return fs::remove(from, ec);
}
} // namespace sixm::launcher::storage
