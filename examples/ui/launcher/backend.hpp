// SixM launcher backend: everything the launcher page asks for, served through msix_ui
// methods ("launcher.*") and events. The page is untrusted content like any other msix_ui
// resource; every action is validated here.
//
//  * Servers: the SixM server directory (A009, GET /v1/servers), servers the user added, and,
//    in developer mode, the local test server and clearly labelled sample listings.
//  * Status and latency: sixm-client --query 1 (A009: name, players, capacity, and ping_ms
//    measured on the game port). Older clients fall back to TCP connect time.
//  * Connect: starts SixM's synthetic client (sixm-client.exe) and follows its JSON events.
//    Only sixm-client.exe and sixm-server.exe from the configured SixM folder are ever
//    started; no other executable is launched.
//  * Local test server: starts sixm-server.exe and reads its server_stats snapshots.
#pragma once

#include "msix/ui/msix_ui.hpp"
#include "gpu_choice.hpp"
#include "graphics.hpp"
#include "mods.hpp"
#include "own_models.hpp"
#include "system_info.hpp"
#include "play_report.hpp"
#include "folder_checks.hpp"
#include "folder_hint.hpp"
#include "kept_choices.hpp"
#include "look_shape.hpp"
#include "account_store.hpp"
#include "phone_grant.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace sixm::ps_mic { class Reader; }  // ps_mic.hpp

