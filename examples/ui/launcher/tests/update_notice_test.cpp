// "An update is ready" (update_notice.hpp): the update-ready.json version, which versions are offered, and the
// in-window banner the launcher sends to the page (launcher.update / launcher.update_state). No window.
#include "../update_notice.hpp"
#include "../version.h"
#include <cstdio>
#include "msix/ui/schema.hpp"

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

int main() {
    using namespace sixm::launcher;
    using msix::ui::json::Value;
    const auto schema = msix::ui::Schema::compile_text(restart_params).value();
    check(schema->validate(Value::object({})), "update banner can request an ordinary restart");
    check(schema->validate(Value::object({{"required", Value(true)}})), "join can request a required update");
    check(!schema->validate(Value::object({{"required", Value("true")}})), "reject string flags");
    check(!schema->validate(Value::object({{"path", Value("other")}})), "reject unrelated fields");

    // ---- update-ready.json as the update agent (tools/setup/SixM.cs) writes it ------------------------------------
    check(version_from_notice(R"({"schema":1,"version":"0.2.42"})") == L"0.2.42", "version read");
    check(version_from_notice("{\"schema\":1,\"version\":\"0.2.42\"}\r\n") == L"0.2.42", "trailing line end");
    check(version_from_notice(R"({"schema":1})").empty(), "no version: nothing");
    check(version_from_notice("").empty(), "empty file: nothing");
    check(version_from_notice(R"({"version":"0.2.42)").empty(), "unterminated: nothing");
    check(version_from_notice(R"({"version":"0.2.42-beta<script>"})").empty(), "reject a malformed version");
    check(version_from_notice(R"({"version":"1234567890123456789012345"})").empty(), "longer than 24: nothing");
    check(version_from_notice(std::string(600, ' ') + R"({"version":"0.2.42"})").empty(), "file over 512 bytes: nothing");

    // ---- which notice offers an update to this launcher -----------------------------------------------------------
    check(offered_update(L"0.2.42", L"0.2.41") == L"0.2.42", "a newer version is offered");
    check(offered_update(L"0.2.41", L"0.2.41").empty(), "the running version is not offered");
    check(offered_update(L"", L"0.2.41").empty(), "no version: nothing offered");
    check(offered_update(L"0.2.43.5", L"0.2.43.4") == L"0.2.43.5", "tray offers a newer silent hotfix");
    check(offered_update(L"0.2.43.4", L"0.2.43.5").empty(), "stale hotfix hidden");
    check(offered_update(L"0.2.43", L"0.2.43.4").empty(), "stale visible release hidden");

    // ---- the banner -----------------------------------------------------------------------------------------------
    const auto none = update_banner(L"");
    check(!none.show && none.version.empty() && none.message.empty() && none.deferred.empty(), "no update: no banner");
    const auto ready = update_banner(L"0.2.42");
    check(ready.show && ready.version == "0.2.42", "update ready: banner with the version");
    check(ready.message == "SixM 0.2.42 is ready. Restart to update", "update ready: the banner text");
    check(ready.deferred.empty(), "not deferred");
    const auto game = update_banner(L"0.2.42", "game");
    check(game.show && game.deferred == "game", "deferred until the game ends");
    check(game.message == "SixM 0.2.42 is ready. SixM restarts to update when you leave the game.", "deferred (game) text");
    check(update_banner(L"0.2.42", "setup").message ==
              "SixM 0.2.42 is ready. SixM restarts to update when preparing your game copy has finished.", "deferred (Prepare) text");
    check(update_banner(L"0.2.42", "server").message ==
              "SixM 0.2.42 is ready. SixM restarts to update when the local test server stops.", "deferred (test server) text");
    check(!update_banner(L"", "game").show, "an update that went away: no banner, even if a restart was deferred");
    check(update_banner(L"0.2.42", nullptr).message == ready.message, "nullptr: not deferred");

    // ---- when updates do not arrive (0.2.47) ----------------------------------------------------------------------
    check(version_from_feed(std::string("\x30\x82\x01\x00", 4) + R"({"schema":1,"version":"0.2.47","url":"https://downloads.example.com/x"})" + "\x30") == "0.2.47", "version in the signed feed");
    check(version_from_feed("<html>Sign in to the hotel network</html>").empty() && version_from_feed("").empty(), "a sign-in page names no version");
    check(version_from_feed(R"({"version":"0.2.47<b>"})").empty(), "a malformed feed version is refused");
    const auto failed = agent_report(R"({"schema":1,"state":"failed","build":"0.2.46.1","newest":"0.2.47","problem":"disk","detail":"x","failures":3,"checked_at":"2026-12-24T14:00:00Z","ok_at":"2026-12-20T14:00:00Z"})");
    check(failed.known && failed.state == "failed" && failed.newest == "0.2.47" && failed.problem == "disk" && failed.failures == 3 && failed.ok_at.size() == 20, "the agent's report is read");
    check(!agent_report("").known && !agent_report("{").known && !agent_report(R"({"schema":2,"state":"failed"})").known, "no report, or not one of ours");
    check(agent_report(R"({"schema":1,"state":"failed","problem":"<b>","newest":"x"})").problem.empty(), "only plain words reach the page");
    UpdateFacts f;
    f.running = "0.2.46.1";
    check(!update_trouble(f).show, "nothing newer known: nothing said");
    // The fault of 0.2.43 to 0.2.46: the agent never gets through; the launcher's own reading of the feed knows better.
    f.feed = "0.2.47";
    f.agent = agent_report(R"({"schema":1,"state":"failed","newest":"","problem":"connection","failures":3})");
    check(!update_trouble(f).show, "a line that breaks gets a few tries");
    f.agent.failures = 4;
    check(update_trouble(f).show && update_trouble(f).version == "0.2.47" && update_trouble(f).problem == "connection", "then the player is told");
    f.agent = {};
    f.known_minutes = 59;
    check(!update_trouble(f).show, "an agent that reports nothing gets an hour");
    f.known_minutes = 60;
    check(update_trouble(f).show && update_trouble(f).problem == "unknown", "and is then no longer trusted");
    f.agent.state = "current";
    check(update_trouble(f).show, "an agent that calls itself up to date is overruled by the feed");
    f.agent.state = "ready";
    check(!update_trouble(f).show, "downloaded and waiting for SixM to close: fine");
    f.agent = failed;
    f.known_minutes = 0;
    check(update_trouble(f).show && update_trouble(f).problem == "disk", "a full disk is said after two tries");
    f.update_ready = true;
    check(!update_trouble(f).show, "an update that is ready has its own banner");
    f.update_ready = false;
    f.agent = {};
    f.agent_alive = false;
    f.known_minutes = 1;
    check(update_trouble(f).show && update_trouble(f).problem == "stopped", "no agent runs: said");
    f = {};
    f.running = "0.2.46.1";
    f.server = "0.2.47";
    f.known_minutes = 90;
    check(update_trouble(f).show && update_trouble(f).version == "0.2.47", "feed unreadable: SixM Online's release tells");
    f.feed = "0.2.46.1";
    check(!update_trouble(f).show, "a server updated before the release is public says nothing");
    f.feed = "0.2.46";
    f.server.clear();
    check(!update_trouble(f).show && newest_known(f).empty(), "an older feed is nothing newer");
    f = {};
    f.running = "0.2.46.1";
    f.agent = agent_report(R"({"schema":1,"state":"failed","newest":"","problem":"certificate","failures":9})");
    f.days_since_ok = 2;
    check(!update_trouble(f).show, "checks that fail for two days");
    f.days_since_ok = 3;
    check(update_trouble(f).show && update_trouble(f).version.empty() && !trouble_text(update_trouble(f)).empty(), "three days without an answer are said");

    // ---- "Update required" (0.2.41.1): a server's min_client_version ---------------------------------------------
    check(compare_release("0.2.41", "0.2.41.0") == 0 && compare_release("0.2.41", "0.2.41.1") < 0, "a missing number is 0");
    check(compare_release("0.2.100", "0.2.41.9") > 0 && compare_release("0.3", "0.2.99") > 0, "numbers, not text");
    check(compare_release("0.2.x", "9") == 0 && compare_release("", "1") == 0 && compare_release("1..2", "3") == 0,
          "malformed releases never compare older");
    check(update_required("0.2.41.1", "0.2.42") && !update_required("0.2.41.1", "0.2.41.1") &&
              !update_required("0.2.41.1", "0.2.41") && !update_required("0.2.41.1", ""), "older than the minimum only");
    check(update_required(SIXM_LAUNCHER_BUILD, "99.0") && !update_required(SIXM_LAUNCHER_BUILD, SIXM_LAUNCHER_VERSION),
          "this build against a minimum");
    check(update_required_text("0.2.42") == "Update required: this server needs SixM 0.2.42 or newer. Restart SixM to update.",
          "the launcher's sentence matches the server's (SixM shared/release.hpp)");
    check(update_required_text("0.2.42<b>") == update_required_text("0.2.42"), "only digits and dots from the server");
    check(is_update_required("SIXM-UPDATE-1003: Update required. Update required: this server needs SixM 0.2.42 or newer.") &&
              is_update_required(update_required_text("1.0")) && !is_update_required("The server is restarting. Reconnect in a minute."),
          "a failure the player fixes by updating");

    // ---- installing from the tray (started at sign-in with --background, or the window closed to the tray) ---------
    check(silent_notice(R"({"schema":1,"version":"0.2.43.1","silent":true})"), "a hotfix notice is silent");
    check(!silent_notice(R"({"schema":1,"version":"0.2.43"})"), "a release notice is not silent");
    check(tray_install_allowed(R"({"schema":1,"version":"0.2.43"})"), "a tray install is allowed by default");
    check(!tray_install_allowed(R"({"schema":1,"version":"0.2.43","tray_install":false})"), "the agent can stop a repeated tray install");
    check(tray_update(true, true, false, nullptr) == TrayUpdate::install_now, "background start, update ready, nothing running: install now");
    check(tray_update(true, true, false, "game") == TrayUpdate::wait, "in the tray but the game runs: wait");
    check(tray_update(true, true, false, "server") == TrayUpdate::wait, "in the tray but the local server runs: wait");
    check(tray_update(true, true, false, "setup") == TrayUpdate::wait, "in the tray but Prepare runs: wait");
    check(tray_update(true, true, true, nullptr) == TrayUpdate::none, "window on screen: the player chooses (banner)");
    check(tray_update(false, true, false, nullptr) == TrayUpdate::none, "nothing downloaded: nothing to do");
    check(tray_update(true, false, false, nullptr) == TrayUpdate::none, "a tray install that failed before is not retried");

    if (failures) std::printf("%d check(s) failed\n", failures);
    else std::printf("update notice: all checks passed\n");
    return failures ? 1 : 0;
}
