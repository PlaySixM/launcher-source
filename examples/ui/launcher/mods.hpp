// SixM launcher (C017): the local mod library, presets, server modification policies and session
// preparation.
//
// What this is, and what it is not:
// - A library of packages the user already has, copied into the launcher profile for inspection.
//   Nothing is downloaded, uploaded or sent anywhere, and nothing imported is ever run by SixM.
// - Inspection is static: the archive or folder structure, paths, sizes, hashes, the package manifest,
//   the kinds of files inside, and the Authenticode signature of program files. The checks are
//   limited, and the result says so. A package that passes them is not "safe", only "no problem found
//   by these checks".
// - Compatibility is separate from security. "Compatible" is shown only with SixM's own evidence (none
//   for third-party packages today). A package's own claims make at most "Experimental".
// - Presets name packages by identity, version and hash, and contain nothing else.
// - Server policies are what a server advertises. The launcher explains them before Join; only the server
//   can enforce what it allows, and a modified client can lie about its extensions.
// - Session preparation stages approved files into a SixM-owned host profile and removes them after the
//   session. Staging native extensions is off: their coexistence with SixM's multiplayer runtime is not
//   established (C017 §12), so today every session is prepared clean.
#pragma once

#include "msix/ui/msix_ui.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace sixm_launcher::mods {

using msix::ui::json::Value;

inline constexpr char kLibrarySchema[] = "sixm.mods.v1";      // mods/library.json
inline constexpr char kManifestSchema[] = "sixm.mod.v1";      // sixm-mod.json inside a package
inline constexpr char kPresetSchema[] = "sixm.mod-preset.v1"; // exported presets
inline constexpr char kPolicySchema[] = "sixm.mod-policy.v1"; // a server's "mods" status block

// ---- limits (an import beyond any of them is refused) ------------------------------------------------
struct Limits {
    std::uint64_t max_package = 256ull << 20;     // the archive or folder on disk
    std::uint64_t max_total = 512ull << 20;       // everything unpacked
    std::uint64_t max_file = 128ull << 20;        // one file unpacked
    std::uint32_t max_entries = 2000;
    std::uint32_t max_ratio = 100;                // unpacked : packed, per file and in total
    std::uint32_t max_path = 200, max_depth = 12; // characters, folder levels
};

// ---- inspection --------------------------------------------------------------------------------------
struct Finding {
    std::string severity; // "block" (never usable) | "review" (a person must look) | "info"
    std::string code, message;
};

struct FileEntry {
    std::string path;        // inside the package, '/'-separated, as validated
    std::uint64_t size = 0;
    std::string sha256;
    std::string role;        // plugin | config | media | text | source | ui | program | script | archive | other
    std::string signature;   // program and plugin files: "signed: <subject>" | "unsigned" | "invalid" | "" (not checked)
};

struct Manifest {
    std::string id, name, version, author, description, category, source, licence;
    struct Host {
        std::string host;                  // larp | vodka | whiplash | ...
        std::vector<std::string> versions; // e.g. "1.3.0"; empty = the author names none
    };
    std::vector<Host> hosts;
    std::vector<std::string> game_builds;  // e.g. "1.0.2.1"
    struct Dep {
        std::string id, version;           // version: exact, or "" (any)
    };
    std::vector<Dep> dependencies;
    std::vector<std::string> permissions;  // what it says it does (camera, overlay, ...): declarations
    std::vector<std::string> conflicts;    // mod ids it cannot run with
    bool multiplayer = false;              // the author says it is meant for multiplayer use
};

struct Inspection {
    std::string kind;          // zip | folder | file
    std::string sha256;        // of the archive or single file; of the sorted file list and hashes for folders
    std::uint64_t packed = 0, unpacked = 0;
    std::vector<FileEntry> files;
    std::optional<Manifest> manifest;
    std::string manifest_error;
    std::vector<Finding> findings;
    std::string payload;       // host-plugin | config | ui-resource | none | mixed
    [[nodiscard]] bool blocked() const;
};

/// Reads a package without running or writing anything: a .zip/.sixmod archive, a folder, or one file.
/// Malformed or dangerous packages come back with "block" findings rather than an error.
Inspection inspect(const std::filesystem::path& source, const Limits& limits = {});
/// The manifest's strict parser (exposed for tests).
std::optional<Manifest> parse_manifest(const std::string& text, std::string& error);

// ---- the library -------------------------------------------------------------------------------------
struct Approval {
    bool approved = false;
    std::vector<std::string> uses; // cinematic | diagnostics | developer | freeroam | multiplayer
    std::int64_t at = 0;
};

struct Record {
    std::string lid;             // local identity: "m-" + first 16 hex of the package hash
    std::string name, version, author, description, category, source, licence;
    std::string original;        // where it was imported from (shown masked; never touched)
    std::string original_name;   // file or folder name
    std::int64_t imported = 0;
    Inspection inspection;
    std::string stage;           // imported | validated | assessed | reviewed | approved | quarantined
    std::string security;        // no_problem_found | review_required | blocked
    Approval approval;
    bool stored = false;         // a copy is in the library (quarantined packages keep none)
    std::string note;            // the user's own note
};

struct Preset {
    std::string id, name, about;
    bool builtin = false, locked = false; // locked: "Clean Multiplayer", never holds extensions
    struct Item {
        std::string lid, id, version, sha256;
    };
    std::vector<Item> items;
};

struct Library {
    std::vector<Record> records;
    std::vector<Preset> presets;
    std::string default_preset = "clean";
    std::map<std::string, std::string> assignments; // installation id -> preset id
    int next_custom = 1;
    bool read_only = false;
    std::string load_error;
};