namespace sixm_launcher {

using msix::ui::json::Value;
using Clock = std::chrono::steady_clock;

struct Server {
    std::string id;           // "local", "custom-<n>", "dev-<n>", "dir-<directory id>"
    std::string source;       // local | custom | dev | directory
    std::string name, host, region, mode, description, version;
    std::vector<std::string> tags;
    int port = 30120;
    int max_players = 0;      // 0 = unknown
    // Live data.
    std::optional<int> players;   // known player count (local server stats, dev data)
    std::optional<int> ping_ms;   // last measured (or dev) latency
    std::string reach = "unknown"; // unknown | checking | online | offline | dev
    std::string measured_by;      // query (A009 status round trip) | tcp (connect time) | dev
    bool gameplay = false;        // A009: offers login, characters and commands
    std::string server_id;        // the server's stable id (msix_server [server] id), when it reports one
    // A011 (agreed with SixM's server): how the server signs players in, and its TLS key.
    std::string auth;             // "sixm" | "synthetic" | "sixm+synthetic" | "" (older servers)
    std::string issuer;           // account service the server trusts, when auth includes sixm
    std::string tls;              // "required" | "optional" | "off" | "" (older servers)
    std::string tls_pin;          // pin the server claims on a plain query (not trusted on its own)
    std::string directory_pin;    // pin from an HTTPS directory listing (trusted)
    bool server_id_trusted = false; // server_id came from an HTTPS directory, not the server's own claim
    std::string token_audience;   // B009: "pin" when the server takes only key-bound join tokens
    // A014: operator requirements from the status query (claims about the server, never trusted for more).
    std::vector<std::string> requires_caps, allowed_hosts;
    mods::Policy mod_policy; // C017: the server's advertised modification policy ("mods" in its status)
    std::int64_t official_count_at = 0;
    // Server-sent game content (SixM docs/developers/STREAM_CONTENT.md): what the server offers, as its status says
    // ("stream"); the player is asked before the join (launcher_ui join()). files 0: nothing offered.
    struct StreamOffer {
        std::string digest;
        std::int64_t files = 0, bytes = 0, required_bytes = 0, sounds = 0, textures = 0, models = 0;
    } stream;
    sixm::launcher::OwnModels own_models; // 0.2.48: "hoverbike" and "arena" in its status: they are on there (own_models.hpp)
    std::int64_t checked_at = 0;  // unix ms
};

struct Settings {
    std::wstring sixm_root;        // folder with client\sixm-client.exe and server\sixm-server.exe
    std::string adapter = "marker"; // marker | limited (sixm-client --adapter)
    int session_minutes = 60;      // sixm-client --duration-ms
    int local_port = 30120;
    int local_hz = 20;
    bool auto_start_local = false;
    int refresh_seconds = 30;      // 0 = manual only
    bool developer_mode = false;   // local test server, sample listings, diagnostics
    bool show_dev_listings = false; // sample listings (developer mode only)
    bool reduce_motion = false;
    std::string directory_url;     // A009 directory base URL; developer mode defaults to 127.0.0.1:30200
    std::string login;             // opaque --login credential for gameplay servers (A009: synthetic:<name>)
    std::string directory_token;   // A009 dev viewer token (Authorization: Bearer): lists private dev servers
    std::string account_url;       // B005 account service; developer mode defaults to http://127.0.0.1:8787
    bool play_reports = true;      // send how each Play attempt ended (play_report.hpp); Settings > Privacy
    bool discord_presence = true;  // show "Playing on <server>" in Discord (sixm-client's presence.cfg); Settings > Privacy
    bool map_tab = true;           // the Online tab in the list of the game's map (map.cfg); Settings > Game
    bool start_with_windows = true; // SixM starts in the tray at sign-in (HKCU Run: sixm.exe --background); Settings > Startup
    bool creator_tip = true;       // 0.2.43: the Character page first says it is better in game (until "Don't show this again")
    std::string language;           // the page's texts (app.js "texts"): "es"; empty or unknown = English
    std::wstring hosts_dir;         // where prepared copies live; empty = <profile>\hosts. Settings > Storage (launcher.storage)
};

/// What a look at one folder found (Backend::folder_facts).
struct FolderFacts {
    msix::ui::json::Value report;  // inspect_host or inspect_game, or "checking" / "unreachable"
    msix::ui::json::Value port;    // host folders: the catalogue's answer (port_json)
    std::wstring canonical;        // game folders: the folder's own name, as Prepare writes it down
    bool right = false;            // the files folder_hint.hpp looks for are here
    bool vodka_exe = false, rdna_marks = false, d3d12 = false; // VODKA folders
    // Another port prepared as host "vodka" (hosts::other_port), in the player's folder or SixM's copy: its name for the player.
    std::string other_label;
    std::string port_id;           // host folders: the catalogue's id ("vodka-continued", "larp-more-better", ...), or empty
    friend bool operator==(const FolderFacts&, const FolderFacts&) = default;
};

/// A child process with piped output, in a kill-on-close job.
class Child {
public:
    using LineFn = std::function<void(bool is_stderr, std::string line)>;
    using ExitFn = std::function<void(DWORD code)>;
    ~Child();
    bool start(const std::filesystem::path& exe, const std::wstring& args, LineFn on_line, ExitFn on_exit,
               std::string& error);
    bool running() const { return process_ != nullptr && !exited_.load(); }
    DWORD pid() const { return pid_; }
    HANDLE runtime_job() const { return job_; }
    /// Writes one line to the child's stdin (A008 clients: "quit").
    bool write_line(const std::string& line);
    /// Ctrl+Break to the child's own process group in its hidden console (SixM's server and
    /// A009 client stop gracefully on it).
    bool interrupt();
    /// Terminates the child after `delay` if it is still running. Uses a duplicated process
    /// handle, so it is safe even if this object is destroyed first.
    void terminate_after(std::chrono::milliseconds delay);
    /// Synchronous: terminate and join (shutdown).
    void kill();
    void finish_within(std::chrono::milliseconds timeout);
    /// After the exit callback: join the threads and release handles.
    void join_after_exit() { join(); }
    /// The child ended but its exit callback failed (posting it to the UI thread threw, e.g. std::bad_alloc when
    /// Windows is short of memory): nothing would tell the launcher, which would go on treating it as running.
    bool exit_lost() const { return exit_lost_.load(); }
    /// UI thread: calls the exit callback again for a lost exit (Backend::tick_once, every second until it works).
    /// True when it went through this time.
    bool redeliver_exit();

private:
    void join();
    HANDLE process_ = nullptr, job_ = nullptr, stdin_ = nullptr;
    DWORD pid_ = 0;
    std::thread out_, err_, waiter_;
    std::atomic<bool> exited_{false};
    ExitFn on_exit_;                   // kept for redeliver_exit
    DWORD exit_code_ = 0;              // written by the waiter before exited_ / exit_lost_ are set
    std::atomic<bool> exit_lost_{false};
};

class Backend {
public:
    /// manages_startup: this is the player's own interactive launch of an installed SixM (no --profile, --screenshot,
    /// --offscreen, --selftest or development profile); only then is the Start with Windows entry written or removed.
    Backend(msix::ui::Host& host, HWND window, std::filesystem::path profile_dir, std::filesystem::path exe_dir, std::string development_profile = {}, bool overlay = true, bool selftest = false,
            bool manages_startup = false);
    ~Backend();

