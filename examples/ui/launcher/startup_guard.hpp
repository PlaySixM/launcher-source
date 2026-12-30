#pragma once
// Launcher start-up guards (main.cpp):
//  - one launcher per profile folder: a named mutex per profile path; a second start shows the running one and exits.
//  - WebView2 left-overs: msedgewebview2.exe processes of a launcher that is gone (force-ended, crashed) keep running
//    and can leave every new launcher with a blank window. They are found by the user-data folder on their command
//    line (msix_ui's default %LOCALAPPDATA%\MSix\ui\<exe name>\i-<launcher pid>[...]) and ended.
// The matching rules are plain functions (tests/startup_guard_test.cpp); the Win32 part only lists and ends processes.
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>
#endif

namespace sixm::launcher {

// A folder path as one key for every way it can be written: backslashes, no \\?\ prefix, no trailing separator, no
// "." or ".." parts, lower case (Windows folder names are case-insensitive).
inline std::wstring folder_key(std::wstring path) {
    for (auto& ch : path) if (ch == L'/') ch = L'\\';
    if (path.rfind(L"\\\\?\\", 0) == 0) path.erase(0, 4);
    path = std::filesystem::path(path).lexically_normal().wstring();
    while (path.size() > 3 && path.back() == L'\\') path.pop_back(); // keep "C:\"
    for (auto& ch : path) ch = static_cast<wchar_t>(std::towlower(ch));
    return path;
}

// FNV-1a over the UTF-16 code units: the same value in every launcher build (std::hash is not).
inline std::uint64_t stable_hash(std::wstring_view text) {
    std::uint64_t h = 14695981039346656037ull;
    for (wchar_t ch : text) {
        for (int i = 0; i < 2; ++i) {
            h ^= static_cast<std::uint8_t>((static_cast<std::uint16_t>(ch) >> (8 * i)) & 0xFF);
            h *= 1099511628211ull;
        }
    }
    return h;
}

inline std::wstring hex16(std::uint64_t v) {
    static const wchar_t digits[] = L"0123456789abcdef";
    std::wstring s(16, L'0');
    for (int i = 15; i >= 0; --i, v >>= 4) s[static_cast<std::size_t>(i)] = digits[v & 0xF];
    return s;
}

// Session-wide names (Local\: per signed-in user session) for one profile folder.
inline std::wstring profile_mutex_name(const std::filesystem::path& profile) {
    return L"Local\\SixM-launcher-profile-" + hex16(stable_hash(folder_key(profile.wstring())));
}
inline std::wstring profile_show_event_name(const std::filesystem::path& profile) {
    return L"Local\\SixM-launcher-profile-show-" + hex16(stable_hash(folder_key(profile.wstring())));
}

// The --user-data-dir value of a Chromium/WebView2 command line, quoted or not ("--user-data-dir=C:\a b" as one
// quoted argument too), or nothing.
inline std::optional<std::wstring> user_data_dir_arg(std::wstring_view cmdline) {
    static constexpr std::wstring_view key = L"--user-data-dir=";
    for (std::size_t at = cmdline.find(key); at != std::wstring_view::npos; at = cmdline.find(key, at + 1)) {
        const wchar_t before = at ? cmdline[at - 1] : L' ';
        if (before != L' ' && before != L'\t' && before != L'"') continue; // part of another argument
        std::size_t from = at + key.size(), to = 0;
        if (before == L'"') {
            to = cmdline.find(L'"', from); // the whole argument is quoted
        } else if (from < cmdline.size() && cmdline[from] == L'"') {
            ++from;
            to = cmdline.find(L'"', from);
        } else {
            to = cmdline.find_first_of(L" \t\"", from);
        }
        if (to == std::wstring_view::npos) to = cmdline.size();
        if (to > from) return std::wstring(cmdline.substr(from, to - from));
    }
    return std::nullopt;
}

// The launcher process a WebView2 user-data folder belongs to: <base>\i-<pid>[-anything][\...] -> pid.
inline std::optional<std::uint32_t> webview_owner_pid(const std::wstring& user_data_dir, const std::wstring& base) {
    const std::wstring dir = folder_key(user_data_dir), root = folder_key(base);
    if (root.empty() || dir.size() <= root.size() + 1 || dir.compare(0, root.size(), root) != 0 || dir[root.size()] != L'\\')
        return std::nullopt;
    std::wstring_view rest = std::wstring_view(dir).substr(root.size() + 1);
    rest = rest.substr(0, rest.find(L'\\'));
    if (rest.size() < 3 || rest.compare(0, 2, L"i-") != 0) return std::nullopt;
    std::uint64_t pid = 0;
    std::size_t i = 2;
    for (; i < rest.size() && rest[i] >= L'0' && rest[i] <= L'9'; ++i) {
        pid = pid * 10 + static_cast<std::uint64_t>(rest[i] - L'0');
        if (pid > 0xFFFFFFFFull) return std::nullopt;
    }
    if (i == 2 || pid == 0 || (i < rest.size() && rest[i] != L'-')) return std::nullopt;
    return static_cast<std::uint32_t>(pid);
}

struct ProcessEntry {
    std::uint32_t pid = 0;
    std::wstring image;        // file name, e.g. msedgewebview2.exe
    std::wstring command_line; // read for msedgewebview2.exe only
    std::uint64_t created = 0; // FILETIME ticks; 0 if unknown
};

inline bool same_name(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    return true;
}

// The msedgewebview2.exe processes to end: their user-data folder is one of this launcher executable's
// (<base>\i-<pid>...) and the launcher with that pid is gone. A pid now used by another program, or by a launcher
// started after the WebView2 process (the pid was reused, this launcher included), is gone too. With include_self,
// every process in this launcher's own folders counts (after it closed its browser engine and a process stayed).
inline std::vector<std::uint32_t> orphaned_webview_processes(const std::vector<ProcessEntry>& processes,
                                                             const std::wstring& base, std::wstring_view launcher_image,
                                                             std::uint32_t self_pid, bool include_self) {
    std::vector<std::uint32_t> out;
    for (const auto& p : processes) {
        if (!same_name(p.image, L"msedgewebview2.exe") || p.pid == self_pid) continue;
        const auto dir = user_data_dir_arg(p.command_line);
        if (!dir) continue;
        const auto owner = webview_owner_pid(*dir, base);
        if (!owner) continue;
        bool alive = false;
        for (const auto& q : processes) {
            if (q.pid != *owner) continue;
            alive = same_name(q.image, launcher_image) && !(q.created && p.created && q.created > p.created);
            break;
        }
        if (*owner == self_pid && include_self) alive = false;
        if (!alive) out.push_back(p.pid);
    }
    return out;
}

#ifdef _WIN32
// Where msix_ui keeps the launcher's WebView2 folders (host.cpp default_user_data_dir, medium integrity).
inline std::filesystem::path webview_base_dir() {
    PWSTR local = nullptr;
    std::filesystem::path root;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) root = local;
    CoTaskMemFree(local);
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (root.empty()) return {};
    return root / L"MSix" / L"ui" / std::filesystem::path(exe).stem();
}

