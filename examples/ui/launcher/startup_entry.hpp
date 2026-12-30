#pragma once
// Start with Windows (Settings > Start with Windows, on by default): an installed launcher puts
//   HKCU\Software\Microsoft\Windows\CurrentVersion\Run  "SixM Launcher" = "<install>\sixm.exe" --background
// in the user's sign-in programs. At sign-in the stub (tools/setup/SixM.cs in SixM) installs a kept silent hotfix if
// there is one and starts the active generation's launcher with --background: tray icon only, no window, no focus.
// The stub is the same file for every generation, so updates and Roll back keep the entry working. The uninstaller
// (SixM.exe uninstall) removes the entry when it points at the installation being removed.
// The rules are plain functions over a registry root (tests/startup_entry_test.cpp uses a private test hive).
#include <msix/ui/json.hpp>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace sixm::launcher {

inline constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr const wchar_t* kRunValue = L"SixM Launcher";

// What the entry runs: the installation's stub, quoted (the folder may contain spaces), started in the tray.
inline std::wstring startup_command(const std::filesystem::path& stub) { return L"\"" + stub.wstring() + L"\" --background"; }

// The program a Run command starts ("C:\x y\a.exe" --flag, or C:\x\a.exe --flag), or "" when there is none.
inline std::wstring run_target(std::wstring_view command) {
    while (!command.empty() && command.front() == L' ') command.remove_prefix(1);
    if (command.empty()) return {};
    if (command.front() == L'"') {
        const auto end = command.find(L'"', 1);
        return end == std::wstring_view::npos ? std::wstring() : std::wstring(command.substr(1, end - 1));
    }
    return std::wstring(command.substr(0, command.find(L' ')));
}

// One key for every way a file path can be written: separators, \\?\, . and .. parts, case.
inline std::wstring program_key(std::wstring path) {
    for (auto& ch : path) if (ch == L'/') ch = L'\\';
    if (path.rfind(L"\\\\?\\", 0) == 0) path.erase(0, 4);
    path = std::filesystem::path(path).lexically_normal().wstring();
    for (auto& ch : path) ch = static_cast<wchar_t>(std::towlower(ch));
    return path;
}

// The command starts this stub (whatever the case or form of its path, and whatever its arguments).
inline bool runs_program(std::wstring_view command, const std::filesystem::path& stub) {
    const std::wstring target = run_target(command);
    return !target.empty() && program_key(target) == program_key(stub.wstring());
}

// The current "SixM Launcher" value under `user` (HKEY_CURRENT_USER, or a test hive), or "" when there is none.
inline std::wstring read_startup_entry(HKEY user) {
    wchar_t buffer[2048];
    DWORD size = sizeof buffer, type = 0;
    if (RegGetValueW(user, kRunKey, kRunValue, RRF_RT_REG_SZ | RRF_NOEXPAND, &type, buffer, &size) != ERROR_SUCCESS) return {};
    return buffer;
}

// On: the entry runs this installation's stub in the tray (written only when it differs). Windows' own switch in
// Settings > Apps > Startup is kept elsewhere (StartupApproved) and is left alone. Off: the entry is removed when it starts this installation, or a program
// that no longer exists (an installation moved or removed); an entry of another SixM installation stays.
inline bool apply_startup_entry(HKEY user, const std::filesystem::path& stub, bool on) {
    const std::wstring current = read_startup_entry(user);
    if (on) {
        const std::wstring command = startup_command(stub);
        if (current == command) return true;
        return RegSetKeyValueW(user, kRunKey, kRunValue, REG_SZ, command.c_str(),
                               static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }
    if (current.empty()) return true;
    std::error_code ec;
    const std::wstring target = run_target(current);
    if (!runs_program(current, stub) && !target.empty() && std::filesystem::exists(target, ec)) return true;
    const LSTATUS removed = RegDeleteKeyValueW(user, kRunKey, kRunValue);
    return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND;
}

// Start with Windows as saved in a profile's launcher.json ({"settings":{"start_with_windows":false}}): on unless the
// player turned it off, so a missing or unreadable file, or a profile from before 0.2.39, means on. Read before the
// window is made, so a --background start the player turned off ends without one.
inline bool start_with_windows_in(const std::string& launcher_json) {
    const auto v = msix::ui::json::parse(launcher_json);
    if (!v || !v->is_object()) return true;
    const msix::ui::json::Value* s = v->find("settings");
    return !(s && s->is_object()) || s->get_bool("start_with_windows", true);
}
inline bool start_with_windows_saved(const std::filesystem::path& profile_dir) {
    std::ifstream f(profile_dir / L"launcher.json", std::ios::binary);
    if (!f) return true;
    return start_with_windows_in(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()));
}

} // namespace sixm::launcher