    bool register_methods();
    /// Controls page (controls.hpp): the files SixM's programs read their keys from.
    struct ControlsFiles {
        std::filesystem::path keys, voice;          // sixm-client's keys.cfg and voice.cfg
        std::vector<std::filesystem::path> menu;    // the SixM Menu's settings.ini in each prepared copy
        std::filesystem::path menu_source;          // the one read (the active installation's when it is prepared)
    };
    /// Start with Windows (on by default): the launcher stays in the tray when its window is closed.
    /// Writes an on/off setting other programs read (%LOCALAPPDATA%\SixM\<name>): map.cfg here, presence.cfg below.
    void apply_switch(const wchar_t* name, const char* what, bool on);
    void apply_map_tab();
    bool background_enabled() const { return settings_.start_with_windows; }
    /// Puts SixM in, or takes it out of, the user's sign-in programs, for an installed launcher (<install>\sixm.exe).
    void apply_startup();
    void apply_presence();
    /// Reads the version the update feed names, over WinHTTP, independent of the update agent (update_notice.hpp). `done` runs
    /// on the UI thread with "" when the feed could not be read.
    void check_newest(std::function<void(std::string version)> done);
    /// The release SixM Online named in a status answered with the key this launcher knows, or "".
    const std::string& official_release() const { return official_release_; }
    void tick(); // ~1 Hz on the UI thread: auto refresh, connection uptime
    void shutdown();
    /// What quitting would end, or nullptr when nothing: "setup" (Prepare is copying an installation), "game" (the game
    /// client runs: a session, a join or single player) or "server" (the local test server). The tray and its
    /// notifications ask or defer instead of quitting then. 0.2.43: "game_open": a game from one of SixM's prepared copies
    /// still runs with no session (after Leave Online); quitting leaves it open, but an update or Repair waits for it.
    const char* busy_reason() const;
    /// A game started from one of SixM's prepared copies still runs (also after Leave Online or without a session):
    /// updates and Repair wait for it, as SixM's files in that copy would change under it.
    bool prepared_game_running() const;
    std::filesystem::path hosts_root() const; // prepared copies: settings_.hosts_dir or <profile>\\hosts
    bool storage_moving_ = false;          // launcher.storage move running (Prepare, Play and another move wait)
    /// The window is on screen (not hidden in the tray, not minimized): background refreshes run only then.
    bool window_shown() const;

    /// A line in the launcher log (Diagnostics) from main.cpp, e.g. how the window's start-up recovered.
    void note(const std::string& source, const std::string& text) { log(source, text); }

    /// An exception ended one step of the launcher (a page request, a result coming back from a worker, the 1 s tick,
    /// a window message): it goes in the launcher log and Diagnostics, and to the page as "launcher.fault"; the
    /// launcher, and the game client it keeps running, carry on. UI thread. Never throws: reporting needs memory too,
    /// and what cannot be reported is dropped. `where` names the step for people ("the Character page", ...).
    void fault(const char* where, std::exception_ptr error) noexcept;
    /// Runs fn; an exception from it is reported (fault) instead of leaving this call. UI thread.
    template <class F> void guarded(const char* where, F&& fn) noexcept {
        try {
            fn();
        } catch (...) {
            fault(where, std::current_exception());
        }
    }

    /// Self-test / screenshot hooks.
    std::string connection_state() const { return conn_.state; }

private:
    // State and persistence.
    void load();
    bool save() const;
    void seed_servers();
    std::filesystem::path client_exe() const;
    std::filesystem::path server_exe() const;
    Value state_json() const;
    Value server_json(const Server& s) const;
    Value settings_json() const;
    Value connection_json() const;
    Value local_json() const;
    Server* find(const std::string& id);
    struct ClientOptions {
        bool host = false, adapter = false, interactive = false, query = false, login = false, login_file = false;
        bool tls = false; // A011: --tls 1 / --tls-pin <pin>
    };
    /// What the configured sixm-client.exe understands (probed once per file version).
    ClientOptions client_options();
    ClientOptions client_options_for(const std::filesystem::path& exe); // thread-safe
    ClientOptions client_options_;
    std::wstring client_options_key_;
    void emit(const char* event, const Value& data);
    void log(const std::string& source, const std::string& text);
    std::string without_address(std::string text) const; // the joined server's, unless it is the player's own
    // 2026-12-16 (0.2.41.7 candidate): Windows ran out of commit while it grew the page file, one allocation on the
    // UI thread threw std::bad_alloc, nothing caught it, and the launcher ended with the game client in its job (the
    // player lost the session). Every way into the launcher's own code on the UI thread now goes through guarded():
    //  * ui_post: work handed back from a worker or a child process's output (instead of host_.post);
    //  * guard_method: each launcher.* page request (the page gets an error answer; msix_ui alone would say only
    //    "handler error" and log nothing);
    //  * tick and main.cpp's window procedure.
    // Worker threads catch per job (pinger_loop, Child's readers): an exception there would end the process too.
    template <class F> void ui_post(const std::shared_ptr<std::atomic<bool>>& alive, const char* where, F fn) {
        host_.post([this, alive, where, fn = std::move(fn)]() mutable {
            if (alive->load()) guarded(where, fn);
        });
    }
    msix::ui::MethodHandler guard_method(const char* name, msix::ui::MethodHandler handler);
    msix::ui::MethodHandler guarded_method(const char* name, msix::ui::MethodHandler handler);
    /// From a worker thread: hands the fault to the UI thread (best effort; dropped when even that fails).
    void worker_fault(const std::shared_ptr<std::atomic<bool>>& alive, const char* where, std::exception_ptr error) noexcept;
    std::string fault_last_;           // the last fault's step and message: the same one again within 30 s is only counted
    Clock::time_point fault_at_{};
    int fault_repeats_ = 0;
    void tick_once();