inline std::wstring process_command_line(HANDLE process) {
    using Query = LONG(WINAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static const auto query = reinterpret_cast<Query>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    if (!query) return {};
    constexpr ULONG kProcessCommandLineInformation = 60; // Windows 8.1 and later
    struct Unicode { USHORT length, maximum; PWSTR buffer; };
    std::vector<std::uint8_t> buf(4096);
    for (int attempt = 0; attempt < 3; ++attempt) {
        ULONG needed = 0;
        const LONG status = query(process, kProcessCommandLineInformation, buf.data(), static_cast<ULONG>(buf.size()), &needed);
        if (status >= 0) {
            const auto* s = reinterpret_cast<const Unicode*>(buf.data());
            if (!s->buffer || !s->length) return {};
            return std::wstring(s->buffer, s->length / sizeof(wchar_t));
        }
        if (needed <= buf.size() || needed > (1u << 20)) return {};
        buf.resize(needed);
    }
    return {};
}

inline std::vector<ProcessEntry> list_processes() {
    std::vector<ProcessEntry> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{sizeof e};
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        ProcessEntry p;
        p.pid = e.th32ProcessID;
        p.image = e.szExeFile;
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid)) {
            FILETIME created{}, exited{}, kernel{}, user{};
            if (GetProcessTimes(h, &created, &exited, &kernel, &user))
                p.created = (static_cast<std::uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
            if (same_name(p.image, L"msedgewebview2.exe")) p.command_line = process_command_line(h);
            CloseHandle(h);
        }
        out.push_back(std::move(p));
    }
    CloseHandle(snap);
    return out;
}

// Ends the left-over WebView2 processes (see orphaned_webview_processes) and waits up to 3 s for them to go, so their
// folders are released. Returns how many were ended.
inline int end_orphaned_webview(bool include_self) {
    const auto base = webview_base_dir();
    if (base.empty()) return 0;
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto pids = orphaned_webview_processes(list_processes(), base.wstring(), std::filesystem::path(exe).filename().wstring(),
                                                 GetCurrentProcessId(), include_self);
    std::vector<HANDLE> ended;
    for (auto pid : pids) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (!h) continue;
        if (TerminateProcess(h, 1)) ended.push_back(h);
        else CloseHandle(h);
    }
    if (!ended.empty())
        for (std::size_t i = 0; i < ended.size(); i += MAXIMUM_WAIT_OBJECTS)
            WaitForMultipleObjects(static_cast<DWORD>(std::min<std::size_t>(MAXIMUM_WAIT_OBJECTS, ended.size() - i)),
                                   ended.data() + i, TRUE, 3000);
    for (HANDLE h : ended) CloseHandle(h);
    return static_cast<int>(ended.size());
}
#endif

} // namespace sixm::launcher
