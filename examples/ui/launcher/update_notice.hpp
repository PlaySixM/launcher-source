#pragma once
// "An update is ready": the update agent (tools/setup/SixM.cs) downloads a signed update while the launcher runs and
// writes <install>\update-ready.json ({"schema":1,"version":"x.y.z"}); it installs when the launcher exits (exit code 75
// = restart to update). main.cpp reads the file every 30 seconds. The tray menu item, the Windows notification and the
// in-window banner (page event "launcher.update", method "launcher.update_state") all show the state built here.
// Plain functions, no window: tests/update_notice_test.cpp.
#include "service.hpp"
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "msix/ui/schema.hpp"

namespace sixm::launcher {

inline constexpr std::string_view restart_params =
    R"({"type":"object","additionalProperties":false,"properties":{"required":{"type":"boolean"}}})";

// The version in the text of a small {"schema":1,"version":"x.y.z"} file, or "" (digits and dots only, at most 24).
inline std::wstring version_from_notice(std::string_view text) {
    if (text.size() > 512) return {};
    const auto at = text.find("\"version\":\"");
    if (at == std::string_view::npos) return {};
    const auto from = at + 11, to = text.find('"', from);
    if (to == std::string_view::npos || to - from > 24) return {};
    std::wstring version;
    for (char ch : text.substr(from, to - from)) {
        if (!((ch >= '0' && ch <= '9') || ch == '.')) return {};
        version.push_back(static_cast<wchar_t>(ch));
    }
    return version;
}

inline int compare_release(std::string_view a, std::string_view b);
// A prior agent can leave a notice behind. Compare full build numbers including silent hotfixes.
inline std::wstring offered_update(std::wstring_view notice_version, std::wstring_view running) {
    std::string candidate, installed;
    for (auto ch : notice_version) candidate.push_back(static_cast<char>(ch));
    for (auto ch : running) installed.push_back(static_cast<char>(ch));
    if (compare_release(candidate, installed) <= 0) return {};
    return std::wstring(notice_version);
}

// A field of the notice that is true ("silent":true, "tray_install":false), as the update agent writes it.
inline bool notice_flag(std::string_view text, std::string_view name, bool value) {
    if (text.size() > 512) return false;
    const std::string needle = "\"" + std::string(name) + "\":" + (value ? "true" : "false");
    return text.find(needle) != std::string_view::npos;
}
// "silent": a hotfix (only the fourth number differs). It gets no banner or notification; it installs when SixM closes,
// at the next start, or from the tray (below).
inline bool silent_notice(std::string_view text) { return notice_flag(text, "silent", true); }
// "tray_install":false: an install from the tray already failed for this version (the agent remembers it), so it waits
// for a normal close instead of trying again (and failing again) every few minutes.
inline bool tray_install_allowed(std::string_view text) { return !notice_flag(text, "tray_install", false); }

// Installing from the tray (decision 2026-12-17): when SixM sits in the tray (started at Windows sign-in with
// --background, or its window closed), an update is downloaded and nothing runs (no game, Prepare or local test
// server), it installs at once without asking: the launcher exits with 76 and the update agent installs it and
// starts SixM again in the tray. With the window on screen the player chooses (banner, "Restart to update").
enum class TrayUpdate { none, install_now, wait };
inline TrayUpdate tray_update(bool update_downloaded, bool tray_allowed, bool window_on_screen, const char* busy) {
    if (!update_downloaded || !tray_allowed || window_on_screen) return TrayUpdate::none;
    return busy ? TrayUpdate::wait : TrayUpdate::install_now;
}

// When updates do not arrive (0.2.47). From 0.2.43 to 0.2.46 the update agent could not reach the download host, and
// nobody was told: no part of SixM knew that a newer version existed. Three things now know it, each without the others:
//  1. the agent's own report, <install>\update-cache\status.json (tools/setup/SixM.cs UpdateStatus);
//  2. the launcher reads the same feed itself, over WinHTTP instead of .NET (Backend::check_newest). Only the version is
//     taken from it, to tell the player; nothing is downloaded or run from this answer, so its signature is not checked;
//  3. SixM Online, whose key the launcher knows, names its release in its status ("release").
// update_trouble() decides whether the player is told, with a button that opens the download page.

inline constexpr const char* update_feed = SERVICE_UPDATE_FEED;
inline constexpr const char* download_page = SERVICE_WEBSITE "/download";

// The version in the signed feed (CMS around {"schema":1,"version":"x.y.z",...}), or "".
inline std::string version_from_feed(std::string_view bytes) {
    if (bytes.size() > 65536) return {};
    const auto at = bytes.find("\"version\":\"");
    if (at == std::string_view::npos) return {};
    std::string out;
    for (const wchar_t ch : version_from_notice(bytes.substr(at, 48))) out.push_back(static_cast<char>(ch));
    return out;
}

struct AgentReport {
    bool known = false;
    std::string state;   // current | downloading | ready | waiting | failed
    std::string newest;  // the newer version it knows, or ""
    std::string problem; // SixM.ProblemOf: offline, connection, proxy, certificate, server, blocked, signature, disk, ...
    std::string checked_at, ok_at; // UTC, "2026-12-24T14:00:00Z"
    int failures = 0;
};
inline AgentReport agent_report(std::string_view text) {
    AgentReport r;
    if (text.empty() || text.size() > 4096) return r;
    const auto doc = msix::ui::json::parse(std::string(text));
    if (!doc || !doc->is_object() || doc->get_int("schema", 0) != 1) return r;
    const auto word = [&](const char* name) {
        const std::string v = doc->get_string(name);
        return v.size() <= 24 && v.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos ? v : std::string();
    };
    const auto stamp = [&](const char* name) {
        const std::string v = doc->get_string(name);
        return v.size() == 20 && v.find_first_not_of("0123456789-T:Z") == std::string::npos ? v : std::string();
    };
    r.state = word("state");
    r.problem = word("problem");
    r.checked_at = stamp("checked_at");
    r.ok_at = stamp("ok_at");
    const std::string newest = doc->get_string("newest");
    if (newest.size() <= 24 && newest.find_first_not_of("0123456789.") == std::string::npos) r.newest = newest;
    r.failures = static_cast<int>(std::clamp<std::int64_t>(doc->get_int("failures", 0), 0, 1000));
    r.known = !r.state.empty();
    return r;
}

struct UpdateFacts {
    std::string running;       // this installation's build (sixm-build.json: 0.2.46.1, not the page's 0.2.46)
    AgentReport agent;
    bool agent_alive = true;   // the update agent that started this launcher still runs
    std::string feed;          // the launcher's own reading of the feed, "" when it could not be read
    std::string server;        // the release SixM Online named, ""
    int known_minutes = 0;     // since this launcher first saw a version newer than `running`
    int days_since_ok = 0;     // since the agent last got an answer (0 when unknown)
    bool update_ready = false; // downloaded: the ordinary banner, or the tray, handles it
};
struct UpdateTrouble {
    bool show = false;
    std::string version; // the newer version, "" when only the checks fail
    std::string problem; // the agent's word, "stopped" (no agent) or "unknown"
};
// The version this launcher should be on. SixM Online's release counts only while the feed cannot be read: a server may be
// updated shortly before the release is public.
inline std::string newest_known(const UpdateFacts& f) {
    std::string best;
    for (const std::string& v : {f.feed, f.agent.newest, f.feed.empty() ? f.server : std::string()})
        if (!v.empty() && compare_release(v, f.running) > 0 && (best.empty() || compare_release(v, best) > 0)) best = v;
    return best;
}
inline UpdateTrouble update_trouble(const UpdateFacts& f) {
    UpdateTrouble t;
    if (f.running.empty() || f.update_ready) return t;
    const std::string newest = newest_known(f);
    const bool failed = f.agent.state == "failed";
    const std::string problem = failed && !f.agent.problem.empty() ? f.agent.problem : "unknown";
    if (newest.empty()) { // every check fails for days: said too, a newer version may well exist
        t.show = failed && f.agent.failures >= 5 && f.days_since_ok >= 3;
        if (t.show) t.problem = problem;
        return t;
    }
    // A line that comes and goes gets some time: the agent tries again after 2, 5, 10 and then every 30 minutes.
    const bool line = problem == "offline" || problem == "connection" || problem == "server" || problem == "unknown";
    const bool busy = f.agent.state == "ready" || f.agent.state == "waiting"; // it installs when SixM closes
    if (!f.agent_alive) t.show = f.known_minutes >= 1, t.problem = "stopped";
    else if (failed) t.show = f.agent.failures >= (line ? 4 : 2), t.problem = problem;
    else if (!busy) t.show = f.known_minutes >= (f.agent.state == "downloading" ? 360 : 60), t.problem = "unknown";
    if (t.show) t.version = newest;
    else t.problem.clear();
    return t;
}
// For the Windows notification (English, like the other ones); the page has its own texts per problem.
inline std::string trouble_text(const UpdateTrouble& t) {
    return (t.version.empty() ? std::string("SixM could not check for updates for several days.")
                              : "SixM " + t.version + " is out, but this PC could not update itself.") +
           " Open SixM to see why, or get it from " SERVICE_SITE_NAME "/download.";
}

// What the banner shows. `ready` is the waiting update ("" = none, no banner). `deferred` is the busy reason
// (Backend::busy_reason: "setup", "game", "server") when the player chose "update when it ends", else nullptr.
struct UpdateBanner {
    bool show = false;
    std::string version;  // ASCII: digits and dots
    std::string message;  // the banner text
    std::string deferred; // "" or the busy reason the restart waits for
};

inline UpdateBanner update_banner(std::wstring_view ready, const char* deferred = nullptr) {
    UpdateBanner b;
    if (ready.empty()) return b;
    b.show = true;
    for (wchar_t ch : ready) b.version.push_back(static_cast<char>(ch)); // version_from_notice: ASCII only
    b.message = "SixM " + b.version + " is ready. ";
    const std::string_view why = deferred ? deferred : "";
    b.deferred = std::string(why);
    if (why == "setup") b.message += "SixM restarts to update when preparing your game copy has finished.";
    else if (why == "game") b.message += "SixM restarts to update when you leave the game.";
    else if (why == "game_open") b.message += "SixM restarts to update when you close the game.";
    else if (!why.empty()) b.message += "SixM restarts to update when the local test server stops.";
    else b.message += "Restart to update";
    return b;
}

// "Update required" (0.2.41.1): a server's status lists "min_client_version"; a launcher whose build is older says so
// before it starts the game, and the join controller reports the server's own refusal with the same words. The page
// then offers Restart to update (exit code 75: the update agent installs what it downloaded and starts SixM again).

// Compares two releases of digits and dots number by number (a missing number is 0): -1, 0 or 1. Anything else in
// either string compares as 0 ("not older"), so a malformed status never blocks a join.
inline int compare_release(std::string_view a, std::string_view b) {
    const auto ok = [](std::string_view r) {
        if (r.empty() || r.size() > 32 || r.front() == '.' || r.back() == '.') return false;
        for (char c : r) if (!((c >= '0' && c <= '9') || c == '.')) return false;
        return r.find("..") == std::string_view::npos;
    };
    if (!ok(a) || !ok(b)) return 0;
    std::size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        unsigned long long x = 0, y = 0;
        for (; i < a.size() && a[i] != '.'; ++i) x = x * 10 + unsigned(a[i] - '0');
        for (; j < b.size() && b[j] != '.'; ++j) y = y * 10 + unsigned(b[j] - '0');
        if (x != y) return x < y ? -1 : 1;
        if (i < a.size()) ++i;
        if (j < b.size()) ++j;
    }
    return 0;
}

// True when a server whose status lists `minimum` refuses this launcher's build.
inline bool update_required(std::string_view build, std::string_view minimum) {
    return !minimum.empty() && compare_release(build, minimum) < 0;
}

// The sentence the launcher shows (the server sends the same one to clients that join anyway).
inline std::string update_required_text(std::string_view minimum) {
    std::string clean;
    for (char ch : minimum.substr(0, 32))
        if ((ch >= '0' && ch <= '9') || ch == '.') clean.push_back(ch);
    return "Update required: this server needs SixM " + clean + " or newer. Restart SixM to update.";
}

// A join failure the player fixes by updating: the launcher's own check or the server's refusal, as the join
// controller or the client reported it (possibly after an error code).
inline bool is_update_required(std::string_view failure) {
    return failure.find("Update required") != std::string_view::npos;
}

} // namespace sixm::launcher