    // Status and latency (worker threads), and the server directory.
    void ping(const std::string& id);
    void ping_all(bool everything);
    void pinger_loop();
    struct PingJob;
    void ping_job(PingJob& job);
    std::string directory_base() const; // effective directory URL, or empty
    void fetch_directory();
    void apply_directory(const std::string& url, bool ok, int status, const std::string& body, const std::string& error);
    void apply_status(const std::string& id, const Value& status);
    bool visible(const Server& s) const;
    void remember_recent(const std::string& id);

    // B005: SixM account (the launcher holds a bearer session, DPAPI-encrypted in the profile).
    struct Account {
        std::string state = "signed_out"; // signed_out | checking | signed_in | offline
        std::string player_id, display_name, email, member_since, message;
        std::string avatar, updated_at; // B008: preset avatar "sixm-avatar:v1:<emblem>:<colour>"
        bool verified = false;
        bool needs_public_username = false;
    } account_;
    Value account_problem_; // null, or {id, title, text, steps, detail}: the account service cannot be reached
    Clock::time_point account_checked_{}; // last /v1/me answer (B008: kept in sync with the website)
    // B008: the account service's discovery document: the website pages the launcher opens.
    struct AccountWeb {
        std::string base;      // the account service these were read from
        std::string origin, account, sign_in, register_, launcher_sign_in, launcher_done;
    } account_web_;
    void account_discover(std::function<void(std::string error)> then);
    // B008: sign-in through the player's browser (RFC 8252: loopback redirect + PKCE S256).
    // The launcher listens on 127.0.0.1:<random port>; the website sends the browser back there
    // with a one-time code that only this launcher's PKCE verifier can redeem.
    struct BrowserSignIn {
        bool active = false;
        std::string state, url;
        int port = 0;
        std::shared_ptr<std::atomic<bool>> cancel;
        std::thread listener;
    } browser_;
    std::vector<std::thread> browser_retired_; // cancelled listeners, finishing on their own; joined at shutdown
    bool browser_start(std::string& code, std::string& message);
    void browser_stop();
    void browser_done(const std::string& token, const std::string& error);
    std::string official_release_;
    bool open_url(const std::string& url); // the player's browser (developer override: SIXM_LAUNCHER_BROWSER)
    std::string account_token_;
    std::string account_base() const; // effective account service URL, or empty
    Value account_json() const;
    void account_load_token();
    void account_store_token(const std::string& token);
    void account_apply_profile(const Value& me);
    void account_refresh(std::function<void()> then = {});
    // 0.2.41 Switch account: every account signed in on this PC (account_store.hpp, accounts.json), each session sealed
    // with DPAPI like account.dat. account.dat stays the current session; the store keeps the others and each one's look.
    sixm::launcher::accounts::Store accounts_;
    std::string accounts_sealed_; // the token last sealed into the current account's entry (skips needless rewrites)
    std::string profile_token_;   // the token account_.player_id was verified for (/v1/me, or its own saved entry)
    void account_revoke(const std::string& token); // ends a session on the service (best effort, no answer awaited)
    std::filesystem::path accounts_file() const { return profile_dir_ / L"accounts.json"; }
    void accounts_load();
    void accounts_save();
    std::string account_seal(const std::string& token, const std::string& email) const; // base64 DPAPI blob or ""
    bool account_unseal(const std::string& sealed, std::string& token, std::string& email) const;
    void account_remember();                         // the current account into the store (after a /v1/me answer)
    void account_take_look(const std::string& player_id); // the look follows the account (stash the old, load the new)
    void account_mark_expired(const std::string& player_id);
    std::string account_switch_blocked() const;      // why switching or adding an account must wait, or ""
    using AccountDone = std::function<void(int status, Value body, std::string auth_token, std::string error)>;
    /// One request to the account service on a worker; `done` runs on the UI thread.
    void account_call(const std::string& method, const std::string& path, const Value& body, bool with_token, AccountDone done);
    void run_task(std::function<void()> fn);
    bool start_client(const std::wstring& args, const std::string& where, std::string& code, std::string& message);
    // A011: SixM-account joins go over TLS, verified by the server's key pin: from an
    // HTTPS directory listing, or trusted on first use (a --query 1 --tls 1 handshake) and kept per
    // server. A changed key blocks the join until the player trusts the new one by hand.
    std::map<std::string, std::string> pins_; // pin_key(server) -> "sha256/<base64>"
    static std::string pin_key(const Server& s);
    static bool own_address(const Server& s);
    bool account_issuer_ok(const Server& s) const;
    void tls_probe(const Server& s, std::function<void(std::string pin, std::string error, bool no_tls)> done);
    void join_with_account(const std::string& sid, std::wstring args, std::wstring plain_args, const std::string& where,
                           const std::string& pin, bool own_pin);
    std::string trusted_audience(const Server& s) const;
    std::string local_server_id_;               // server_id from the gameplay.toml of the test server we started
    bool conn_pin_own_ = false;                 // this join's pin is one we stored (not a directory's)
    int join_retries_ = 0;                      // unknown_key: one retry after ~2 s
    std::string retry_server_;
    Clock::time_point retry_at_{};
    // 0.2.43: a session that dropped after the join (the runtime said "reconnect": the connection was lost, the server
    // restarted, the game stopped reporting) is joined again by itself, the same server, kReconnectTries times with backoff.
    // Never after the player's Leave or Cancel (disconnect() clears it) or a kick, ban or refused sign-in (no "reconnect").
    static constexpr int kReconnectTries = 4;
    int reconnect_tries_ = 0;                   // tries used in the current run of reconnects
    bool reconnecting_ = false;                 // the current join is an automatic reconnect
    bool runtime_reconnect_ = false;            // this join's runtime reported a reconnectable drop
    std::string reconnect_server_name_;
    bool schedule_reconnect(const std::string& server_id, const std::string& why);
    // Item 1 (0.2.43): the runtime asked the launcher to start the game (its "start_game" line), answered once per join.
    bool game_start_answered_ = false;
    sixm::launcher::OwnModels join_own_models_;  // this join's server has hoverbikes or arenas: start the game with -OwnModels, -ArenaModels
    void start_game_for_join(const std::string& requested_root);
    std::string pin_changed_;                   // server id whose key no longer matches its stored pin