/// mods/library.json under the launcher profile. A newer or unreadable file is used read-only.
void load(Library& lib, const std::filesystem::path& file);
bool save(const Library& lib, const std::filesystem::path& file);
Record* find(Library& lib, const std::string& lid);
const Record* find(const Library& lib, const std::string& lid);
Preset* find_preset(Library& lib, const std::string& id);
const Preset* find_preset(const Library& lib, const std::string& id);
std::string preset_for(const Library& lib, const std::string& install_id);

/// Imports `source` into `store_root/<lid>/`: inspects it, refuses blocked packages (kept as a
/// quarantined record without files), and copies the files of the others, each written once, inside
/// the store, never over anything. The original is not changed. `duplicate` is set when the same package
/// (by hash) is already in the library; nothing is imported then.
bool import_package(Library& lib, const std::filesystem::path& source, const std::filesystem::path& store_root,
                    std::int64_t now_ms, Record& out, bool& duplicate, std::string& error, const Limits& limits = {});
/// Checks the stored copy against the recorded hashes and inspects it again.
bool revalidate(Record& rec, const std::filesystem::path& store_root, std::string& error);
/// Removes the library copy and the record (and the record from every preset). Never the original.
bool remove(Library& lib, const std::string& lid, const std::filesystem::path& store_root, std::string& error);

// ---- compatibility -----------------------------------------------------------------------------------
struct Target {
    std::string install_id, host, host_version, game_build; // the selected installation
};
struct Compat {
    std::string state;  // see compat_states()
    std::string label;
    std::vector<std::string> reasons;
    std::string evidence; // none | declared (the author's manifest) | sixm-verified
    std::string multiplayer; // "not established" | "declared by the author" | "verified"
};
const std::vector<std::pair<std::string, std::string>>& compat_states();
Compat assess(const Record& rec, const Target& target, const Library& lib);
/// Per known host: what the package's manifest declares, and the state for a typical installation.
Value matrix_json(const Record& rec);

// ---- presets -----------------------------------------------------------------------------------------
void ensure_builtins(Library& lib);
std::optional<Preset> parse_preset_file(const std::string& text, std::string& error);
std::string export_preset(const Preset& p);
/// Problems with a preset for an installation: missing packages, changed hashes, missing dependencies,
/// conflicts, unapproved or blocked packages.
Value preset_check(const Library& lib, const Preset& p, const Target& target);

// ---- server modification policies (sixm.mod-policy.v1, the "mods" block of a server's status) ---------
struct Policy {
    bool advertised = false;     // false: the server says nothing; treated as "vanilla"
    std::string mode = "vanilla"; // vanilla | approved | freeroam | custom | developer
    bool extensions = false;     // client extensions may be used at all
    struct Allowed {
        std::string id;
        std::vector<std::string> versions, sha256;
    };
    std::vector<Allowed> allowed;
    std::vector<std::string> categories;   // extension categories allowed (approved/custom)
    std::vector<std::string> gameplay;     // server-authorised sandbox capabilities it offers (C016 contract)
    std::vector<std::string> restricted;   // capabilities the server refuses outright
    std::string note;                      // the operator's text
};
Policy parse_policy(const Value* v);
Value policy_json(const Policy& p);
/// The selected preset against a server's policy: {state: ok|prohibited|not_needed, items: [...], summary}.
Value policy_check(const Library& lib, const Preset& preset, const Policy& policy);

// ---- session preparation -----------------------------------------------------------------------------
/// Whether SixM may stage native extensions into a session. False: their safe coexistence with the
/// multiplayer runtime is not established. The self-test enables it for synthetic fixtures only.
bool native_staging_enabled();
void enable_native_staging_for_selftest(bool on);

struct SessionTarget {
    std::filesystem::path mods_dir;   // the host's extension folder in a SixM-owned profile
    std::filesystem::path record;     // what SixM staged there (launcher profile)
    std::vector<std::string> protected_names; // SixM's own components in mods_dir (lower case)
};
/// Removes what an earlier session staged (each file only if it is still the file SixM put there), and
/// lists anything else in mods_dir that is not a SixM component. Run before every Join, so a modded
/// session never carries extensions into a clean one.
Value cleanup(const SessionTarget& t, std::string& error);
/// Stages the preset's approved files for a session. With native staging off, nothing native is staged,
/// and the report says why. Never overwrites a file, never writes outside mods_dir.
Value prepare(const Library& lib, const Preset& preset, const Target& target, const Policy& policy,
              const SessionTarget& t, const std::filesystem::path& store_root, std::string& error);

// ---- JSON for the page -------------------------------------------------------------------------------
Value record_json(const Record& rec, const Target& target, const Library& lib);
Value preset_json(const Preset& p);
Value inspection_json(const Inspection& in);

/// Detection: candidate packages directly inside a folder (not recursive), by structure only.
Value scan_folder(const std::filesystem::path& folder);

// Exposed for tests.
bool safe_relative_path(const std::string& path, std::string& why, const Limits& limits = {});
/// The files of a ZIP held in memory (stored or deflated; folders skipped), read with the same limits and checks as
/// mod archives. For SixM's own downloads (starting saves); nothing is written.
bool unzip(const std::string& data, std::vector<std::pair<std::string, std::string>>& files, std::string& why, const Limits& limits = {});
/// SHA-256 of bytes, lower-case hex.
std::string sha256_hex(const std::string& data);
std::string role_of(const std::string& path);

} // namespace sixm_launcher::mods
