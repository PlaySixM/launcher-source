// Start with Windows (startup_entry.hpp): the Run command, which entries belong to an installation, and writing and
// removing the entry. The registry part runs in a private hive file loaded with RegLoadAppKey (no administrator rights,
// nothing visible to Windows): the real HKCU\...\Run is never opened. No window.
#include "../startup_entry.hpp"
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

int main() {
    using namespace sixm::launcher;
    namespace fs = std::filesystem;

    // ---- the command and its program -------------------------------------------------------------------------------
    const fs::path stub = L"C:\\Users\\Jane Doe\\AppData\\Local\\Programs\\SixM Launcher\\sixm.exe";
    check(startup_command(stub) == L"\"C:\\Users\\Jane Doe\\AppData\\Local\\Programs\\SixM Launcher\\sixm.exe\" --background",
          "the stub, quoted, started in the tray");
    check(run_target(startup_command(stub)) == stub.wstring(), "a quoted program with spaces");
    check(run_target(L"\"C:\\a b\\x.exe\"") == L"C:\\a b\\x.exe", "quoted, no arguments");
    check(run_target(L"  C:\\x\\y.exe --autostart") == L"C:\\x\\y.exe", "unquoted, leading spaces");
    check(run_target(L"").empty() && run_target(L"   ").empty(), "empty command: no program");
    check(run_target(L"\"C:\\a b\\x.exe --background").empty(), "unterminated quote: no program");
    check(runs_program(L"\"c:/users/jane doe/appdata/local/programs/sixm launcher/SixM.exe\" --background", stub),
          "the same stub in other case and slashes");
    check(runs_program(L"\"\\\\?\\C:\\Users\\Jane Doe\\AppData\\Local\\Programs\\SixM Launcher\\.\\sixm.exe\"", stub),
          "\\\\?\\ prefix and . parts");
    check(!runs_program(L"\"C:\\Users\\Jane Doe\\AppData\\Local\\Programs\\SixM Launcher 2\\sixm.exe\" --background", stub),
          "another installation's stub");
    check(!runs_program(L"", stub), "no command");

    // ---- the saved setting -----------------------------------------------------------------------------------------
    check(start_with_windows_in(R"({"schema":1,"settings":{"start_with_windows":false}})") == false, "turned off: off");
    check(start_with_windows_in(R"({"schema":1,"settings":{"start_with_windows":true}})"), "turned on: on");
    check(start_with_windows_in(R"({"schema":1,"settings":{"reduce_motion":true}})"), "a profile from before 0.2.39: on");
    check(start_with_windows_in(R"({"schema":1})") && start_with_windows_in("") && start_with_windows_in("{not json"),
          "no settings or an unreadable file: on");
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    const fs::path dir = fs::path(temp) / (L"sixm-startup-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / L"profile", ec);
    check(start_with_windows_saved(dir / L"profile"), "no launcher.json yet (new installation): on");
    {
        std::ofstream f(dir / L"profile" / L"launcher.json", std::ios::binary);
        f << R"({"schema":1,"settings":{"start_with_windows":false}})";
    }
    check(!start_with_windows_saved(dir / L"profile"), "launcher.json with it turned off: off");

    // ---- the entry, in a private test hive -------------------------------------------------------------------------
    HKEY hive = nullptr;
    const fs::path hive_file = dir / L"test-hive.dat";
    const LSTATUS loaded = RegLoadAppKeyW(hive_file.c_str(), &hive, KEY_ALL_ACCESS, 0, 0);
    check(loaded == ERROR_SUCCESS && hive, "a private test hive loads");
    if (hive) {
        // A program that exists (this test) stands for another SixM installation still on the PC.
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        const fs::path other_installed = self, other_gone = dir / L"removed" / L"sixm.exe";
        const fs::path real_stub = dir / L"SixM Launcher" / L"sixm.exe";
        fs::create_directories(real_stub.parent_path(), ec);
        std::ofstream(real_stub, std::ios::binary) << "stub";

        check(read_startup_entry(hive).empty(), "no entry at first");
        check(apply_startup_entry(hive, real_stub, false), "off with no entry: nothing to do");
        check(apply_startup_entry(hive, real_stub, true), "on: written (the Run key is created when missing)");
        check(read_startup_entry(hive) == startup_command(real_stub), "on: the entry starts this stub with --background");
        RegSetKeyValueW(hive, kRunKey, L"Other App", REG_SZ, L"other.exe", sizeof L"other.exe");
        check(apply_startup_entry(hive, real_stub, true) && read_startup_entry(hive) == startup_command(real_stub),
              "on again: unchanged");
        check(apply_startup_entry(hive, real_stub, false) && read_startup_entry(hive).empty(), "off: removed");
        wchar_t other[64];
        DWORD size = sizeof other;
        check(RegGetValueW(hive, kRunKey, L"Other App", RRF_RT_REG_SZ, nullptr, other, &size) == ERROR_SUCCESS &&
                  std::wstring(other) == L"other.exe",
              "other programs' entries stay");

        const std::wstring theirs = startup_command(other_installed);
        RegSetKeyValueW(hive, kRunKey, kRunValue, REG_SZ, theirs.c_str(), static_cast<DWORD>((theirs.size() + 1) * sizeof(wchar_t)));
        check(apply_startup_entry(hive, real_stub, false) && read_startup_entry(hive) == theirs,
              "off: another installation's entry stays");
        check(apply_startup_entry(hive, real_stub, true) && read_startup_entry(hive) == startup_command(real_stub),
              "on: this installation takes the entry over");

        const std::wstring stale = startup_command(other_gone);
        RegSetKeyValueW(hive, kRunKey, kRunValue, REG_SZ, stale.c_str(), static_cast<DWORD>((stale.size() + 1) * sizeof(wchar_t)));
        check(apply_startup_entry(hive, real_stub, false) && read_startup_entry(hive).empty(),
              "off: an entry for a program that no longer exists is removed");

        const std::wstring cased = L"\"" + (dir / L"SIXM LAUNCHER" / L"SixM.exe").wstring() + L"\" --background";
        RegSetKeyValueW(hive, kRunKey, kRunValue, REG_SZ, cased.c_str(), static_cast<DWORD>((cased.size() + 1) * sizeof(wchar_t)));
        check(apply_startup_entry(hive, real_stub, false) && read_startup_entry(hive).empty(),
              "off: this installation's entry in other case is removed");
        RegCloseKey(hive);
    }
    fs::remove_all(dir, ec);

    if (failures) return 1;
    std::printf("Start with Windows: entry written, kept and removed as the setting and the installation say.\n");
    return 0;
}