    // Connection.
    bool connect(const std::string& id, std::string& code, std::string& message, bool retry = false);
    void disconnect(const std::string& reason);
    void on_client_line(bool is_stderr, const std::string& line);
    void on_client_exit(DWORD code);
    void set_conn(const std::string& state, const std::string& detail);

    // Local test server.
    bool start_local(std::string& message);
    void stop_local();
    void on_server_line(bool is_stderr, const std::string& line);

    msix::ui::Host& host_;
    HWND window_;
    std::filesystem::path profile_dir_, exe_dir_;
    Settings settings_;
    std::vector<Server> servers_;
    std::vector<std::string> favourites_;
    // Character: the look chosen in the launcher's creator (a person's catalogue id, "" for none chosen) and when
    // (Unix ms). It goes to each prepared copy as <host profile>\sixm-look.json; the game's F8 creator writes the same
    // file, and the newer of the two wins (look_sync).
    std::string look_model_;
    std::int64_t look_serial_ = 0;
    // Body Fat and Muscle with the look (look_shape.hpp): on top of the person's own body; 0, 0 for the story character.
    sixm::launcher::LookShape look_shape_;  // Body Fat, Muscle, body type, parts and face (look_shape.hpp)
    // The outfit with it (look_shape.hpp look_outfit_of): one of the person's own looks, 8 hex digits, "" for none.
    std::string look_outfit_;
    // 0.2.41.7 (SixM look schema v3): catalogue pieces worn over the person, {slot: item or "off"}, and tattoos (item ids
    // in the order they go on). look_shape.hpp look_pieces_of / look_ink_of.
    std::map<std::string, std::string> look_pieces_;
    std::vector<std::string> look_ink_;
    void look_sync();
    void look_write_all() const;
    Value look_json() const;
    std::vector<std::string> recent_; // most recent first, at most 6
    std::string last_server_;
    sixm::launcher::KeptChoices kept_; // asked once: no server content, the answer per server, the save note
    bool world_busy_ = false;
    void manage_world(const Value& request, msix::ui::Responder reply);
    std::filesystem::path native_host_;
    std::string native_install_;
    std::string native_process_started_;
    std::uint32_t native_request_pid_ = 0;
    std::uint64_t native_request_serial_ = 0;  // SixM Online: the last Play Online taken from the game's pause menu
    void native_play_online();
    // Diagnostics page: the last failures (with their SixM error codes) and sanitised support bundles.
    struct DiagError { std::string at, code, message; };
    std::deque<DiagError> diag_errors_;
    void diag_record(const std::string& message);
    bool diag_bundle(std::filesystem::path& folder, int& redactions, std::string& message);
    std::string development_profile_;
    std::vector<HANDLE> runtime_files_;
    bool runtime_trusted_ = false;
    // Which of SixM's own files failed the check and how (verified_files.hpp PinFailure), and the sentence the player reads.
    std::wstring runtime_failed_file_;
    std::string runtime_problem_;
    std::string runtime_problem() const;
    // The SixM installation this launcher runs from (<root>\release-<id>\sixm_launcher.exe beside <root>\sixm.exe), or empty:
    // only then can Repair reinstall this release's files (exit code 77, tools/setup/SixM.cs).
    std::filesystem::path install_root() const;
    bool overlay_ = true;
    bool manages_startup_ = false;
    std::filesystem::path cancel_file_;
    std::string admission_pin_, runtime_phase_;
    PhoneGrant phone_;
    bool phone_current() const;
    void phone_tick();
    Clock::time_point runtime_deadline_{};
    void provide_runtime_admission();
    void request_runtime_ticket(const std::string& pin, bool retried);
    unsigned long long join_generation_ = 0;
    bool runtime_connect(Server& server, std::string& code, std::string& message);
    // SixM Online: start the prepared game without joining a server (single player). A later Join goes
    // online with the same open game (the controller recognises the game it started).
    bool runtime_play_offline(std::string& code, std::string& message);
    std::string runtime_detail_;  ///< the controller's latest message (shown when it ends)
    // Play reports (play_report.hpp): the attempt in progress, the entry it came from, the
    // controller's code for a failure being reported, and the outbox sender.
    sixm::launcher::play::Attempt play_;
    std::string play_entry_ = "launcher";
    std::string play_pending_code_;
    bool play_sending_ = false;
    Clock::time_point play_flush_at_ = Clock::now() + std::chrono::seconds(15);
    void play_begin(const std::string& mode);
    void play_stage(int stage);
    void play_end(const std::string& outcome, sixm::launcher::play::Failure failure = {});
    void play_store();
    void play_send_next();
    std::filesystem::path play_outbox() const { return profile_dir_ / L"play-reports.json"; }
    bool start_process(const std::filesystem::path& exe, const std::wstring& args, std::string& error);

