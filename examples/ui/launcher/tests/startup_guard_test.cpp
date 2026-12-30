// Launcher start-up guards (startup_guard.hpp): one launcher per profile, and left-over WebView2 processes.
#include "../startup_guard.hpp"
#include <algorithm>
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}
static bool has(const std::vector<std::uint32_t>& v, std::uint32_t pid) { return std::find(v.begin(), v.end(), pid) != v.end(); }

int main() {
    using namespace sixm::launcher;

    // ---- one launcher per profile: the mutex and show-event names ------------------------------------------------
    const auto second = profile_mutex_name(L"C:\\Users\\Jane\\AppData\\Local\\SixM\\Launcher-second");
    check(second.rfind(L"Local\\SixM-launcher-profile-", 0) == 0, "mutex is session-local and named for SixM profiles");
    check(second.size() == std::wstring(L"Local\\SixM-launcher-profile-").size() + 16, "mutex name carries a 16-digit hash");
    check(second.find(L"Jane") == std::wstring::npos, "mutex name does not carry the path (user name)");
    check(profile_mutex_name(L"c:/users/jane/appdata/local/sixm/launcher-second/") == second,
          "same profile written with other case, slashes and a trailing separator: same mutex");
    check(profile_mutex_name(L"\\\\?\\C:\\Users\\Jane\\AppData\\Local\\SixM\\.\\x\\..\\Launcher-second") == second,
          "\\\\?\\ prefix and . / .. parts: same mutex");
    check(profile_mutex_name(L"C:\\Users\\Jane\\AppData\\Local\\SixM\\Launcher") != second, "another profile: another mutex");
    check(profile_mutex_name(L"C:\\Users\\Jane\\AppData\\Local\\SixM\\Launcher-second2") != second, "a longer name: another mutex");
    check(profile_show_event_name(L"C:\\Users\\Jane\\AppData\\Local\\SixM\\Launcher-second") !=
              second, "show event and mutex have different names");
    check(profile_show_event_name(L"c:\\users\\jane\\appdata\\local\\sixm\\launcher-second").substr(33) ==
              second.substr(28), "show event uses the same profile hash");
    check(stable_hash(L"") == 14695981039346656037ull, "FNV-1a offset basis for empty text");
    check(stable_hash(L"a") == stable_hash(L"a") && stable_hash(L"a") != stable_hash(L"b"), "hash is stable and differs");
    check(hex16(0x0123456789abcdefull) == L"0123456789abcdef", "hex16");
    check(folder_key(L"C:\\") == L"c:\\", "a drive root keeps its separator");

    // ---- --user-data-dir on a WebView2 command line -------------------------------------------------------------
    const std::wstring browser =
        L"\"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application\\158.0.4370.61\\msedgewebview2.exe\" "
        L"--embedded-browser-webview=1 --webview-exe-name=sixm_launcher.exe "
        L"--user-data-dir=\"C:\\Users\\Jane\\AppData\\Local\\MSix\\ui\\sixm_launcher\\i-28552\\EBWebView\" --noerrdialogs";
    const std::wstring crashpad =
        L"\"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application\\158.0.4370.61\\msedgewebview2.exe\" "
        L"--type=crashpad-handler --user-data-dir=C:\\Users\\Jane\\AppData\\Local\\MSix\\ui\\sixm_launcher\\i-28552\\EBWebView /prefetch:4";
    const std::wstring whole_quoted =
        L"msedgewebview2.exe \"--user-data-dir=C:\\Users\\Jane Doe\\AppData\\Local\\MSix\\ui\\sixm_launcher\\i-7\\EBWebView\" --type=renderer";
    check(user_data_dir_arg(browser).value_or(L"") == L"C:\\Users\\Jane\\AppData\\Local\\MSix\\ui\\sixm_launcher\\i-28552\\EBWebView",
          "quoted value");
    check(user_data_dir_arg(crashpad).value_or(L"") == L"C:\\Users\\Jane\\AppData\\Local\\MSix\\ui\\sixm_launcher\\i-28552\\EBWebView",
          "unquoted value (crashpad handler)");
    check(user_data_dir_arg(whole_quoted).value_or(L"") == L"C:\\Users\\Jane Doe\\AppData\\Local\\MSix\\ui\\sixm_launcher\\i-7\\EBWebView",
          "whole argument quoted, path with a space");
    check(!user_data_dir_arg(L"msedgewebview2.exe --type=renderer").has_value(), "no --user-data-dir");
    check(!user_data_dir_arg(L"x.exe --a--user-data-dir=C:\\a").has_value(), "only a whole argument counts");
    check(!user_data_dir_arg(L"x.exe --user-data-dir=").has_value(), "empty value");

    // ---- which launcher a WebView2 folder belongs to ------------------------------------------------------------
    const std::wstring base = L"C:\\Users\\Jane\\AppData\\Local\\MSix\\ui\\sixm_launcher";
    check(webview_owner_pid(base + L"\\i-28552\\EBWebView", base).value_or(0) == 28552, "i-<pid>\\EBWebView");
    check(webview_owner_pid(base + L"\\i-28552", base).value_or(0) == 28552, "i-<pid>");
    check(webview_owner_pid(base + L"\\i-28552-r1\\EBWebView", base).value_or(0) == 28552, "the retry folder i-<pid>-r1");
    check(webview_owner_pid(L"c:/users/jane/appdata/local/msix/ui/SIXM_LAUNCHER/i-9/EBWebView", base).value_or(0) == 9,
          "other case and slashes");
    check(!webview_owner_pid(base + L"\\persistent\\EBWebView", base), "persistent folder has no owner pid");
    check(!webview_owner_pid(base + L"\\i-\\EBWebView", base), "no digits");
    check(!webview_owner_pid(base + L"\\i-0", base), "pid 0");
    check(!webview_owner_pid(base + L"\\i-12x", base), "digits followed by something else");
    check(!webview_owner_pid(base + L"\\i-99999999999", base), "pid out of range");
    check(!webview_owner_pid(base + L"2\\i-5", base), "a sibling folder with a longer name is not under base");
    check(!webview_owner_pid(L"C:\\Users\\Jane\\AppData\\Local\\MSix\\ui\\other_app\\i-5", base), "another program's folder");
    check(!webview_owner_pid(L"C:\\Users\\Jane\\AppData\\Local\\Packages\\Spotify\\LocalState\\EBWebView", base), "unrelated folder");
    check(!webview_owner_pid(base, base), "base itself");

    // ---- which WebView2 processes are left over -----------------------------------------------------------------
    auto wv = [&](std::uint32_t pid, const std::wstring& folder, std::uint64_t created) {
        return ProcessEntry{pid, L"msedgewebview2.exe",
                            L"\"msedgewebview2.exe\" --type=renderer --user-data-dir=\"" + base + L"\\" + folder + L"\\EBWebView\"", created};
    };
    const std::uint32_t self = 500;
    std::vector<ProcessEntry> ps = {
        {self, L"sixm_launcher.exe", L"", 1000},
        {400, L"SIXM_LAUNCHER.EXE", L"", 100}, // a running launcher (other case)
        wv(401, L"i-400", 150),                 // ... its browser: keep
        wv(402, L"i-300", 200),                 // launcher 300 is gone: end
        wv(403, L"i-300-r1", 210),              // ... its retry folder: end
        {600, L"notepad.exe", L"", 50},
        wv(601, L"i-600", 40),                  // pid 600 is now another program: end
        {700, L"sixm_launcher.exe", L"", 900},
        wv(701, L"i-700", 800),                 // launcher 700 started after this browser (pid reused): end
        wv(501, L"i-500", 1100),                // this launcher's own browser: keep unless include_self
        wv(502, L"i-500", 900),                 // in this launcher's folder but older than it (pid reused): end
        wv(503, L"i-500-r1", 1200),             // this launcher's retry folder
        {800, L"msedgewebview2.exe",
         L"msedgewebview2.exe --user-data-dir=\"C:\\Users\\Jane\\AppData\\Local\\Packages\\Spotify\\LocalState\\EBWebView\"", 10},
        {801, L"msedgewebview2.exe", L"", 10},  // command line unreadable: never touched
        {802, L"sixm_launcher.exe", L"--user-data-dir=\"" + base + L"\\i-300\\EBWebView\"", 10}, // not a WebView2 process
        wv(901, L"i-902", 0),                   // creation times unknown, owner alive: keep
        {902, L"sixm_launcher.exe", L"", 0},
    };
    auto ended = orphaned_webview_processes(ps, base, L"sixm_launcher.exe", self, false);
    check(!has(ended, 401), "a running launcher's browser is kept");
    check(has(ended, 402) && has(ended, 403), "a gone launcher's processes are ended (both folders)");
    check(has(ended, 601), "a pid now used by another program counts as gone");
    check(has(ended, 701), "a launcher started after the WebView2 process does not own it");
    check(!has(ended, 501) && !has(ended, 503), "this launcher's own processes are kept before it starts its engine again");
    check(has(ended, 502), "an older process in this launcher's (reused) folder is ended");
    check(!has(ended, 800) && !has(ended, 801) && !has(ended, 802), "other programs' and unreadable processes are kept");
    check(!has(ended, 901), "unknown creation times: an alive owner keeps its processes");
    check(!has(ended, self) && !has(ended, 400) && !has(ended, 600), "never a launcher or another program");
    check(ended.size() == 5, "exactly the five left-overs");
    auto with_self = orphaned_webview_processes(ps, base, L"sixm_launcher.exe", self, true);
    check(has(with_self, 501) && has(with_self, 503) && has(with_self, 502), "include_self ends this launcher's own processes");
    check(!has(with_self, 401) && with_self.size() == 7, "include_self still keeps other running launchers'");
    check(orphaned_webview_processes(ps, L"C:\\elsewhere", L"sixm_launcher.exe", self, false).empty(), "another base: nothing");

#ifdef _WIN32
    // The live process list can be read (no process is ended here).
    const auto live = list_processes();
    bool found_self = false;
    for (const auto& p : live)
        if (p.pid == GetCurrentProcessId()) found_self = p.created != 0;
    check(found_self, "list_processes sees this process with its start time");
    // Command lines of running WebView2 processes (any program's) are readable, as the left-over check needs.
    int webviews = 0, readable = 0;
    for (const auto& p : live)
        if (same_name(p.image, L"msedgewebview2.exe")) {
            ++webviews;
            if (user_data_dir_arg(p.command_line)) ++readable;
        }
    if (webviews) check(readable > 0, "a running msedgewebview2.exe command line with --user-data-dir is readable");
    std::printf("live: %d msedgewebview2.exe, %d with a readable --user-data-dir\n", webviews, readable);
    const auto mine = webview_base_dir();
    check(mine.filename() == L"sixm_startup_guard_test" && mine.parent_path().filename() == L"ui", "webview_base_dir is MSix\\ui\\<exe name>");
#endif

    if (failures) std::printf("%d check(s) failed\n", failures);
    else std::printf("startup guard: all checks passed\n");
    return failures ? 1 : 0;
}
