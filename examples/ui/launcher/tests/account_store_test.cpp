// Saved accounts (account_store.hpp): add, switch, remove, the cap, the page's list and corrupt files. Fake data only.
#include "../account_store.hpp"
#include "../admission_policy.hpp"

#include <cstdio>
#include <ctime>
#include <fstream>
#include <string>

namespace acc = sixm::launcher::accounts;
namespace fs = std::filesystem;

static int failures = 0;
static void expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

static acc::Saved fake(const std::string& id, std::int64_t used, const std::string& issuer = "https://auth.example.test") {
    acc::Saved a;
    a.issuer = issuer;
    a.player_id = id;
    a.display_name = "Name " + id;
    a.sealed = acc::base64("sealed-bytes-" + id);
    a.last_used = used;
    return a;
}

static void write_file(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << text;
}

int main() {
    using namespace std::chrono_literals;
    namespace policy = sixm::launcher::admission;
    expect(policy::join_busy(false, "launching") && policy::join_busy(true, "failed") &&
           policy::join_busy(false, "disconnecting"), "a second join cannot replace retry or cleanup state");
    expect(!policy::join_busy(false, "idle") && !policy::join_busy(false, "failed"), "finished runs allow joining again");
    for (int status : {0, 502, 503, 504}) {
        expect(policy::preserve_profile(status, "signed_in", true, true), "retain current verified identity during outage");
        expect(policy::retry_ticket(status, false, 1s), "retry a dropped ticket request");
        expect(!policy::retry_ticket(status, true, 1s) && !policy::retry_ticket(status, false, 15s),
               "ticket retry is bounded by count and time");
    }
    for (int status : {200, 401, 403, 409, 429})
        expect(!policy::retry_ticket(status, false, 1s), "never retry completed or refused requests");
    expect(!policy::preserve_profile(401, "signed_in", true, true) &&
           !policy::preserve_profile(503, "checking", true, true) &&
           !policy::preserve_profile(503, "signed_in", false, true) &&
           !policy::preserve_profile(503, "signed_in", true, false), "no stale or unverified identity");
    const std::string I = "https://auth.example.test";
    const fs::path dir = fs::temp_directory_path() / ("sixm-account-store-test-" + std::to_string(std::time(nullptr)));
    fs::create_directories(dir);
    const fs::path file = dir / "accounts.json";

    // base64 round trip, including bytes DPAPI produces (zeros, high bytes) and every padding length.
    for (const std::string raw : {std::string(), std::string("a"), std::string("ab"), std::string("abc"), std::string("\0\xff\x10\x80", 4)}) {
        std::string back;
        expect(acc::unbase64(acc::base64(raw), back) && back == raw, "base64 round trip");
    }
    std::string junk;
    expect(!acc::unbase64("abc", junk) && !acc::unbase64("ab=c", junk) && !acc::unbase64("a===", junk) && !acc::unbase64("ab!d", junk),
           "malformed base64 refused");

    // Hints never show the whole id.
    expect(acc::id_hint("p_0123456789abcdef") == "\xe2\x80\xa6" "cdef", "id hint is the last four");
    expect(!acc::valid_player_id("") && !acc::valid_player_id("has space") && !acc::valid_player_id(std::string(65, 'a')) &&
               acc::valid_player_id("p_abc-1"),
           "player id validation");

    // Add: the newest is current; the same account again updates in place.
    acc::Store s;
    expect(acc::upsert(s, fake("p_alpha01", 100)), "add first");
    expect(acc::upsert(s, fake("p_bravo02", 200)), "add second");
    expect(s.current == "p_bravo02" && s.list.size() == 2, "second is current");
    auto again = fake("p_alpha01", 300);
    again.display_name = "Renamed";
    expect(acc::upsert(s, again) && s.list.size() == 2 && s.current == "p_alpha01", "re-adding switches, no duplicate");
    expect(acc::find(s, I, "p_alpha01")->display_name == "Renamed", "re-adding updates the name");
    expect(!acc::upsert(s, fake("bad id", 1)), "invalid id refused");

    // A look kept with an account survives an update that does not carry one.
    acc::find(s, I, "p_bravo02")->look = msix::ui::json::Value::object({{"model", "m1"}, {"serial", 5}});
    expect(acc::upsert(s, fake("p_bravo02", 400)) && acc::find(s, I, "p_bravo02")->look.get_string("model") == "m1", "look kept");

    // Cap: the sixth account replaces the one used longest ago, never the current one.
    s = {};
    for (int i = 0; i < 5; ++i) acc::upsert(s, fake("p_cap" + std::to_string(i), 10 + i));
    expect(acc::count(s, I) == acc::kMax, "five saved");
    acc::find(s, I, "p_cap0")->last_used = 1000; // used most recently, not current
    s.current = "p_cap4";
    acc::Saved evicted;
    expect(acc::upsert(s, fake("p_cap5", 2000), &evicted), "sixth added");
    expect(evicted.player_id == "p_cap1" && acc::count(s, I) == acc::kMax && !acc::find(s, I, "p_cap1"), "oldest non-current evicted");
    expect(evicted.sealed == acc::base64("sealed-bytes-p_cap1"), "the evicted session is handed back (to end it on the service)");
    // Another service has its own five.
    expect(acc::upsert(s, fake("p_other", 1, "https://auth-staging.example.test")) && acc::count(s, I) == acc::kMax, "cap is per service");

    // Remove: only that one; removing the current one signs the store out.
    expect(acc::remove(s, I, "p_cap2") && !acc::find(s, I, "p_cap2"), "remove one");
    expect(!acc::remove(s, I, "p_cap2"), "remove twice");
    s.current = "p_cap3";
    expect(acc::remove(s, I, "p_cap3") && s.current.empty(), "removing current signs out");

    // The page's list: this service only, newest first, no secrets, the current one marked.
    s = {};
    acc::upsert(s, fake("p_one0001", 5));
    acc::upsert(s, fake("p_two0002", 9));
    acc::upsert(s, fake("p_x", 1, "https://other.example.test"));
    s.current = "p_one0001";
    acc::find(s, I, "p_two0002")->expired = true;
    const auto list = acc::list_json(s, I);
    expect(list.as_array().size() == 2, "list is per service");
    expect(list.as_array()[0].get_string("id") == "p_two0002" && list.as_array()[0].get_bool("expired"), "newest first, expired shown");
    expect(list.as_array()[1].get_bool("current") && list.as_array()[1].get_string("hint") == "\xe2\x80\xa6" "0001", "current and hint");
    const std::string text = msix::ui::json::serialize(list);
    expect(text.find("sealed") == std::string::npos && text.find("c2VhbGVk") == std::string::npos, "no sealed session in the list");

    // Save and load round trip.
    s.look_owner = "p_one0001";
    acc::find(s, I, "p_one0001")->look = msix::ui::json::Value::object({{"model", "m2"}, {"serial", 7}});
    expect(acc::save(file, s), "save");
    std::string err;
    auto back = acc::load(file, &err);
    expect(err.empty() && back.list.size() == 3 && back.current == "p_one0001" && back.look_owner == "p_one0001", "load round trip");
    expect(acc::find(back, I, "p_one0001")->look.get_int("serial") == 7 && acc::find(back, I, "p_two0002")->expired, "fields round trip");
    expect(acc::find(back, I, "p_one0001")->sealed == acc::base64("sealed-bytes-p_one0001"), "sealed round trip");

    // Missing file: empty, no error.
    err.clear();
    auto none = acc::load(dir / "missing.json", &err);
    expect(none.list.empty() && err.empty(), "missing file is empty");

    // Corrupt files: empty with an error, never a crash.
    for (const std::string bad : {std::string("{not json"), std::string("[]"), std::string(R"({"v":2,"accounts":[]})"),
                                  std::string(R"({"v":1,"accounts":{}})"), std::string("\xff\xfe\x00garbage", 10)}) {
        write_file(file, bad);
        err.clear();
        auto c = acc::load(file, &err);
        expect(c.list.empty() && c.current.empty() && !err.empty(), "corrupt file is empty with an error");
    }
    write_file(file, std::string(acc::kFileMax + 1, ' '));
    err.clear();
    expect(acc::load(file, &err).list.empty() && !err.empty(), "oversized file refused");

    // Bad entries are skipped one by one; a current id that is not in the list is dropped; duplicates and over-cap ignored.
    write_file(file, R"({"v":1,"current":"p_gone","look_owner":"bad id!","accounts":[
        {"issuer":"https://auth.example.test","player_id":"p_ok000001","display_name":"Ok","sealed":"c2VhbA==","avatar":"javascript:x"},
        {"issuer":"https://auth.example.test","player_id":"p_ok000001","display_name":"Dup"},
        {"issuer":"https://auth.example.test","player_id":"bad id"},
        {"issuer":"","player_id":"p_noissuer"},
        {"issuer":"https://auth.example.test","player_id":"p_badseal","sealed":"not base64!"},
        5, null, "x",
        {"issuer":"https://auth.example.test","player_id":"p_c3"},
        {"issuer":"https://auth.example.test","player_id":"p_c4"},
        {"issuer":"https://auth.example.test","player_id":"p_c5"},
        {"issuer":"https://auth.example.test","player_id":"p_c6"}]})");
    err.clear();
    auto partial = acc::load(file, &err);
    expect(err.empty(), "partially bad file still loads");
    expect(acc::count(partial, I) == acc::kMax, "over-cap entries ignored");
    expect(acc::find(partial, I, "p_ok000001") && acc::find(partial, I, "p_ok000001")->display_name == "Ok", "first of duplicates kept");
    expect(acc::find(partial, I, "p_ok000001")->avatar.empty(), "unknown avatar dropped");
    expect(acc::find(partial, I, "p_badseal") && acc::find(partial, I, "p_badseal")->sealed.empty(), "bad seal dropped");
    expect(partial.current.empty() && partial.look_owner.empty(), "unknown current and bad owner dropped");

    // Switching waits for Prepare, a join and the game; idle and failed states allow it.
    expect(!acc::switch_blocked(true, "idle", false).empty(), "prepare blocks");
    expect(acc::switch_blocked(false, "launching", false).find("join") != std::string::npos, "join blocks");
    expect(acc::switch_blocked(false, "handshaking", false).find("join") != std::string::npos, "handshake blocks");
    expect(acc::switch_blocked(false, "connected", false).find("game") != std::string::npos, "connected blocks");
    expect(!acc::switch_blocked(false, "idle", true).empty(), "open game blocks");
    expect(acc::switch_blocked(false, "idle", false).empty() && acc::switch_blocked(false, "failed", false).empty(), "idle allows");

    // Security review 0.2.41 #1: a new token is never saved under the previous account. The id must have been verified
    // for this exact token; while /v1/me for a new token is pending (or failed: timeout, 5xx, 429) nothing is saved.
    expect(acc::may_remember("tok-B", "tok-B", "p_bravo02"), "verified token may be saved");
    expect(!acc::may_remember("tok-B", "tok-A", "p_alpha01"), "B's token under A's verified id refused");
    expect(!acc::may_remember("tok-B", "", "p_alpha01"), "unverified token refused");
    expect(!acc::may_remember("", "", "p_alpha01") && !acc::may_remember("t", "t", ""), "empty token or id refused");

    // Security review #2: Sign out removes the verified account and any entry holding the session, even when the profile
    // was never read (offline start: no verified id).
    s = {};
    acc::upsert(s, fake("p_one0001", 5));
    acc::upsert(s, fake("p_two0002", 9));
    acc::upsert(s, fake("p_three03", 12));
    const auto holds = [](const std::string& sealed) { return [sealed](const acc::Saved& a) { return a.sealed == sealed; }; };
    auto ids = acc::sign_out_targets(s, I, "", holds(acc::base64("sealed-bytes-p_two0002")));
    expect(ids.size() == 1 && ids[0] == "p_two0002", "offline sign-out finds the entry by its session");
    ids = acc::sign_out_targets(s, I, "p_one0001", holds("none"));
    expect(ids.size() == 1 && ids[0] == "p_one0001", "verified sign-out removes that account");
    ids = acc::sign_out_targets(s, I, "", holds("none"));
    expect(ids.empty(), "nothing else is removed");
    ids = acc::sign_out_targets(s, "https://other.example.test", "p_one0001", holds(acc::base64("sealed-bytes-p_one0001")));
    expect(ids.empty(), "other services untouched");

    // Saving an empty store removes the file.
    expect(acc::save(file, acc::Store{}) && !fs::exists(file), "empty store removes the file");

    std::error_code ec;
    fs::remove_all(dir, ec);
    if (failures) return 1;
    std::puts("account store: ok");
    return 0;
}