    // B006: game installation profiles (compatibility host + game folder). Detection only:
    // nothing here launches, injects into or reads the contents of the game executable.
    struct InstallProfile {
        std::string id, name, host = "whiplash", custom_name; // host: whiplash | larp | darnier | foxhound | custom
        // VODKA RDNA (the AMD fork) is prepared and started as host "vodka"; this says the player chose or installed RDNA,
        // so the launcher names it and gives AMD advice. Set from the host choice "vodka-rdna" or from the folder (play.ps1).
        bool rdna = false;
        // Larp More Better, prepared and started as host "larp-amd": chosen by the player ("larp-more-better") or by the folder.
        bool lmb = false;
        // Another port (Coroq, Victory Bogdy, PegasusVI, ...; hosts::other_port), prepared and started as host "vodka": chosen by
        // the player ("other-port") or by the folder.
        bool other = false;
        std::wstring host_dir, game_dir;
        // 0.2.43: the player's own host folder Prepare copied from. host_dir becomes SixM's prepared copy after Prepare, and the
        // next Prepare must copy from the player's folder again, never from SixM's copy (Prepare refused its own copy).
        std::wstring source_dir;
        // B011: graphics preset (empty: the default preset), this installation's own overrides,
        // and the last successful launch (unix ms; 0 = never).
        std::string graphics_preset;
        gfx::Values graphics_overrides;
        std::int64_t last_launch = 0, created = 0;
        bool graphics_pending = false; // preferences changed since they were last written
        // 0.2.41: the graphics card for SixM's prepared copy ("auto" or a gpu::Gpu id), and the copy's program SixM
        // last set a Windows GPU preference for (empty: none), so it can be removed when the path or choice changes.
        std::string gpu = sixm_launcher::gpu::kAutomatic;
        std::wstring gpu_exe;
    };
    std::vector<InstallProfile> installs_;
    std::string active_install_;
    int next_install_ = 1;
    std::unique_ptr<Child> setup_child_;
    std::string setup_id_, setup_error_, setup_result_;
    bool setup_reported_ready_ = false;
    std::string setup_stderr_;  // what the setup script wrote to stderr (16 KiB at most): its SIXM-ERROR line or PowerShell's error
    std::chrono::steady_clock::time_point setup_started_{};
    bool owns_prepared_install(const InstallProfile& install, const std::filesystem::path& host) const;
    bool look_target(const InstallProfile& p) const; // sixm-look.json goes only beside a prepared copy, never a player's own game folder
    bool prepare_install(InstallProfile& install, const std::string& archive, const std::string& action, std::string& error);
    std::wstring install_source(const InstallProfile& install) const;
    Value install_profile_json(const InstallProfile& p, bool with_report);
    Value install_state_json();
    sixm::launcher::folders::Hints folder_hints_; // the folder beside the right one: one search for each choice
    Value folder_hint_json(const std::string& slot, const std::string& kind, const std::wstring& dir, bool right);
    // The player's folders are looked at on their own threads (folder_checks.hpp); the UI thread uses the last answer, or
    // "checking" and "unreachable". Slots: "<installation> host", " game", " source" (the folder a prepared copy came
    // from) and " new host_dir" / " new game_dir" (chosen, not taken yet).
    struct FolderLook {
        std::string slot, kind;
        std::wstring dir;
        std::uint64_t ticket = 0;
    };
    struct FolderWork {
        sixm::launcher::folders::Lanes<FolderLook> lanes;
        std::atomic<bool> hold = false; // self-test: folders that do not answer
    };
    mutable sixm::launcher::folders::Checks<FolderFacts> folder_checks_;
    std::shared_ptr<FolderWork> folder_work_ = std::make_shared<FolderWork>();
    sixm::launcher::folders::Waits folder_waits_;
    bool folder_emit_ = false;
    std::map<std::string, std::uint64_t> folder_choice_; // the newest choice for each folder field; an older one is not taken
    std::uint64_t folder_choice_last_ = 0;
    std::chrono::milliseconds folder_silent_{8000}; // then the page says the folder does not answer
    std::chrono::milliseconds folder_reply_{250};   // an answer within this time spares the page "Checking..."
    void folder_look(FolderLook look) const;
    void folder_done(const std::string& slot, std::uint64_t ticket, FolderFacts facts);
    void folders_changed();
    const FolderFacts& folder_facts(const std::string& slot, const std::string& kind, const std::wstring& dir) const;
    const FolderFacts& host_facts(const InstallProfile& p) const { return folder_facts(p.id + " host", p.host, p.host_dir); }
    const FolderFacts& game_facts(const InstallProfile& p) const { return folder_facts(p.id + " game", "game", p.game_dir); }
    void folders_again(const InstallProfile& p); // look at both again; what was known stays until the answer
    void folders_forget(const std::string& id);
    std::vector<std::string> folder_slots() const; // host and game of every installation
    /// `go` once the looks at these folders are done (or only their first ones), at the latest after `wait`.
    void after_folders(std::vector<std::string> slots, bool first_only, std::chrono::milliseconds wait, std::function<void()> go);
    /// `go` after a fresh look at this installation's folders, before anything opens them on the UI thread.
    void with_folders(const InstallProfile* p, bool source, std::function<void()> go);
    bool folders_ready(const InstallProfile& p, std::string& code, std::string& message) const;
    bool game_is(const InstallProfile& p, const std::filesystem::path& marker) const;
    msix::ui::MethodHandler after_first_look(msix::ui::MethodHandler handler);
    void reply_install_state(msix::ui::Responder r);
    void install_update(const Value& p, msix::ui::Responder r, const std::map<std::string, std::uint64_t>& choices);
    InstallProfile* find_install(const std::string& id);
    int next_custom_ = 1;

