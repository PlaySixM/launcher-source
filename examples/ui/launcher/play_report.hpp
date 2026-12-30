#pragma once
// Play reports (2026-12-14): how far each Play attempt got, sent to the account service
// (POST /v1/launcher/play-report) when the attempt ends. An attempt cut short by a crash or by closing
// the launcher stays in <profile>/play-reports.json and is sent, as "interrupted", on the next start.
//
// A report holds only enums, SixM error codes (tools/diagnostics/errors.json in SixM), version numbers
// and counts: never the PC or user name, a path, an address or the text of a message. Error text is
// mapped to a code here; nothing else of it leaves the PC. Settings > Privacy turns reports off.
#include <msix/ui/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace sixm::launcher::play {
namespace json = msix::ui::json;
using Steady = std::chrono::steady_clock;

/// Stages in order (the account service's STAGES). A report names the furthest one reached.
inline constexpr std::array<const char*, 9> kStages = {
    "install",    // the launcher's own checks: installation found, prepared, account, server identity
    "server",     // status query to the server over its pinned TLS key
    "prepare",    // the runtime controller validates the installation and Online content
    "start",      // the game starts (or an open game is reused)
    "runtime",    // the SixM runtime in the game waits for a playable character
    "admission",  // the launcher hands the game a join token
    "connect",    // the game connects to the server
    "join",       // sign-in, character, world and spawn on the server
    "joined",     // connected to the shared world
};
inline constexpr int kJoined = 8;
inline constexpr std::size_t kOutboxMax = 5;
inline constexpr std::int64_t kMaxAgeS = 30LL * 86400;
inline constexpr std::int64_t kMaxStageMs = 24LL * 3600 * 1000;

inline int stage_index(std::string_view name) {
    for (std::size_t i = 0; i < kStages.size(); ++i)
        if (name == kStages[i]) return static_cast<int>(i);
    return -1;
}

/// The stage a runtime controller state (Freeroam-Join.ps1 "launcher_state") belongs to, or -1.
inline int stage_for_runtime_state(std::string_view state) {
    if (state == "validating_installation") return 2;
    if (state == "starting_game") return 3;
    if (state == "waiting_for_runtime") return 4;
    if (state == "admission_required") return 5;
    if (state == "connecting") return 6;
    if (state == "authenticating" || state == "preparing_character" || state == "synchronising_world" || state == "spawning") return 7;
    if (state == "connected") return kJoined;
    return -1;
}

inline bool valid_code(std::string_view code) {
    static const std::regex re(R"(^SIXM-[A-Z]{2,8}-\d{4}$)");
    return std::regex_match(code.begin(), code.end(), re);
}
inline bool valid_reason(std::string_view r) {
    static const std::regex re(R"(^[a-z][a-z_]{1,31}$)");
    return std::regex_match(r.begin(), r.end(), re);
}

struct Failure {
    std::string code;    // SIXM-XXX-NNNN, always set
    std::string reason;  // a fixed launcher identifier, or "" when the code says it all
};

/// The SixM code for a launcher's own refusal (the `code` its methods reject with).
inline Failure failure_for_reason(std::string_view reason) {
    struct Row { const char* reason; const char* code; };
    static constexpr Row rows[] = {
        {"unsupported_host", "SIXM-GAME-1001"}, {"server_requirements", "SIXM-GAME-1001"},
        {"host_missing", "SIXM-INSTALL-1003"},  {"game_missing", "SIXM-INSTALL-1003"},
        {"folder_unreachable", "SIXM-INSTALL-1003"}, {"folder_checking", "SIXM-INSTALL-1003"},
        {"setup_required", "SIXM-INSTALL-1002"}, {"runtime_mismatch", "SIXM-INSTALL-1001"},
        {"profile_mismatch", "SIXM-DEV-1001"},   {"invalid_address", "SIXM-NET-1003"},
        {"server_identity", "SIXM-NET-1003"},    {"sign_in", "SIXM-AUTH-1001"},
        {"public_username_required", "SIXM-AUTH-1001"}, {"launch_failed", "SIXM-GAME-1002"},
    };
    for (const auto& r : rows)
        if (reason == r.reason) return {r.code, r.reason};
    return {"SIXM-GEN-1000", valid_reason(reason) ? std::string(reason) : std::string("other")};
}

