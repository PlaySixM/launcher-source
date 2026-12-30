// Play reports (play_report.hpp) without a window: stages, error codes, the payload the account
// service accepts, and the local outbox. No network; files only in a temporary folder.
#include "../play_report.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace play = sixm::launcher::play;
namespace json = msix::ui::json;
using namespace std::chrono_literals;

static int failures = 0;
static void expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

static play::Attempt attempt(const char* mode = "online") {
    play::Attempt a;
    play::begin(a, "0123456789abcdef0123456789abcdef", mode, "launcher", 1'000'000, play::Steady::time_point{});
    a.launcher_version = "0.2.38";
    a.game_build = "1.0.12.0";
    a.host = "larp";
    a.content_installed = true;
    a.os_build = 26100;
    a.player_id = "sxm_0000000001";
    return a;
}

int main() {
    const auto t0 = play::Steady::time_point{};

    // Stages: forward only, time per stage, skipped stages absent.
    {
        auto a = attempt();
        expect(play::advance(a, 1, t0 + 10ms), "install -> server");
        expect(!play::advance(a, 1, t0 + 20ms), "no repeat");
        expect(!play::advance(a, 0, t0 + 20ms), "never back");
        expect(play::advance(a, play::stage_for_runtime_state("validating_installation"), t0 + 610ms), "controller validating -> prepare");
        expect(play::advance(a, play::stage_for_runtime_state("starting_game"), t0 + 2610ms), "starting_game -> start");
        expect(play::advance(a, play::stage_for_runtime_state("waiting_for_runtime"), t0 + 11610ms), "waiting_for_runtime -> runtime");
        expect(play::finish(a, "failed", t0 + 52610ms, play::failure_for_message("SIXM-GAME-1002", "SIXM-GAME-1002: The game did not start. Game startup failed.")), "failed");
        expect(!play::finish(a, "cancelled", t0 + 60000ms), "only the first end counts");
        const auto p = play::payload(a, t0 + 70000ms);
        expect(p.get_string("outcome") == "failed" && p.get_string("stage") == "runtime", "furthest stage");
        expect(p.get_string("error_code") == "SIXM-GAME-1002" && p.find("reason")->is_null(), "controller code, no reason");
        const auto* ms = p.find("stage_ms");
        expect(ms->get_int("install") == 10 && ms->get_int("server") == 600 && ms->get_int("prepare") == 2000 &&
               ms->get_int("start") == 9000 && ms->get_int("runtime") == 41000, "elapsed ms per stage");
        expect(ms->find("admission") == nullptr && ms->find("joined") == nullptr, "stages not reached are absent");
    }
    // A join from start to finish; a cancel; offline play.
    {
        auto a = attempt();
        for (const char* s : {"validating_installation", "starting_game", "waiting_for_runtime", "admission_required", "connecting",
                              "authenticating", "preparing_character", "spawning"})
            play::advance(a, play::stage_for_runtime_state(s), t0 + 1s);
        expect(play::finish(a, "joined", t0 + 2s), "joined");
        const auto p = play::payload(a, t0 + 3s);
        expect(p.get_string("stage") == "joined" && p.find("error_code")->is_null(), "joined has no error code");
        expect(p.find("stage_ms")->get_int("join") == 1000 && p.find("stage_ms")->get_int("joined") == 0, "joined stage");

        auto c = attempt();
        play::advance(c, 1, t0 + 5ms);
        play::finish(c, "cancelled", t0 + 9ms, {"SIXM-NET-1003", "ignored"});
        const auto pc = play::payload(c, t0 + 10ms);
        expect(pc.get_string("outcome") == "cancelled" && pc.find("error_code")->is_null() && pc.find("reason")->is_null(), "cancel carries no code");

        auto o = attempt("offline");
        expect(!play::advance(o, 1, t0 + 1ms), "offline has no server stage");
        play::advance(o, 2, t0 + 1ms);
        play::advance(o, 3, t0 + 2ms);
        expect(!play::advance(o, 5, t0 + 3ms), "offline has no admission");
        play::finish(o, "started", t0 + 4ms);
        expect(play::payload(o, t0 + 5ms).get_string("stage") == "start", "offline started at start");
    }
    // Error text becomes a code and a fixed reason; nothing else of it is kept.
    {
        const auto f = play::failure_for_message("", "SIXM-NET-1003: Unable to connect. could not connect to 203.0.113.7 from C:\\Users\\river");
        expect(f.code == "SIXM-NET-1003" && f.reason.empty(), "message prefix code");
        const auto g = play::failure_for_message("", "The server did not answer a status query with its trusted TLS key. Verify its address, port and key.");
        expect(g.code == "SIXM-NET-1003" && g.reason == "server_status", "launcher text mapped");
        const auto h = play::failure_for_message("", "Something about DESKTOP-RIVER at C:\\Users\\river");
        expect(h.code == "SIXM-GEN-1000" && h.reason == "other", "unknown text: generic code, no text");
        expect(play::failure_for_message("not a code", "x").code == "SIXM-GEN-1000", "invalid controller code ignored");
        expect(play::failure_for_reason("setup_required").code == "SIXM-INSTALL-1002", "refusal reason mapped");
        expect(play::failure_for_reason("Weird Reason!").reason == "other", "refusal reasons are identifiers only");
        auto a = attempt();
        play::finish(a, "failed", t0 + 1ms, {"not a code", "Free text here"});
        const auto p = play::payload(a, t0 + 1ms);
        expect(p.get_string("error_code") == "SIXM-GEN-1000" && p.find("reason")->is_null(), "invalid failure fields never sent");
    }
    // The payload only ever carries validated values.
    {
        auto a = attempt();
        a.game_build = "C:\\XboxGames\\GTA VI";
        a.host = "Larp 1.3";
        a.launcher_version = "0.2.38-dev (DESKTOP-RIVER)";
        a.os_build = -1;
        const auto p = play::payload(a, t0 + 5ms);
        expect(p.find("game_build")->is_null() && p.find("host")->is_null() && p.find("os_build")->is_null(), "unvalidated values become null");
        expect(p.get_string("launcher_version") == "0.0.0", "unvalidated launcher version");
        expect(p.get_string("outcome") == "interrupted" && p.find("stage_ms")->get_int("install") == 5, "a running attempt is written as interrupted");
        const std::string text = json::serialize(p);
        expect(text.find("river") == std::string::npos && text.find("DESKTOP") == std::string::npos && text.find("\\\\") == std::string::npos, "no names or paths");
        int keys = 0;
        for (const auto& kv : p.as_object()) { (void)kv; ++keys; }
        expect(keys == 14, "fourteen fields before age_s");
    }
    // The outbox: replace by attempt, at most five, age_s at send time, old reports dropped.
    {
        const auto dir = std::filesystem::temp_directory_path() / ("sixm-play-report-test-" + std::to_string(std::rand()));
        std::filesystem::create_directories(dir);
        const auto file = dir / "play-reports.json";
        std::vector<play::Pending> list;
        auto a = attempt();
        play::upsert(list, {"sxm_0000000001", a.started_unix_ms, play::payload(a, t0 + 1s)});
        play::finish(a, "failed", t0 + 2s, play::failure_for_reason("game_missing"));
        play::upsert(list, {"sxm_0000000001", a.started_unix_ms, play::payload(a, t0 + 2s)});
        expect(list.size() == 1 && list[0].report.get_string("outcome") == "failed", "same attempt replaced");
        for (int i = 0; i < 7; ++i) {
            auto b = attempt();
            b.id = std::string(31, 'f') + static_cast<char>('0' + i);
            play::upsert(list, {"", 2'000'000, play::payload(b, t0)});
        }
        expect(list.size() == play::kOutboxMax && list.back().id().back() == '6', "at most five, oldest dropped");
        expect(play::save_outbox(file, list), "saved");
        const auto loaded = play::load_outbox(file);
        expect(loaded.size() == play::kOutboxMax && loaded[0].player.empty() && loaded[0].started == 2'000'000, "loaded back");
        const auto body = play::body_for(loaded[0], 2'000'000 + 42'500);
        expect(body.get_int("age_s") == 42 && body.get_string("attempt_id") == loaded[0].id(), "age_s at send time");
        expect(play::body_for(loaded[0], 2'000'000 + (play::kMaxAgeS + 1) * 1000).is_null(), "older than 30 days: dropped");
        std::vector<play::Pending> rest = loaded;
        for (const auto& p : loaded) play::remove(rest, p.id());
        expect(play::save_outbox(file, rest) && !std::filesystem::exists(file), "empty outbox removes the file");
        std::ofstream(file, std::ios::binary) << R"({"v":1,"reports":[{"report":{"attempt_id":"../../x"}},{"report":"x"},7]})";
        expect(play::load_outbox(file).empty(), "malformed entries ignored");
        std::ofstream(file, std::ios::binary | std::ios::trunc) << "not json";
        expect(play::load_outbox(file).empty(), "malformed file ignored");
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    if (failures) return 1;
    std::puts("play reports: all checks passed");
    return 0;
}