    // B011: installations, graphics, hardware and performance.
    bool selftest_ = false;
    std::string conn_install_; // the installation the current join uses
    gfx::Store gfx_;
    gfx::Hardware hw_;
    bool hw_detected_ = false;
    std::mutex telemetry_m_;
    std::unique_ptr<Telemetry> telemetry_; // used by one worker at a time (telemetry_m_)
    std::deque<Sample> perf_;              // newest last, at most 300 (five minutes)
    Clock::time_point perf_until_{};       // sampling lease from the page
    bool perf_sampling_ = false;
    std::string host_version(const InstallProfile& p) const;
    const gfx::Adapter* graphics_adapter(const InstallProfile& p, std::string& why) const;
    gfx::Target graphics_target(const InstallProfile& p) const;
    bool graphics_writable(const InstallProfile& p, std::string& why) const;
    const gfx::Values& preset_values(const InstallProfile& p) const;
    const gfx::Values& host_values(const InstallProfile& p) const;
    Value graphics_state(const InstallProfile* p) const;
    bool apply_graphics(InstallProfile& p, Value& report, std::string& error);
    // Graphics settings, launch variables and the graphics card go into the prepared copy right before SixM starts the
    // game, for a Join and for Play offline. `when` names the start in the log.
    void graphics_before_start(const std::string& install_id, const char* when);
    // 0.2.41 graphics card choice (gpu_choice.hpp).
    const std::vector<sixm_launcher::gpu::Gpu>& gpus() const;
    sixm_launcher::gpu::PrefStore& gpu_prefs() const;
    std::wstring gpu_program(const InstallProfile& p) const; // the copy's program, as its preference value name
    bool gpu_writable(const InstallProfile& p, std::string& why) const;
    bool apply_gpu(InstallProfile& p, std::string& why);
    Value gpu_state(const InstallProfile& p) const;
    mutable std::vector<sixm_launcher::gpu::Gpu> gpus_;
    mutable bool gpus_listed_ = false;
    mutable std::unique_ptr<sixm_launcher::gpu::PrefStore> gpu_prefs_;
    // The detected hardware; without a detection, the primary display read now (not in a self-test, whose
    // fixtures decide the hardware), so Match monitor works before the graphics page was opened.
    gfx::Hardware graphics_hardware() const;
    Value multiplayer_status(const InstallProfile& p) const;
    Value server_compat(const Server& s) const;
    Value performance_json() const;
    void sample_performance();
    DWORD game_pid() const;
    bool register_b011_methods();
    // Controls page (controls.hpp).
    ControlsFiles controls_files() const;
    Value controls_state() const;
    bool controls_locked(std::string& why) const;
    bool register_controls_methods();
    // Reads the DualSense mic button only while the Controls page waits for push to talk's controller binding (it
    // renews a short lease each poll), so the launcher holds no pad otherwise.
    std::unique_ptr<sixm::ps_mic::Reader> ps_mic_;
    // Starting save (starting_save.hpp): a community save put into an installation's prepared copy.
    Value starting_save_state(const InstallProfile& p) const;
    bool register_starting_save_methods();
    bool save_busy_ = false;
    // C017: the local mod library, presets and server modification policies.
    mods::Library mods_;
    Value mods_session_;            // the last session preparation and cleanup report
    std::string mods_session_preset_; // a preset chosen for one join only (never saved)
    std::string stream_approval_, stream_server_id_;
    std::string stream_session_consent_ = "none"; // server content the player agreed to for this join: none | required | all
    std::vector<std::string> mods_session_exclude_; // extensions turned off for one join only
    bool register_c017_methods();
    std::filesystem::path mods_store() const;
    mods::Target mods_target(const InstallProfile* p) const;
    Value mods_state(const InstallProfile* p) const;
    bool save_mods();
    Value prepare_mods_session(const InstallProfile& install, const Server& s, const std::filesystem::path& host);
    mods::SessionTarget mods_session_target(const InstallProfile& install, const std::filesystem::path& host) const;
    void cleanup_mods_session();
    Value validate_install(const InstallProfile& p) const;
    bool selftest_game_running_ = false; // self-test: pretend the game of every installation is open
    Clock::time_point perf_ping_{};