/// The SixM code for a failure message: the runtime controller's own code (its `code` field, or the
/// "SIXM-XXX-NNNN:" its messages start with), else the launcher's texts below, else SIXM-GEN-1000.
/// Only the code and a fixed reason come out; the message itself is never kept.
inline Failure failure_for_message(std::string_view controller_code, const std::string& message) {
    if (valid_code(controller_code)) return {std::string(controller_code), {}};
    static const std::regex prefix(R"(^(SIXM-[A-Z]{2,8}-\d{4}):)");
    std::smatch m;
    if (std::regex_search(message, m, prefix)) return {m[1].str(), {}};
    struct Row { const char* needle; const char* code; const char* reason; };
    static constexpr Row rows[] = {
        {"Installation changed during the join", "SIXM-INSTALL-1003", "install_changed"},
        {"Cannot validate the installed runtime controller", "SIXM-INSTALL-1001", "controller_start"},
        {"did not answer a status query", "SIXM-NET-1003", "server_status"},
        {"requires SixM server protocol", "SIXM-NET-1003", "server_protocol"},
        {"does not advertise compatible key-bound", "SIXM-NET-1003", "server_admission"},
        {"selected server was removed", "SIXM-NET-1003", "server_removed"},
        {"requested admission without", "SIXM-AUTH-1001", "admission_session"},
        {"Choose a unique public username", "SIXM-AUTH-1001", "public_username"},
        {"Account admission failed", "SIXM-AUTH-1002", "admission_refused"},
        {"private sign-in pipe", "SIXM-AUTH-1001", "admission_pipe"},
        {"did not report a controllable character", "SIXM-SPAWN-1002", "runtime_timeout"},
        {"join step timed out", "SIXM-GEN-1000", "step_timeout"},
        {"Runtime controller stopped", "SIXM-GEN-1000", "controller_exit"},
        {"Runtime join failed", "SIXM-GEN-1000", "runtime_failed"},
    };
    for (const auto& r : rows)
        if (message.find(r.needle) != std::string::npos) return {r.code, r.reason};
    return {"SIXM-GEN-1000", "other"};
}

/// One Play attempt as it runs.
struct Attempt {
    bool active = false;
    std::string id;                    // 32 lowercase hex, random per attempt
    std::string mode = "online";       // online | offline
    std::string entry = "launcher";    // launcher | game_menu (the game's own Play Online)
    std::string outcome = "interrupted"; // until it ends: what a crash or a closed launcher leaves
    int stage = 0;
    std::array<std::int64_t, kStages.size()> ms{};
    std::array<bool, kStages.size()> entered{};
    Failure failure;
    std::string launcher_version, game_build, host;
    bool content_installed = false;
    std::int64_t os_build = -1;        // -1: unknown
    std::int64_t started_unix_ms = 0;  // local only: age_s is computed from it when sending
    std::string player_id;             // local only: the account whose session may carry the report
    Steady::time_point stage_started{};
};

inline void begin(Attempt& a, std::string id, std::string mode, std::string entry, std::int64_t now_unix_ms, Steady::time_point now) {
    a = Attempt{};
    a.active = true;
    a.id = std::move(id);
    a.mode = std::move(mode);
    a.entry = std::move(entry);
    a.started_unix_ms = now_unix_ms;
    a.entered[0] = true;
    a.stage_started = now;
}

inline std::int64_t elapsed_ms(Steady::time_point from, Steady::time_point to) {
    const auto d = std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
    return std::clamp<std::int64_t>(d, 0, kMaxStageMs);
}

/// Moves forward to `stage` (never back: a controller may repeat a state). Offline play never enters
/// the online stages.
inline bool advance(Attempt& a, int stage, Steady::time_point now) {
    if (!a.active || stage <= a.stage || stage >= static_cast<int>(kStages.size())) return false;
    if (a.mode == "offline" && (stage == 1 || stage >= 5)) return false;
    a.ms[a.stage] = std::min(kMaxStageMs, a.ms[a.stage] + elapsed_ms(a.stage_started, now));
    a.stage = stage;
    a.entered[stage] = true;
    a.stage_started = now;
    return true;
}

/// Ends the attempt: joined | started | failed | cancelled. Only the first end counts.
inline bool finish(Attempt& a, std::string outcome, Steady::time_point now, Failure failure = {}) {
    if (!a.active) return false;
    if (outcome == "joined") advance(a, kJoined, now);
    a.ms[a.stage] = std::min(kMaxStageMs, a.ms[a.stage] + elapsed_ms(a.stage_started, now));
    a.stage_started = now;
    a.outcome = std::move(outcome);
    if (a.outcome == "failed") {
        a.failure.code = valid_code(failure.code) ? failure.code : "SIXM-GEN-1000";
        a.failure.reason = valid_reason(failure.reason) ? failure.reason : std::string();
    }
    a.active = false;
    return true;
}

