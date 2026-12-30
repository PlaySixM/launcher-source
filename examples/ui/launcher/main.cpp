// SixM Launcher: a Windows desktop launcher for SixM, built on msix_ui (WebView2 composed
// over a native window). It browses servers, measures latency, keeps favourites and starts
// SixM's synthetic client (sixm-client.exe) to connect to a server, including the local
// SixM test server (sixm-server.exe). See docs/ui/LAUNCHER.md.
//
//   sixm_launcher.exe [--profile <dir>] [--devtools] [--background]
//     --background: started at sign-in (sixm.exe --background): no window, only the tray icon until opened.
//   sixm_launcher.exe --selftest [--offscreen]            scripted end-to-end check, exit 0/1
//   sixm_launcher.exe --screenshot <file.bmp> [--page home|servers|details|favourites|settings|diagnostics]
//                     [--scenario connected]             capture the window (documentation aid)
#include "service.hpp"
#include "backend.hpp"
#include "diagnostics.hpp"
#include "startup_entry.hpp"
#include "startup_guard.hpp"
#include "update_notice.hpp"
#include "version.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

namespace ui = msix::ui;
namespace fs = std::filesystem;
using sixm_launcher::Value;

namespace {

constexpr COLORREF kPlum = RGB(0x11, 0x07, 0x18); // the logo's background

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kRestartUi = WM_APP + 2; // the launcher view did not come up: start the browser engine again
constexpr UINT kUpdateRestart = WM_APP + 3; // the page's update banner asked to restart to update (posted: no dialog in a page callback)
constexpr UINT kRepairFiles = WM_APP + 4;   // the page's Repair SixM button (0.2.43)
// The launcher view must exist (WebView2 controller) this long after the start, and show its page this long, while the
// window is on screen. A browser engine that does not start at all fails earlier (HostConfig::startup_timeout).
constexpr auto kViewCreateLimit = std::chrono::seconds(25), kViewReadyLimit = std::chrono::seconds(60);
constexpr UINT kTrayOpen = 1, kTrayQuit = 2, kTrayUpdate = 3;
constexpr int kExitHandedOver = 4, kExitRestartToUpdate = 75;  // read by the update agent (tools/setup/SixM.cs)
constexpr int kExitInstallInTray = 76; // install the downloaded update now and start again in the tray (update_notice.hpp)
// 0.2.43: antivirus removed or changed one of SixM's own files: the update agent downloads this release (or a newer one) again,
// reinstalls it and starts SixM again; if it cannot, it writes <install>\repair-failed.json {"schema":1,"reason":"..."}.
constexpr int kExitRepairFiles = 77;

// The version in a small {"schema":1,"version":"x.y.z"} file the update agent writes into the installation, or "".
std::wstring read_version_file(const fs::path& file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return {};
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return sixm::launcher::version_from_notice(text);
}

// The process that started this one when its program lies in `root` (the update agent), opened for waiting; else nullptr.
HANDLE open_agent(const fs::path& root) {
    DWORD parent = 0;
    if (const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); all != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W e{sizeof e};
        for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e))
            if (e.th32ProcessID == GetCurrentProcessId()) parent = e.th32ParentProcessID;
        CloseHandle(all);
    }
    HANDLE p = parent ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parent) : nullptr;
    if (!p) return nullptr;
    wchar_t path[1024];
    DWORD size = 1024;
    std::error_code ec;
    if (QueryFullProcessImageNameW(p, 0, path, &size)) // the process number may have been given to another program since
        for (fs::path dir = fs::path(path).parent_path(); dir.has_relative_path(); dir = dir.parent_path())
            if (fs::equivalent(dir, root, ec)) return p;
    CloseHandle(p);
    return nullptr;
}

// Days since a UTC stamp "2026-12-24T14:00:00Z"; 0 when it is not one.
int days_since(const std::string& stamp) {
    SYSTEMTIME t{}, now{};
    if (sscanf_s(stamp.c_str(), "%4hu-%2hu-%2huT%2hu:%2hu:%2huZ", &t.wYear, &t.wMonth, &t.wDay, &t.wHour, &t.wMinute, &t.wSecond) != 6) return 0;
    GetSystemTime(&now);
    FILETIME a{}, b{};
    if (!SystemTimeToFileTime(&t, &a) || !SystemTimeToFileTime(&now, &b)) return 0;
    const auto ticks = [](const FILETIME& f) { return static_cast<long long>(f.dwHighDateTime) << 32 | f.dwLowDateTime; };
    return static_cast<int>(std::clamp<long long>((ticks(b) - ticks(a)) / 864000000000LL, 0, 10000));
}