    struct Connection {
        std::string state = "idle"; // idle | launching | handshaking | connected | disconnecting | failed
        std::string server_id, server_name, detail;
        Clock::time_point started{}, connected{};
        std::int64_t join_ms = 0;
        std::int64_t session = 0, entity = 0;
        std::map<std::int64_t, Clock::time_point> remotes; // remote entity -> last seen
        std::string last_error, login_text, notice;
        bool user_disconnect = false;
    } conn_;
    std::unique_ptr<Child> client_;
    std::atomic<bool> selftest_lose_exit_{false}; // self-test "lost_exit": the client's next exit hand-over fails once
    bool conn_interactive_ = false; // this client was started with --interactive 1
    std::filesystem::path join_token_file_; // B005: --login-file handed to the client (deleted after)

    struct Local {
        bool running = false, starting = false;
        bool diagnostics = false;    // started with --diagnostics-ms (server_stats snapshots)
        bool unknown_option = false; // the server rejected an option (older build)
        bool data = false;           // started with --data <SixM data folder>
        bool unknown_data = false;   // ... and the rejected option was --data
        std::set<std::int64_t> sessions; // from join/cleanup events
        int port = 0;
        std::string pin;
        Value stats; // last server_stats
        int joins = 0;
    } local_;
    std::unique_ptr<Child> server_;
    int server_diagnostics_ = -1; // -1 unknown, 0 unsupported by this sixm-server.exe, 1 supported
    int server_data_ = -1;        // the same for --data

    struct LogLine {
        std::int64_t at;
        std::string source, text;
    };
    std::deque<LogLine> log_;

    // Worker threads: status queries, TCP pings and directory fetches. Results are posted back
    // to the UI thread.
    struct PingJob {
        enum Kind { Ping, Directory, Task } kind = Ping;
        std::string id, host, official_pin;
        int port = 0;
        std::filesystem::path query_exe; // set when the client supports --query 1
        std::string url, token;          // Directory
        std::function<void()> task;      // Task: runs on the worker (account requests)
    };
    struct Directory {
        std::string state = "off"; // off | loading | ok | error
        std::string url, message;
        int count = 0;
        std::int64_t fetched_at = 0;
    } dir_;
    Clock::time_point last_directory_{};
    std::mutex ping_m_;
    std::condition_variable ping_cv_;
    std::deque<PingJob> ping_jobs_;
    bool ping_stop_ = false;
    std::vector<std::thread> pingers_; // 4 workers: queries run in parallel
    Clock::time_point last_refresh_{};
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
};

std::int64_t unix_ms();

} // namespace sixm_launcher