/// The report body (without age_s), as the account service validates it. For an attempt still running
/// (written to the outbox in case the launcher does not survive it) the current stage's time so far counts.
inline json::Value payload(const Attempt& a, Steady::time_point now) {
    json::Value stage_ms = json::Value::object();
    for (std::size_t i = 0; i < kStages.size(); ++i) {
        if (!a.entered[i]) continue;
        std::int64_t v = a.ms[i];
        if (a.active && static_cast<int>(i) == a.stage) v = std::min(kMaxStageMs, v + elapsed_ms(a.stage_started, now));
        stage_ms.set(kStages[i], v);
    }
    static const std::regex version(R"(^\d{1,3}\.\d{1,3}\.\d{1,4}$)"), build(R"(^\d{1,6}(?:\.\d{1,6}){0,3}$)"), host(R"(^[a-z]{2,16}$)");
    const bool failed = a.outcome == "failed";
    json::Value v = json::Value::object();
    v.set("v", 1);
    v.set("attempt_id", a.id);
    v.set("mode", a.mode);
    v.set("entry", a.entry);
    v.set("outcome", a.outcome);
    v.set("stage", kStages[static_cast<std::size_t>(a.stage)]);
    v.set("error_code", failed ? json::Value(a.failure.code) : json::Value());
    v.set("reason", failed && !a.failure.reason.empty() ? json::Value(a.failure.reason) : json::Value());
    v.set("stage_ms", std::move(stage_ms));
    v.set("launcher_version", std::regex_match(a.launcher_version, version) ? a.launcher_version : std::string("0.0.0"));
    v.set("game_build", std::regex_match(a.game_build, build) ? json::Value(a.game_build) : json::Value());
    v.set("host", std::regex_match(a.host, host) ? json::Value(a.host) : json::Value());
    v.set("content_installed", a.content_installed);
    v.set("os_build", a.os_build >= 0 && a.os_build <= 999999 ? json::Value(a.os_build) : json::Value());
    return v;
}

// ---- the local outbox ------------------------------------------------------------------------------

struct Pending {
    std::string player;          // whose session may carry it ("" = send without a session)
    std::int64_t started = 0;    // unix ms
    json::Value report;          // payload() of the attempt
    std::string id() const { return report.get_string("attempt_id"); }
};

inline std::vector<Pending> load_outbox(const std::filesystem::path& file) {
    std::vector<Pending> out;
    std::ifstream in(file, std::ios::binary);
    if (!in) return out;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.size() > 64 * 1024) return out;
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object() || doc->get_int("v") != 1) return out;
    const json::Value* list = doc->find("reports");
    if (!list || !list->is_array()) return out;
    static const std::regex id(R"(^[0-9a-f]{32}$)");
    for (const auto& item : list->as_array()) {
        const json::Value* report = item.find("report");
        if (!report || !report->is_object() || !std::regex_match(report->get_string("attempt_id"), id)) continue;
        out.push_back({item.get_string("player"), item.get_int("started"), *report});
        if (out.size() == kOutboxMax) break;
    }
    return out;
}

/// Writes the outbox (through a temporary file), or removes it when empty.
inline bool save_outbox(const std::filesystem::path& file, const std::vector<Pending>& list) {
    std::error_code ec;
    if (list.empty()) {
        std::filesystem::remove(file, ec);
        return !ec;
    }
    json::Value reports = json::Value::array();
    for (const auto& p : list)
        reports.push(json::Value::object({{"player", p.player}, {"started", p.started}, {"report", p.report}}));
    const auto tmp = std::filesystem::path(file).concat(L".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << json::serialize(json::Value::object({{"v", 1}, {"reports", reports}}));
        if (!out) return false;
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) std::filesystem::remove(tmp, ec);
    return !ec;
}

/// Adds or replaces the attempt's entry; the oldest entries go past kOutboxMax.
inline void upsert(std::vector<Pending>& list, Pending p) {
    const auto id = p.id();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Pending& x) { return x.id() == id; }), list.end());
    list.push_back(std::move(p));
    while (list.size() > kOutboxMax) list.erase(list.begin());
}

inline void remove(std::vector<Pending>& list, const std::string& id) {
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Pending& x) { return x.id() == id; }), list.end());
}

/// The body to send now (age_s set), or a null Value for a report too old to send.
inline json::Value body_for(const Pending& p, std::int64_t now_unix_ms) {
    const std::int64_t age = std::max<std::int64_t>(0, (now_unix_ms - p.started) / 1000);
    if (age > kMaxAgeS || !p.report.is_object()) return {};
    json::Value body = p.report;
    body.set("age_s", age);
    return body;
}

}  // namespace sixm::launcher::play