struct App final : ui::HostEvents {
    HWND hwnd = nullptr;
    HANDLE official_link = nullptr, show_request = nullptr;
    // One launcher per profile folder (startup_guard.hpp): held while this one runs; a second start sets the event.
    HANDLE profile_lock = nullptr, profile_show = nullptr;
    bool official_pending = false;
    // The tray: an installed launcher keeps an icon there; with Start with Windows, closing the window hides it.
    // At sign-in the notification area may not be ready yet, and Explorer can restart: the icon is retried every second
    // (for a minute, or five after a start at sign-in, when a busy PC can take that long) and added again on
    // TaskbarCreated.
    bool want_tray = false, tray = false, tray_v4 = false, quitting = false, told_hidden = false;
    HICON tray_icon = nullptr;
    UINT taskbar_created = 0;
    int tray_attempts = 0, tray_attempt_limit = 60;
    // Which notification is showing: only a click on the update one restarts to update.
    enum class Balloon { none, update, info } balloon = Balloon::none;
    // Restart to update chosen while the game, a join or Prepare was running: done once that ends.
    bool restart_after_session = false, asking = false;
    std::string deferred_reason; // the busy reason the deferred restart waits for (update banner text)
    std::wstring install_root, update_ready, notified_version;
    // The downloaded update for an install from the tray: any version the agent offers (a silent hotfix too), unless
    // the agent says a tray install of it already failed.
    std::wstring tray_ready;
    bool tray_allowed = false;
    // When updates do not arrive (update_notice.hpp update_trouble).
    HANDLE agent = nullptr; // the update agent that started this launcher
    sixm::launcher::UpdateFacts facts;
    sixm::launcher::UpdateTrouble trouble;
    std::string trouble_told;
    std::chrono::steady_clock::time_point newer_since{}, feed_next{};
    std::string banner_sent; // the last update banner state sent to the page (sent again only when it changes)
    int exit_code = 0;
    /// Started with --background (Windows sign-in): no window until opened from the tray.
    bool started_hidden = false;
    ~App() {
        if (official_link) CloseHandle(official_link);
        if (show_request) CloseHandle(show_request);
        if (profile_show) CloseHandle(profile_show);
        if (profile_lock) CloseHandle(profile_lock);
        if (agent) CloseHandle(agent);
    }
    // The update agent starts SixM again after 75, 76 and 77. When it is gone (ended by the player or by antivirus), closing
    // for an update used to be the last that was seen of SixM: then the launcher starts it, and the new agent goes on.
    void start_again_without_agent() {
        if (install_root.empty() || (exit_code != kExitRestartToUpdate && exit_code != kExitInstallInTray && exit_code != kExitRepairFiles)) return;
        if (agent && WaitForSingleObject(agent, 0) == WAIT_TIMEOUT) return;
        for (HANDLE* h : {&official_link, &show_request, &profile_show, &profile_lock}) { // the new launcher must not find this one
            if (*h) CloseHandle(*h);
            *h = nullptr;
        }
        std::wstring command = L"\"" + (fs::path(install_root) / L"sixm.exe").wstring() + L"\"" + (exit_code == kExitInstallInTray ? L" --background" : L"");
        STARTUPINFOW si{sizeof si};
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, install_root.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    // Every 30 seconds with check_update_notice: is there a newer SixM that does not arrive? The feed is read a minute after
    // the start and then every three hours (every 15 minutes while it cannot be read).
    void check_update_health() {
        if (install_root.empty() || !backend || quitting) return;
        const auto now = std::chrono::steady_clock::now();
        if (facts.running.empty()) {
            for (wchar_t ch : read_version_file(ui_options.exe / L"sixm-build.json")) facts.running.push_back(static_cast<char>(ch));
            if (facts.running.empty()) facts.running = SIXM_LAUNCHER_BUILD;
            feed_next = now + std::chrono::minutes(1);
        }
        if (now >= feed_next) {
            feed_next = now + std::chrono::minutes(15);
            backend->check_newest([this](std::string version) {
                facts.feed = std::move(version);
                if (!facts.feed.empty()) feed_next = std::chrono::steady_clock::now() + std::chrono::hours(3);
            });
        }
        {
            std::ifstream in(fs::path(install_root) / L"update-cache" / L"status.json", std::ios::binary);
            facts.agent = sixm::launcher::agent_report(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
        }
        facts.agent_alive = agent && WaitForSingleObject(agent, 0) == WAIT_TIMEOUT;
        facts.server = backend->official_release();
        facts.update_ready = !tray_ready.empty() && facts.agent_alive;
        facts.days_since_ok = days_since(facts.agent.ok_at);
        if (sixm::launcher::newest_known(facts).empty()) newer_since = {};
        else if (newer_since == std::chrono::steady_clock::time_point{}) newer_since = now;
        facts.known_minutes = newer_since == std::chrono::steady_clock::time_point{} ? 0 : static_cast<int>(std::chrono::duration_cast<std::chrono::minutes>(now - newer_since).count());
        trouble = sixm::launcher::update_trouble(facts);
        send_update_banner();
        if (!trouble.show) return;
        const std::string key = trouble.version + "|" + trouble.problem;
        if (key == trouble_told) return;
        const bool on_screen = hwnd && IsWindowVisible(hwnd); // the banner says it there
        const std::string text = sixm::launcher::trouble_text(trouble);
        if (!on_screen && !notify(Balloon::info, L"SixM could not update", std::wstring(text.begin(), text.end()))) return;
        trouble_told = key;
        backend->note("update", text + " (" + trouble.problem + ")");
    }
    void show_window() {
        // A --background start made the window off-screen (WebView2's transparent layered window follows it there instead of
        // covering the desktop where the launcher would open): centred on the primary monitor the first time it opens.
        RECT wr{};
        if (GetWindowRect(hwnd, &wr) && wr.left <= -20000) {
            MONITORINFO mi{sizeof mi};
            GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
            const int w = wr.right - wr.left, h = wr.bottom - wr.top;
            SetWindowPos(hwnd, nullptr, mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2,
                         mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (host && view) (void)host->set_visible(*view, true);
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
        if (!SetForegroundWindow(hwnd)) FlashWindow(hwnd, TRUE);
    }
    // Closed to the tray: the window goes, and the page stops drawing and gives back its memory (WebView2 hidden, low
    // memory target), so SixM in the tray costs other programs nothing but its 1 s timer.
    void hide_to_tray() {
        ShowWindow(hwnd, SW_HIDE);
        if (host && view) (void)host->set_visible(*view, false);
    }
    NOTIFYICONDATAW tray_data() const {
        NOTIFYICONDATAW n{sizeof n};
        n.hWnd = hwnd;
        n.uID = 1;
        return n;
    }
    void add_tray() {
        NOTIFYICONDATAW n = tray_data();
        n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        n.uCallbackMessage = kTrayMessage;
        n.hIcon = tray_icon;
        wcscpy_s(n.szTip, L"" SERVICE_PRODUCT " Launcher");
        tray = Shell_NotifyIconW(NIM_ADD, &n) != FALSE;
        if (tray) {
            n.uVersion = NOTIFYICON_VERSION_4;
            tray_v4 = Shell_NotifyIconW(NIM_SETVERSION, &n) != FALSE;
        }
    }
    // Explorer (re)started its taskbar: icons it had are gone; add ours again.
    void on_taskbar_created() {
        if (!want_tray) return;
        NOTIFYICONDATAW n = tray_data();
        Shell_NotifyIconW(NIM_DELETE, &n); // in case the old one survived (a taskbar DPI change also sends this)
        tray = false;
        tray_attempts = 0;
        add_tray();
    }
    // Every second until the icon is there (at most tray_attempt_limit seconds). A launcher nobody can see after that, with no
    // window on screen, has no way to be reached: it ends rather than linger (or shows its window if a game runs).
    void retry_tray() {
        if (!want_tray || tray || tray_attempts > tray_attempt_limit) return;
        if (++tray_attempts <= tray_attempt_limit) return add_tray();
        if (IsWindowVisible(hwnd)) return;
        if (backend && backend->busy_reason()) show_window();
        else quit(0);
    }
    void remove_tray() {
        if (!tray) return;
        NOTIFYICONDATAW n = tray_data();
        Shell_NotifyIconW(NIM_DELETE, &n);
        tray = false;
    }
    // A Windows notification from the tray icon (title up to 63, text up to 255 characters).
    bool notify(Balloon kind, const std::wstring& title, const std::wstring& text) {
        if (!tray) return false;
        NOTIFYICONDATAW n = tray_data();
        n.uFlags = NIF_INFO;
        n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
        wcsncpy_s(n.szInfoTitle, title.c_str(), _TRUNCATE);
        wcsncpy_s(n.szInfo, text.c_str(), _TRUNCATE);
        if (!Shell_NotifyIconW(NIM_MODIFY, &n)) return false;
        balloon = kind;
        return true;
    }
    void on_balloon_click() {
        if (balloon == Balloon::update) request_update_restart();
        else show_window();
    }
    void tray_menu(POINT pt) {
        if (quitting || asking) return;
        // Refresh from the agent's local notice. Keep the timer from closing SixM while TrackPopupMenu pumps messages.
        asking = true;
        check_update_notice();
        const auto offered = tray_ready;
        HMENU m = CreatePopupMenu();
        if (!offered.empty()) AppendMenuW(m, MF_STRING, kTrayUpdate, (L"Update SixM to " + offered).c_str());
        AppendMenuW(m, MF_STRING, kTrayOpen, L"Open SixM");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, kTrayQuit, L"Quit SixM");
        SetForegroundWindow(hwnd);
        const UINT chosen = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        PostMessageW(hwnd, WM_NULL, 0, 0); // the menu closes properly when the user clicks elsewhere
        DestroyMenu(m);
        asking = false;
        if (quitting) return;
        if (chosen == kTrayOpen) show_window();
        else if (chosen == kTrayQuit) request_quit();
        else if (chosen == kTrayUpdate && tray_ready == offered && !offered.empty()) request_update_restart(false, true);
    }
    void quit(int code) {
        exit_code = code;
        quitting = true;
        DestroyWindow(hwnd);
    }
    // Quitting ends the game client and a running Prepare (backend shutdown): ask first while one runs.
    void request_quit() {
        const char* why = backend ? backend->busy_reason() : nullptr;
        if (!why || std::string_view(why) == "game_open") return quit(0);  // the game stays open without SixM
        if (asking) return show_window();
        const std::wstring what = std::string_view(why) == "setup" ? L"SixM is still preparing your game copy. Quitting stops it."
                                : std::string_view(why) == "game" ? L"You are in a game. Quitting SixM closes it and takes you out of the server."
                                                                  : L"The local test server is running. Quitting SixM stops it.";
        show_window();
        asking = true;
        const int choice = MessageBoxW(hwnd, (what + L"\n\nQuit SixM anyway?").c_str(), L"SixM Launcher",
                                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        asking = false;
        if (choice == IDYES && !quitting) quit(0);
    }
    // Restart to update (tray menu or the update notification). With nothing running it restarts at once; otherwise
    // the player chooses: now (ending the game or Prepare), once it ends, or not now.
    // `required` (0.2.41.1): a server refused this SixM as too old ("Update required"). The update agent installs what
    // it downloaded when the launcher exits with 75, or checks again on the next start, so this restarts even before
    // update-ready.json exists. Only an installed launcher (started by the agent) can.
    void request_update_restart(bool required = false, bool from_tray = false) {
        if (quitting || asking) return;
        if ((from_tray ? tray_ready : update_ready).empty() && !(required && !install_root.empty())) return show_window();
        const char* why = backend ? backend->busy_reason() : nullptr;
        if (!why) {
            if (from_tray) notify(Balloon::info, L"Installing SixM " + tray_ready, L"Download verified. SixM will reopen after installation.");
            return quit(kExitRestartToUpdate);
        }
        if (from_tray) {
            const std::string_view busy(why);
            const auto message = busy == "game_open" || busy == "game" ? L"Close the game to update."
                               : busy == "setup" ? L"Wait for game preparation to finish, then try again."
                                                 : L"Stop the local server to update.";
            asking = true;
            MessageBoxW(hwnd, message, L"Update SixM", MB_OK | MB_ICONINFORMATION);
            asking = false;
            return;
        }
        // 0.2.43: a game left open (Leave Online) keeps SixM's files in use; the update waits until it is closed.
        if (std::string_view(why) == "game_open") {
            show_window();
            asking = true;
            MessageBoxW(hwnd, L"The game is still open. SixM restarts to update when you close it.", L"SixM Launcher", MB_OK | MB_ICONINFORMATION);
            asking = false;
            if (quitting) return;
            restart_after_session = true;
            deferred_reason = why;
            send_update_banner();
            return;
        }
        const bool setup = std::string_view(why) == "setup", game = std::string_view(why) == "game";
        const std::wstring what = setup ? L"SixM is still preparing your game copy. Restarting now stops it."
                                : game  ? L"You are in a game. Restarting now closes it and takes you out of the server."
                                        : L"The local test server is running. Restarting now stops it.";
        const std::wstring later = setup ? L"when it has finished" : game ? L"when you leave the game" : L"when it stops";
        show_window();
        asking = true;
        const std::wstring ready = update_ready.empty() ? L"A SixM update is needed for this server." : L"SixM " + update_ready + L" is ready to install.";
        const int choice = MessageBoxW(hwnd, (ready + L"\n\n" + what +
                                              L"\n\nYes: restart and update now\nNo: update " + later + L"\nCancel: not now").c_str(),
                                       L"SixM Launcher", MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);
        asking = false;
        if (quitting) return;
        if (choice == IDYES) quit(kExitRestartToUpdate);
        else if (choice == IDNO) {
            restart_after_session = true;
            deferred_reason = why;
            send_update_banner();
        }
    }
    // The in-window banner: the same state as the tray item and the notification (update_notice.hpp).
    Value update_banner_json() const {
        const auto b = sixm::launcher::update_banner(update_ready, restart_after_session ? deferred_reason.c_str() : nullptr);
        return Value::object({{"show", Value(b.show)}, {"version", Value(b.version)}, {"message", Value(b.message)},
                              {"deferred", Value(b.deferred)},
                              {"trouble", trouble.show ? Value::object({{"version", Value(trouble.version)}, {"problem", Value(trouble.problem)}}) : Value()},
                              {"agent", facts.agent.known ? Value::object({{"state", Value(facts.agent.state)}, {"newest", Value(facts.agent.newest)},
                                                                           {"problem", Value(facts.agent.problem)}, {"ok_at", Value(facts.agent.ok_at)}}) : Value()}});
    }
    void send_update_banner() {
        if (!host) return;
        const auto b = sixm::launcher::update_banner(update_ready, restart_after_session ? deferred_reason.c_str() : nullptr);
        const std::string key = b.version + "|" + b.deferred + "|" + (trouble.show ? "!" : "") + trouble.version + "|" + trouble.problem +
                                "|" + facts.agent.state + "|" + facts.agent.newest + "|" + facts.agent.ok_at;
        if (key == banner_sent) return;
        banner_sent = key;
        (void)host->emit("launcher.update", update_banner_json());
    }
    // In the tray with an update downloaded and nothing running: install it now, silently (TrayUpdate). Checked when the
    // notice is read and once a second, so a game or Prepare that ends while SixM is in the tray is followed by the install.
    void check_tray_update() {
        if (quitting || asking || !backend || tray_ready.empty()) return;
        const bool on_screen = hwnd && IsWindowVisible(hwnd);
        if (sixm::launcher::tray_update(true, tray_allowed, on_screen, backend->busy_reason()) == sixm::launcher::TrayUpdate::install_now) {
            std::string version;
            for (wchar_t ch : tray_ready) version.push_back(static_cast<char>(ch)); // digits and dots (version_from_notice)
            backend->note("update", "installing SixM " + version + " from the tray");
            quit(kExitInstallInTray);
        }
    }
    // Once a second: a deferred restart to update happens as soon as nothing is running any more.
    void check_deferred_restart() {
        if (!restart_after_session || asking || quitting || !backend) return;
        if (update_ready.empty()) { // the update went away (installed elsewhere)
            restart_after_session = false;
            deferred_reason.clear();
            send_update_banner();
            return;
        }
        if (!backend->busy_reason()) quit(kExitRestartToUpdate);
    }
    // The update agent writes <install>\update-ready.json when a signed update is downloaded and waiting, and
    // <install>\update-failed.json when installing one failed (this launcher is the old version, restarted).
    void check_update_notice() {
        if (install_root.empty()) return;
        // A Repair that could not finish (tools/setup/SixM.cs): its reason, once.
        const fs::path repair_file = fs::path(install_root) / L"repair-failed.json";
        if (std::error_code ec; fs::exists(repair_file, ec)) {
            std::string text;
            {
                std::ifstream in(repair_file, std::ios::binary);
                char buffer[1200] = {};
                in.read(buffer, sizeof buffer - 1);
                text.assign(buffer, static_cast<std::size_t>(in.gcount()));
            }
            const auto doc = ui::json::parse(text);
            std::string reason = doc && doc->is_object() ? doc->get_string("reason") : std::string();
            if (reason.empty() || reason.size() > 600) reason = "SixM could not repair its files. Install SixM again from " SERVICE_SITE_NAME ".";
            std::wstring wreason;
            for (unsigned char ch : reason) wreason.push_back(ch >= 32 && ch < 127 ? static_cast<wchar_t>(ch) : L' ');
            if (backend) backend->note("repair", "Repair SixM did not finish: " + reason);
            if (notify(Balloon::info, L"SixM could not repair its files", wreason)) fs::remove(repair_file, ec);
        }
        const fs::path completed = fs::path(install_root) / L"update-complete.json";
        if (std::error_code ec; fs::exists(completed, ec)) {
            const auto version = read_version_file(completed);
            if (version != L"" SIXM_LAUNCHER_BUILD || notify(Balloon::info, L"Updated to " + version, L"SixM is ready to play."))
                fs::remove(completed, ec);
        }
        const fs::path failed_file = fs::path(install_root) / L"update-failed.json";
        if (const std::wstring failed = read_version_file(failed_file); !failed.empty() || fs::exists(failed_file)) {
            std::error_code ec;
            if (failed == L"" SIXM_LAUNCHER_BUILD) fs::remove(failed_file, ec); // another agent installed it after all
            else if (notify(Balloon::info, L"SixM could not update" + (failed.empty() ? L"" : L" to " + failed),
                       L"Installation did not finish. Close the game and other SixM windows. Try again from the tray. Log: %TEMP%\\SixM-setup.log"))
                fs::remove(failed_file, ec);
        }
        if (!fs::exists(fs::path(install_root) / L"update-ready.json")) {
            update_ready.clear();
            tray_ready.clear();
            send_update_banner();
            return;
        }
        std::string notice;
        {
            std::ifstream in(fs::path(install_root) / L"update-ready.json", std::ios::binary);
            char buffer[600] = {};
            in.read(buffer, sizeof buffer - 1);
            notice.assign(buffer, static_cast<std::size_t>(in.gcount()));
        }
        const std::wstring v = sixm::launcher::offered_update(sixm::launcher::version_from_notice(notice), L"" SIXM_LAUNCHER_BUILD);
        tray_ready = v;
        tray_allowed = sixm::launcher::tray_install_allowed(notice);
        if (v.empty() || sixm::launcher::silent_notice(notice)) {
            update_ready.clear();
            send_update_banner();
            return;
        }
        check_tray_update(); // in the tray with nothing running: installs now, before any notification
        if (quitting) return;
        update_ready = v;
        send_update_banner(); // the banner appears with the notification below
        if (notified_version != v &&
            notify(Balloon::update, L"SixM " + v + L" is ready", L"Click here to restart SixM and update. It also updates the next time SixM starts."))
            notified_version = v;
    }
    std::unique_ptr<ui::Host> host;
    std::unique_ptr<sixm_launcher::Backend> backend;
    std::optional<ui::ViewId> view;
    bool mouse_inside = false, capturing = false;
    HCURSOR cursor = LoadCursor(nullptr, IDC_ARROW);
    bool selftest_done = false, selftest_ok = false;
    bool capture_requested = false;
    std::string page, scenario;
    bool selftest = false;
    float forced_scale = 0; // --scale: simulate a DPI scale (screenshots)
    float scale() const { return forced_scale > 0 ? forced_scale : static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f; }

    ui::Rect client_rect() const {
        RECT rc;
        GetClientRect(hwnd, &rc);
        return {0, 0, std::max<int>(rc.right, 1), std::max<int>(rc.bottom, 1)};
    }
    void layout() {
        if (view) (void)host->set_bounds(*view, client_rect());
    }
    // ---- the browser engine, the backend and the launcher view, and starting them again ----------------------------
    // After a force-ended or crashed launcher, WebView2 processes of it can stay and leave a new launcher with an empty
    // window (no page). Before the start such left-overs are ended; if the view still fails or does not come up, the
    // engine is started once more in a fresh folder, and then the player gets a clear error instead of a blank window.
    struct UiOptions {
        fs::path profile, exe;
        std::string development_profile;
        bool overlay = true, manages_startup = false, devtools = false, hidden = false, catalogue_report = false;
    } ui_options;
    int ui_attempt = 0, webview_ended = 0;
    bool ui_ready_once = false, ui_restart_posted = false, ui_stopping = false;
    ui::ViewState ui_state = ui::ViewState::creating;
    std::chrono::steady_clock::duration ui_waited{};
    std::chrono::steady_clock::time_point ui_checked{};
    std::string ui_failure;
    fs::path fresh_user_data; // the second attempt's WebView2 folder, removed at exit

    enum class UiStart { ok, retry, fatal };
    UiStart start_ui(std::string& error) {
        ui::HostConfig cfg;
        cfg.window = hwnd;
        cfg.content = std::make_shared<ui::DirectoryContentProvider>(ui_options.exe / "launcher_ui");
        cfg.developer_tools = ui_options.devtools;
        // Only the off-screen test and screenshot windows stay fully active; a launcher hidden in the tray is throttled
        // like any hidden window, and its auto refresh pauses (Backend::tick).
        cfg.keep_active_when_occluded = ui_options.hidden;
        cfg.startup_timeout = std::chrono::seconds(20);
        // msix_ui's own diagnostics (a posted task that threw) in the launcher log, beside Backend::fault's lines.
        cfg.diagnostic_log = [this](const std::string& message) {
            std::fprintf(stderr, "%s\n", message.c_str());
            if (backend) backend->note("ui", message);
        };
        if (ui_attempt > 0) {
            // A fresh folder: the default one (i-<pid>) may still be held by a browser process of the first attempt.
            const auto base = sixm::launcher::webview_base_dir();
            if (!base.empty()) {
                fresh_user_data = base / (L"i-" + std::to_wstring(GetCurrentProcessId()) + L"-r" + std::to_wstring(ui_attempt));
                std::error_code ec;
                fs::remove_all(fresh_user_data, ec);
                cfg.user_data_dir = fresh_user_data;
            }
        }
        auto created = ui::Host::create(std::move(cfg), this);
        if (!created) {
            error = created.error().message;
            return UiStart::retry;
        }
        host = std::move(created).value();
        {
            std::ifstream f(ui_options.exe / "launcher_ui" / "launcher" / "manifest.json", std::ios::binary);
            std::stringstream ss;
            ss << f.rdbuf();
            auto m = ui::parse_manifest_text(ss.str());
            if (!m || !host->register_resource(m.value())) {
                error = "launcher_ui\\manifest.json is missing or invalid.";
                return UiStart::fatal;
            }
        }
        backend = std::make_unique<sixm_launcher::Backend>(*host, hwnd, ui_options.profile, ui_options.exe, ui_options.development_profile,
                                                           ui_options.overlay, selftest, ui_options.manages_startup);
        if (!backend->register_methods()) {
            error = "the launcher's methods could not be registered.";
            return UiStart::fatal;
        }
        if (webview_ended)
            backend->note("launcher", "Ended " + std::to_string(webview_ended) +
                                          " WebView2 processes left over from a SixM launcher that had stopped.");
        if (ui_attempt > 0)
            backend->note("launcher", "The launcher window did not start (" + ui_failure + "); started it again in a fresh WebView2 folder.");
        register_methods();
        ui_state = ui::ViewState::creating;
        ui_waited = {};
        ui_checked = std::chrono::steady_clock::now();
        if (!open(error)) return UiStart::retry;
        return UiStart::ok;
    }
    // Ends the backend, the view and the browser engine (in that order, as at exit).
    void stop_ui() {
        ui_stopping = true;
        if (backend) backend->shutdown();
        view.reset();
        host.reset();
        backend.reset();
        ui_stopping = false;
    }
    void schedule_ui_restart(std::string why) {
        if (ui_ready_once || ui_restart_posted || quitting) return;
        ui_failure = std::move(why);
        ui_restart_posted = PostMessageW(hwnd, kRestartUi, 0, 0) != FALSE;
    }
    // The first start (and, if the engine could not even be created, one more in a fresh folder).
    void begin_ui() {
        std::string error;
        UiStart started = start_ui(error);
        if (started == UiStart::retry && ui_attempt == 0) {
            ui_failure = error;
            std::fprintf(stderr, "launcher window did not start: %s\n", ui_failure.c_str());
            stop_ui();
            webview_ended += sixm::launcher::end_orphaned_webview(true);
            ++ui_attempt;
            error.clear();
            started = start_ui(error);
        }
        if (started == UiStart::ok) return;
        ui_failure = error;
        fail_ui(started == UiStart::retry);
    }
    // kRestartUi (posted: the Host is never destroyed inside its own callback).
    void restart_ui() {
        ui_restart_posted = false;
        if (ui_ready_once || quitting) return;
        std::fprintf(stderr, "launcher window did not start: %s\n", ui_failure.c_str());
        stop_ui();
        webview_ended += sixm::launcher::end_orphaned_webview(true);
        if (++ui_attempt > 1) return fail_ui(true);
        begin_ui();
    }
    // The window cannot show the launcher: say so and end (exit code 3), rather than leave an empty window.
    void fail_ui(bool webview) {
        std::fprintf(stderr, "launcher window failed: %s\n", ui_failure.c_str());
        // First end the engine and the backend: the message box below runs a message loop, and nothing may start the
        // view again (or report it) meanwhile.
        quitting = true;
        stop_ui();
        if (!ui_options.hidden && !selftest && IsWindowVisible(hwnd)) {
            const std::wstring detail(ui_failure.begin(), ui_failure.end()); // ASCII (HRESULT text, msix_ui messages)
            const std::wstring text =
                webview ? L"SixM could not show its window: Microsoft Edge WebView2, which draws the launcher, did not start.\n\n"
                          L"Details: " + detail + L"\n\n"
                          L"SixM already closed WebView2 processes left over from an earlier SixM and tried again. Restart "
                          L"your PC and start SixM again. If this keeps happening, repair the Microsoft Edge WebView2 Runtime "
                          L"in Settings > Apps > Installed apps."
                        : L"SixM could not start: " + detail;
            MessageBoxW(hwnd, text.c_str(), L"SixM Launcher", MB_ICONERROR);
        }
        quit(3);
    }
    // Once a second: a view that does not come up while the window is on screen (time in the tray does not count, so a
    // launcher started at sign-in is checked once it is opened).
    void check_ui_start() {
        if (ui_ready_once || ui_restart_posted || quitting || !host) return;
        const auto now = std::chrono::steady_clock::now();
        if (IsWindowVisible(hwnd) && !IsIconic(hwnd)) ui_waited += now - ui_checked;
        ui_checked = now;
        if ((ui_state == ui::ViewState::creating || ui_state == ui::ViewState::recovering) && ui_waited > kViewCreateLimit)
            schedule_ui_restart("the launcher view was not created within 25 seconds");
        else if (ui_waited > kViewReadyLimit)
            schedule_ui_restart("the launcher page did not load within 60 seconds");
    }
    void register_methods() {
        (void)host->register_method("launcher.official_selection", {}, [this](const ui::RequestInfo&, const Value&, ui::Responder r) {
            r.resolve(Value(official_pending));
        });
        (void)host->register_method("launcher.official_presented", {}, [this](const ui::RequestInfo&, const Value&, ui::Responder r) {
            if (official_pending) {
                official_pending = false;
                // A local, read-only diagnostic for Windows shell activation and accessibility.
                SetPropW(hwnd, L"SixM.OfficialPresented", reinterpret_cast<HANDLE>(
                    reinterpret_cast<ULONG_PTR>(GetPropW(hwnd, L"SixM.OfficialPresented")) + 1));
            }
            r.resolve();
        });
        ui::MethodOptions any;
        any.params = ui::Schema::compile_text(R"({"type":"object","additionalProperties":false,"properties":{
            "ok":{"type":"boolean"},"detail":{"type":"string","maxLength":2000}}})").value();
        (void)host->register_method("launcher.selftest_result", any, [this](const ui::RequestInfo&, const Value& p, ui::Responder r) {
            if (!selftest) return void(r.reject("not_selftest", "self-test mode is off"));
            selftest_ok = p.get_bool("ok");
            std::printf("selftest %s: %s\n", selftest_ok ? "PASS" : "FAIL", p.get_string("detail").c_str());
            selftest_done = true;
            r.resolve();
        });
        (void)host->register_method("launcher.trace", any, [this](const ui::RequestInfo&, const Value& p, ui::Responder r) {
            if (selftest || ui_options.catalogue_report) std::printf("  step: %s\n", p.get_string("detail").c_str());
            r.resolve();
        });
        (void)host->register_method("launcher.capture_ready", {}, [this](const ui::RequestInfo&, const Value&, ui::Responder r) {
            capture_requested = true;
            r.resolve();
        });
        // The update banner: its state when the page loads (later changes arrive as "launcher.update"), and its Restart
        // button, which does what the tray item "Restart to update" does.
        (void)host->register_method("launcher.update_state", {}, [this](const ui::RequestInfo&, const Value&, ui::Responder r) {
            r.resolve(update_banner_json());
        });
        // {"required":true}: the "Update required" join message's button (0.2.41.1). Resolves false when this launcher
        // cannot restart into an update (not installed by SixM Setup): the page then says to reinstall or restart it.
        ui::MethodOptions restart;
        restart.params = ui::Schema::compile_text(sixm::launcher::restart_params).value();
        (void)host->register_method("launcher.restart_to_update", restart, [this](const ui::RequestInfo&, const Value& params, ui::Responder r) {
            const bool required = params.is_object() && params.get_bool("required", false);
            const bool can = !update_ready.empty() || (required && !install_root.empty());
            r.resolve(Value(can));
            if (can) PostMessageW(hwnd, kUpdateRestart, required ? 1 : 0, 0);
        });
        // 0.2.43 Repair SixM: only an installed launcher (its update agent reinstalls the release), and never while a game,
        // Prepare or the local server runs (their files would change under them).
        (void)host->register_method("launcher.repair_files", {}, [this](const ui::RequestInfo&, const Value&, ui::Responder r) {
            if (install_root.empty()) {
                r.resolve(Value::object({{"ok", Value(false)}, {"reason", Value("This copy of SixM was not installed by SixM Setup: install SixM again from " SERVICE_SITE_NAME ".")}}));
                return;
            }
            if (const char* why = backend ? backend->busy_reason() : nullptr) {
                r.resolve(Value::object({{"ok", Value(false)}, {"reason", Value(std::string_view(why) == "setup" ? "Wait for Prepare to finish, then choose Repair again."
                                                                                     : std::string_view(why).rfind("game", 0) == 0 ? "Close the game first (also after Leave Online it stays open), then choose Repair again."
                                                                                                                       : "Stop the local server, then choose Repair again.")}}));
                return;
            }
            r.resolve(Value::object({{"ok", Value(true)}}));
            PostMessageW(hwnd, kRepairFiles, 0, 0);
        });
    }

    bool open(std::string& error) {
        ui::ViewConfig c;
        c.resource_id = "launcher";
        c.bounds = client_rect();
        c.scale = scale();
        c.transparent = false; // the page paints the whole window
        std::string q;
        if (selftest) {
            q += "selftest=1&";
            // B006 detection fixtures copied beside the exe (percent-encoded path).
            wchar_t self[MAX_PATH];
            GetModuleFileNameW(nullptr, self, MAX_PATH);
            const std::wstring dir = (fs::path(self).parent_path() / L"launcher_fixtures").wstring();
            std::string enc;
            for (wchar_t ch : dir) {
                if (ch < 128 && (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.')) enc += static_cast<char>(ch);
                else if (ch < 128) {
                    char b[4];
                    std::snprintf(b, sizeof b, "%%%02X", static_cast<unsigned>(ch));
                    enc += b;
                }
            }
            q += "fixtures=" + enc + "&";
        }
        if (!page.empty()) q += "page=" + page + "&";
        if (!scenario.empty()) q += "scenario=" + scenario + "&";
        if (!q.empty()) q.pop_back();
        c.query = q;
        auto v = host->create_view(c);
        if (!v) {
            error = v.error().message;
            return false;
        }
        view = v.value();
        // 0.2.43.2 (a player's bug report: after a PC restart part of the desktop stopped responding until SixM's background
        // task was ended): started in the tray, the window stays hidden but WebView2's own layered input window was shown
        // where the launcher would open (Chrome_WidgetWin_1, WS_EX_LAYERED | WS_EX_NOACTIVATE) and took the clicks there.
        // The view stays hidden, as after Close to tray, until the window is opened (show_window).
        if (started_hidden) (void)host->set_visible(*view, false);
        else (void)host->focus(*view);
        return true;
    }

    // HostEvents
    void on_view_state(ui::ViewId v, ui::ViewState s) override {
        if (ui_stopping) return;
        ui_state = s; // the launcher's only view (its first "creating" comes before create_view returns its id)
        if (s == ui::ViewState::ready) ui_ready_once = true;
        if (view == v && s == ui::ViewState::failed) std::fprintf(stderr, "launcher view failed\n"); // on_view_failure follows
        if (view == v && s == ui::ViewState::closed) PostQuitMessage(0); // the page closed itself
    }
    void on_view_failure(ui::ViewId, ui::FailureKind k, bool recovering) override {
        std::fprintf(stderr, "view failure: %s (%s)\n", ui::to_string(k), recovering ? "recovering" : "gave up");
        if (!ui_stopping && !recovering) schedule_ui_restart(std::string("WebView2 ") + ui::to_string(k));
    }
    void on_security_event(const ui::SecurityEvent& e) override {
        std::fprintf(stderr, "security %s: %s\n", e.kind.c_str(), e.detail.c_str());
    }
    void on_cursor(ui::ViewId, void* c) override {
        if (c) {
            cursor = static_cast<HCURSOR>(c);
            if (mouse_inside) SetCursor(cursor);
        }
    }

    void mouse(UINT msg, WPARAM wp, LPARAM lp) {
        if (!view) return;
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) ScreenToClient(hwnd, &pt);
        if (!mouse_inside && msg == WM_MOUSEMOVE) {
            mouse_inside = true;
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
        }
        ui::MouseEvent e;
        e.x = pt.x;
        e.y = pt.y;
        e.modifiers = ui::current_modifiers();
        switch (msg) {
        case WM_MOUSEMOVE: e.kind = ui::MouseEventKind::move; break;
        case WM_LBUTTONDOWN: e.kind = ui::MouseEventKind::down; e.button = ui::MouseButton::left; break;
        case WM_LBUTTONUP: e.kind = ui::MouseEventKind::up; e.button = ui::MouseButton::left; break;
        case WM_RBUTTONDOWN: e.kind = ui::MouseEventKind::down; e.button = ui::MouseButton::right; break;
        case WM_RBUTTONUP: e.kind = ui::MouseEventKind::up; e.button = ui::MouseButton::right; break;
        case WM_MBUTTONDOWN: e.kind = ui::MouseEventKind::down; e.button = ui::MouseButton::middle; break;
        case WM_MBUTTONUP: e.kind = ui::MouseEventKind::up; e.button = ui::MouseButton::middle; break;
        case WM_MOUSEWHEEL: e.kind = ui::MouseEventKind::wheel; e.wheel_delta = GET_WHEEL_DELTA_WPARAM(wp); break;
        case WM_MOUSEHWHEEL: e.kind = ui::MouseEventKind::hwheel; e.wheel_delta = GET_WHEEL_DELTA_WPARAM(wp); break;
        case WM_MOUSELEAVE:
            mouse_inside = false;
            e.kind = ui::MouseEventKind::leave;
            break;
        default: return;
        }
        if (e.kind == ui::MouseEventKind::down) {
            capturing = true;
            SetCapture(hwnd);
            (void)host->focus(*view);
        } else if (e.kind == ui::MouseEventKind::up && capturing) {
            capturing = false;
            ReleaseCapture();
        }
        (void)host->send_mouse(*view, e);
    }
    bool key(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_KEYDOWN && wp == VK_F12 && GetKeyState(VK_CONTROL) < 0) return false;
        if (auto e = ui::key_event_from_win32(msg, wp, lp)) {
            if (host->focused_view()) (void)host->send_key(*e);
            return true;
        }
        return false;
    }
};

App* g_app = nullptr;

// An exception that ended one window message or one turn of the message loop: reported (Backend::fault: the log,
// Diagnostics and the page), never out of the window procedure. Leaving it there ends the launcher, and with it the
// game client in its kill-on-close job: on 2026-12-16 a std::bad_alloc (Windows out of commit) did exactly that.
void report_fault(const char* where, std::exception_ptr error) noexcept {
    std::fprintf(stderr, "launcher fault in %s\n", where);
    if (g_app && g_app->backend) g_app->backend->fault(where, error);
}

LRESULT window_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    try {
        return window_message(hwnd, msg, wp, lp);
    } catch (...) {
        report_fault("the launcher window", std::current_exception());
        return 0;
    }
}

LRESULT window_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = g_app;
    if (app && app->taskbar_created && msg == app->taskbar_created) {
        app->on_taskbar_created();
        return 0;
    }
    if (app && app->host) {
        switch (msg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_MOUSELEAVE: app->mouse(msg, wp, lp); return 0;
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_CHAR:
            if (app->key(msg, wp, lp)) return 0;
            break;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(app->cursor);
                return TRUE;
            }
            break;
        case WM_SIZE: app->layout(); break;
        case WM_DPICHANGED: {
            // Moved to a monitor with another scale (or the scale changed): take the size
            // Windows suggests and re-rasterize the page at the new scale.
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            if (app->view && app->forced_scale <= 0) (void)app->host->set_scale(*app->view, HIWORD(wp) / 96.0f);
            app->layout();
            return 0;
        }
        case WM_SETFOCUS:
            if (app->view) (void)app->host->focus(*app->view);
            break;
        case kTrayMessage: {
            // NOTIFYICON_VERSION_4 sends both the plain mouse message and its version-4 meaning (WM_RBUTTONUP then
            // WM_CONTEXTMENU, WM_LBUTTONUP then NIN_SELECT): handle one of each pair only.
            const UINT event = LOWORD(lp);
            if (event == NIN_BALLOONUSERCLICK) app->on_balloon_click();
            else if (app->tray_v4) {
                if (event == NIN_SELECT || event == NIN_KEYSELECT) app->show_window();
                else if (event == WM_CONTEXTMENU) app->tray_menu(POINT{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)});
            } else if (event == WM_LBUTTONUP) app->show_window();
            else if (event == WM_RBUTTONUP) {
                POINT pt;
                GetCursorPos(&pt);
                app->tray_menu(pt);
            }
            return 0;
        }
        case WM_CLOSE:
            // With Start with Windows, closing keeps SixM in the tray (Quit SixM there ends it).
            if (!app->quitting && app->tray && app->backend && app->backend->background_enabled()) {
                app->hide_to_tray();
                if (!app->told_hidden) {
                    app->told_hidden = true;
                    app->notify(App::Balloon::info, L"SixM is still running",
                                L"It keeps running in the tray so it can tell you about updates. "
                                L"Right-click the icon to quit, or turn off Start with Windows in Settings.");
                }
                return 0;
            }
            break;
        case WM_TIMER:
            if (wp == 1 && app->backend) {
                if (app->show_request && WaitForSingleObject(app->show_request, 0) == WAIT_OBJECT_0) app->show_window();
                if (app->profile_show && WaitForSingleObject(app->profile_show, 0) == WAIT_OBJECT_0) app->show_window();
                app->check_ui_start();
                static int ticks = 0;
                if (++ticks % 30 == 1) {
                    app->check_update_notice();
                    app->check_update_health();
                }
                if (app->official_link && WaitForSingleObject(app->official_link, 0) == WAIT_OBJECT_0) {
                    app->official_pending = true;
                    app->show_window();
                    (void)app->host->emit("launcher.official_link", Value{});
                }
                app->backend->tick();
                app->retry_tray();
                app->check_deferred_restart();
                app->check_tray_update();
            }
            return 0;
        default: break;
        }
    }
    switch (msg) {
    case kRestartUi:
        if (app) app->restart_ui();
        return 0;
    case kUpdateRestart:
        if (app && !app->quitting) app->request_update_restart(wp != 0);
        return 0;
    case kRepairFiles:
        if (app && !app->quitting) app->quit(kExitRepairFiles);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
        const UINT dpi = GetDpiForWindow(hwnd);
        mm->ptMinTrackSize = {MulDiv(760, static_cast<int>(dpi), 96), MulDiv(520, static_cast<int>(dpi), 96)};
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH b = CreateSolidBrush(kPlum);
        FillRect(reinterpret_cast<HDC>(wp), &rc, b);
        DeleteObject(b);
        return 1;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

fs::path exe_dir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return fs::path(p).parent_path();
}

fs::path default_profile() {
    PWSTR local = nullptr;
    fs::path p;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) p = local;
    CoTaskMemFree(local);
    return p / L"" SERVICE_FOLDER / L"Launcher";
}

bool save_bmp(HWND hwnd, const std::wstring& path) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    HDC wdc = GetDC(hwnd);
    HDC mem = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    SelectObject(mem, bmp);
    PrintWindow(hwnd, mem, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
    BITMAPINFOHEADER bi{sizeof bi, rc.right, -rc.bottom, 1, 32, BI_RGB};
    std::vector<std::uint8_t> px(static_cast<std::size_t>(rc.right) * rc.bottom * 4);
    GetDIBits(mem, bmp, 0, rc.bottom, px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
    BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi};
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(&fh), sizeof fh);
    f.write(reinterpret_cast<const char*>(&bi), sizeof bi);
    f.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd, wdc);
    return static_cast<bool>(f);
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show_cmd) {
    // Console output for --selftest / --screenshot when started from a terminal.
    const DWORD out_type = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if (out_type != FILE_TYPE_DISK && out_type != FILE_TYPE_PIPE && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
    setvbuf(stdout, nullptr, _IONBF, 0);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const bool official_link = argc == 2 && std::wstring(argv[1]) == L"--select-official-online";
    bool selftest = false, offscreen = false, devtools = false, overlay = true, background = false;
    std::wstring screenshot;
    fs::path profile;
    std::string page, scenario, development_profile;
    int size_w = 0, size_h = 0;
    float forced_scale = 0;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        auto next = [&]() -> std::wstring { return i + 1 < argc ? argv[++i] : L""; };
        auto narrow = [](const std::wstring& w) {
            std::string s;
            for (wchar_t ch : w) s.push_back(ch < 128 ? static_cast<char>(ch) : '?'); // option values are ASCII
            return s;
        };
        if (a == L"--select-official-online") { if (!official_link) return 2; }
        else if (a == L"--background") background = true;
        else if (a == L"--selftest") selftest = true;
        else if (a == L"--offscreen") offscreen = true;
        else if (a == L"--devtools") devtools = true;
        else if (a == L"--no-overlay") overlay = false;
        else if (a == L"--screenshot") screenshot = next();
        else if (a == L"--profile") profile = next();
        else if (a == L"--development-profile") {
            development_profile = narrow(next());
            if (development_profile != "A" && development_profile != "B") return 2;
        }
        else if (a == L"--page") page = narrow(next());
        else if (a == L"--scenario") scenario = narrow(next());
        else if (a == L"--size") { // test: client size in DIPs, e.g. 1024x640
            const std::wstring v = next();
            const auto x = v.find(L'x');
            if (x != std::wstring::npos) {
                size_w = std::clamp(_wtoi(v.substr(0, x).c_str()), 640, 3840);
                size_h = std::clamp(_wtoi(v.substr(x + 1).c_str()), 400, 2160);
            }
        } else if (a == L"--scale") { // test: render as if at this DPI scale, e.g. 1.5
            forced_scale = std::clamp(static_cast<float>(_wtof(next().c_str())), 1.0f, 3.0f);
        }
    }
    LocalFree(argv);
    App app;
    if (argc == 1 || official_link || (argc == 2 && background)) {
        auto root = exe_dir();
        if (root.filename().wstring().rfind(L"release-", 0) == 0) root = root.parent_path();
        const auto id = std::to_wstring(std::hash<std::wstring>{}(root.wstring()));
        app.show_request = CreateEventW(nullptr, FALSE, FALSE, (L"Local\\SixM-launcher-show-" + id).c_str());
        const auto name = L"Local\\SixM-official-selection-" + id;
        app.official_link = CreateEventW(nullptr, FALSE, FALSE, name.c_str());
        const bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
        if (!app.official_link) return 2;
        if (existing) {
            // SixM already runs (perhaps in the tray): show it (or select the official server) and leave. Both are a
            // handover (4): the update agent that started this one installs nothing, the running one's agent does.
            if (official_link) {
                AllowSetForegroundWindow(ASFW_ANY); // the running launcher may bring its window to the front
                return !SetEvent(app.official_link) ? 2 : kExitHandedOver;
            }
            // A start at sign-in leaves the running one as it is (in the tray); the player's own start shows it.
            if (!background && app.show_request) {
                AllowSetForegroundWindow(ASFW_ANY);
                SetEvent(app.show_request);
            }
            return kExitHandedOver;
        }
        app.official_pending = official_link;
        if (fs::exists(root / L"sixm.exe")) {
            app.install_root = root.wstring();
            app.agent = open_agent(root);
        }
    }
    // Automated runs never touch the user's real launcher profile.
    bool temp_profile = false; // deleted at exit; a --profile folder never is
    if (profile.empty() && (selftest || !screenshot.empty())) {
        temp_profile = true;
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        profile = fs::path(tmp) / (L"sixm_launcher_test_" + std::to_wstring(GetCurrentProcessId()));
        std::error_code ec;
        fs::remove_all(profile, ec); // a leftover from an earlier run with the same process id
    }
    if (profile.empty()) {
        profile = default_profile();
        if (!development_profile.empty()) profile /= "development-" + development_profile;
    }

    profile = fs::absolute(profile);
    // One launcher per profile folder: a second start with the same profile shows the running one and ends (as the
    // install-wide events above do for a plain start). A temporary test profile is per process and needs none.
    if (!temp_profile) {
        app.profile_show = CreateEventW(nullptr, FALSE, FALSE, sixm::launcher::profile_show_event_name(profile).c_str());
        SetLastError(ERROR_SUCCESS);
        app.profile_lock = CreateMutexW(nullptr, FALSE, sixm::launcher::profile_mutex_name(profile).c_str());
        const DWORD error = GetLastError();
        if (error == ERROR_ALREADY_EXISTS || (!app.profile_lock && error == ERROR_ACCESS_DENIED)) {
            std::fprintf(stderr, "SixM Launcher already runs with this profile: %ls\n", profile.c_str());
            if (!background && !selftest && !offscreen && screenshot.empty() && app.profile_show) {
                AllowSetForegroundWindow(ASFW_ANY); // the running launcher may bring its window to the front
                SetEvent(app.profile_show);
            }
            return kExitHandedOver;
        }
    }
    // Started at sign-in (sixm.exe --background) but the player turned Start with Windows off (an entry left behind,
    // for example by another copy of SixM): take the entry out and end, with no window and no tray icon.
    if (background && !app.install_root.empty() && !sixm::launcher::start_with_windows_saved(profile)) {
        (void)sixm::launcher::apply_startup_entry(HKEY_CURRENT_USER, fs::path(app.install_root) / L"sixm.exe", false);
        return 0;
    }
    sixm::launcher::install_crash_notes(profile / L"crashes", SIXM_LAUNCHER_VERSION);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    // The SixM logo: large (Alt+Tab, taskbar) and small (title bar) sizes picked from the .ico.
    const UINT sys_dpi = GetDpiForSystem();
    wc.hIcon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetricsForDpi(SM_CXICON, sys_dpi),
                                             GetSystemMetricsForDpi(SM_CYICON, sys_dpi), 0));
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetricsForDpi(SM_CXSMICON, sys_dpi),
                                               GetSystemMetricsForDpi(SM_CYSMICON, sys_dpi), 0));
    wc.lpszClassName = L"SixMLauncher";
    RegisterClassExW(&wc);
    const bool hidden = offscreen || !screenshot.empty();
    // Size: 1280x800 DIPs, or less on a small or highly scaled screen (at most 90% of the work
    // area of the monitor the window opens on).
    const UINT dpi = GetDpiForSystem();
    const float scale = forced_scale > 0 ? forced_scale : static_cast<float>(dpi) / 96.0f;
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    const int work_w = mi.rcWork.right - mi.rcWork.left, work_h = mi.rcWork.bottom - mi.rcWork.top;
    int win_w = 0, win_h = 0;
    if (size_w > 0) { // exact client size for screenshots
        RECT r{0, 0, static_cast<LONG>(size_w * scale), static_cast<LONG>(size_h * scale)};
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, static_cast<UINT>(scale * 96));
        win_w = r.right - r.left;
        win_h = r.bottom - r.top;
    } else {
        win_w = std::min(static_cast<int>(1280 * scale), work_w * 9 / 10);
        win_h = std::min(static_cast<int>(800 * scale), work_h * 9 / 10);
    }
    HWND hwnd = CreateWindowExW(hidden ? (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) : 0, wc.lpszClassName, L"" SIXM_LAUNCHER_TITLE,
                                WS_OVERLAPPEDWINDOW, hidden ? -6000 : background ? -32000 : CW_USEDEFAULT,
                                hidden ? -6000 : background ? -32000 : CW_USEDEFAULT, win_w,
                                win_h, nullptr, nullptr, inst, nullptr);
    // Dark title bar in the launcher's plum.
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
    const COLORREF caption = kPlum, text = RGB(0xf4, 0xe9, 0xf0);
    DwmSetWindowAttribute(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof caption);
    DwmSetWindowAttribute(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &text, sizeof text);
    if (!background) ShowWindow(hwnd, hidden ? SW_SHOWNOACTIVATE : show_cmd);

    app.hwnd = hwnd;
    app.started_hidden = background;
    app.selftest = selftest;
    app.forced_scale = forced_scale;
    app.page = page;
    app.scenario = scenario;
    g_app = &app;

    // Start with Windows is managed only by the player's own launch of an installed SixM (install_root is set only for a
    // plain, --background or official-link start: never with --profile, --screenshot, --offscreen, --selftest or a
    // development profile).
    const bool manages_startup = !app.install_root.empty() && !hidden && !selftest && development_profile.empty();
    app.ui_options.profile = profile;
    app.ui_options.exe = exe_dir();
    app.ui_options.development_profile = development_profile;
    app.ui_options.overlay = overlay;
    app.ui_options.manages_startup = manages_startup;
    app.ui_options.devtools = devtools;
    app.ui_options.hidden = hidden;
    app.ui_options.catalogue_report = !screenshot.empty() && scenario == "public-directory";
    // WebView2 processes of a launcher that is gone (force-ended, crashed) can leave this window empty: end them first.
    app.webview_ended = sixm::launcher::end_orphaned_webview(false);
    if (app.webview_ended) std::fprintf(stderr, "ended %d left-over WebView2 processes\n", app.webview_ended);
    app.begin_ui(); // on failure: a clear error, and the window closes (exit code 3)
    SetTimer(hwnd, 1, 1000, nullptr);
    // The tray icon for an installed launcher (a development build has none), or whenever it starts in the background.
    // If the notification area is not ready yet (early at sign-in), the 1 s timer retries it.
    app.want_tray = !app.quitting && !hidden && !selftest && (background || !app.install_root.empty());
    if (app.want_tray) {
        if (background) app.tray_attempt_limit = 300;
        app.tray_icon = wc.hIconSm;
        app.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
        app.add_tray();
    }

    const auto start = std::chrono::steady_clock::now();
    int exit_code = 0;
    MSG msg;
    for (;;) {
        if (selftest || !screenshot.empty()) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) break;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (app.quitting) break; // the window could not start (fail_ui)
            if (selftest && app.selftest_done) {
                exit_code = app.selftest_ok ? 0 : 1;
                break;
            }
            if (!screenshot.empty() && app.capture_requested) {
                const auto t0 = std::chrono::steady_clock::now();
                while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(700)) { // let it settle
                    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
                }
                exit_code = save_bmp(hwnd, screenshot) ? 0 : 1;
                std::printf("screenshot %s\n", exit_code ? "failed" : "saved");
                break;
            }
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds(selftest ? 120 : 60)) {
                std::printf("timed out\n");
                exit_code = 1;
                break;
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            continue;
        }
        const BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r <= 0) break;
        TranslateMessage(&msg);
        // No try/catch here: under /EHsc the compiler takes DispatchMessageW (extern "C") as never throwing, so a catch
        // around it is dead code, and a C++ exception unwinding through user32's frames would leave user32 in an unknown
        // state anyway. Each window procedure catches its own exceptions instead: wnd_proc above (report_fault), and
        // msix_ui's message window, whose posted tasks run one by one in TaskQueue::run_pending (a throwing task is
        // logged and skipped) and whose launcher work goes through Backend::ui_post / guard_method (Backend::fault).
        DispatchMessageW(&msg);
    }
    KillTimer(hwnd, 1);
    app.remove_tray();
    if (app.exit_code) exit_code = app.exit_code;
    if (app.backend) app.backend->shutdown(); // ends the client and the local test server
    app.view.reset();
    app.host.reset();
    app.backend.reset();
    if (!app.fresh_user_data.empty()) {
        std::error_code ec;
        fs::remove_all(app.fresh_user_data, ec); // the second attempt's WebView2 folder (the Host removes only its own)
    }
    g_app = nullptr;
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    if (temp_profile) {
        std::error_code ec;
        fs::remove_all(profile, ec);
    }
    CoUninitialize();
    app.start_again_without_agent();
    return exit_code;
}
