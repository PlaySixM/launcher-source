// SixM launcher (B011): universal graphics preferences, presets and host configuration adapters.
//
// One host-independent preference schema ("sixm.graphics.v1") is resolved per installation:
//   installation override  >  host override  >  assigned preset  >  host default ("default").
// A host adapter then says, key by key, whether the selected host and version can take the
// value, through which reviewed mechanism (a line in the host's settings file, a launch
// variable), and when it takes effect. Unsupported values stay saved as the user's preference;
// they are never written, and never replaced by something else.
//
// Writing a host's configuration: only into a SixM-owned profile (a prepared host copy or a SixM
// host profile folder), only while that host is closed, atomically, with a backup of the file and
// a record of every value SixM changed, so a key returned to "default" gets the user's original
// value back. Every other line and comment of the file is preserved byte for byte.
#pragma once

#include "msix/ui/msix_ui.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sixm_launcher::gfx {

using msix::ui::json::Value;
using Values = std::map<std::string, std::string>; // universal key -> universal value; absent = host default

inline constexpr char kSchema[] = "sixm.graphics.v1";
inline constexpr char kPresetSchema[] = "sixm.graphics-preset.v1";

struct KeyDef {
    const char* key;
    const char* group; // display | rendering | gameplay
    const char* label;
    const char* about;
    std::vector<const char*> values; // universal values, without "default"
};
const std::vector<KeyDef>& keys();
const KeyDef* key_def(std::string_view key);
bool valid_value(std::string_view key, std::string_view value);
/// Strict: an object of known keys to known values ("default" removes the key). Anything else fails.
bool parse_values(const Value& v, Values& out, std::string& error);
Value values_json(const Values& v);

struct Preset {
    std::string id, name, about;
    bool builtin = false;
    Values values;
};

/// The user's preferences: graphics.json in the launcher profile.
struct Store {
    std::vector<Preset> presets;                  // built-ins first, then the user's
    std::string default_preset = "host-default";  // what an installation without its own preset uses
    std::map<std::string, Values> host_overrides; // host id -> values
    int next_custom = 1;
    bool read_only = false;  // written by a newer launcher: used, never overwritten
    std::string load_error;  // shown once; the file is left as it is
};
void load(Store& store, const std::filesystem::path& file);
bool save(const Store& store, const std::filesystem::path& file);
Value store_json(const Store& store);
Preset* find_preset(Store& store, const std::string& id);
const Preset* find_preset(const Store& store, const std::string& id);
std::string clean_name(std::string s);

/// Preset files: configuration data only, at most 64 KiB, strictly validated.
std::optional<Preset> parse_preset_file(const std::string& text, std::string& error);
std::string export_preset(const Preset& preset);

// ---- hardware (filled by system_info.cpp) ---------------------------------------------------------
struct Hardware {
    bool known = false; // false: detection failed or is not done; nothing is restricted by hardware
    std::string gpu, gpu_vendor; // "nvidia" | "amd" | "intel" | "other"
    std::uint64_t gpu_memory = 0, system_memory = 0;
    bool rtx = false;
    std::string cpu;
    unsigned cpu_threads = 0;
    bool avx2 = false;
    struct Display {
        std::string name;
        int width = 0, height = 0, refresh = 0;
        bool primary = false, hdr_on = false;
    };
    std::vector<Display> displays;
};
Value hardware_json(const Hardware& hw);
/// "WxH" of the main monitor (the primary display, else the first one), or "" when unknown.
std::string monitor_size(const Hardware& hw);
/// The primary display's current mode in physical pixels, read now (for when hardware detection has not run).
Hardware::Display primary_display();

// ---- host adapters ----------------------------------------------------------------------------------
struct Support {
    bool supported = false;
    std::string file;    // "settings.ini" | "options.ini" | "launch-env" | ""
    std::string section; // settings.ini section
    std::string name;    // the host's key or variable name
    std::map<std::string, std::string> map; // universal value -> host text; empty = not offered
    std::string when;    // "launch" (written before the game starts) | "restart" (read once at start)
    std::string requires_gpu; // "nvidia" | ""
    std::string reason;  // why unsupported, or a note
    bool match_default = false; // resolution: an unset value matches a main monitor that is not 16:9 (if offered)
};
struct Adapter {
    std::string host, version, label;
    std::map<std::string, Support> keys;
    bool staged = false;  // the host is not started by SixM yet: configuration is prepared for later
    std::string note;
};
/// The reviewed adapter for a host and its detected version, or null (with why).
const Adapter* adapter_for(const std::string& host, const std::string& version, std::string& why);

struct Resolved {
    std::string value = "default", source = "none"; // installation | host | preset | none
    std::string preset_value, host_value, install_value;
};
Resolved resolve(const std::string& key, const Values& preset, const Values& host, const Values& install);

/// The universal value a host is given for `key`: "match_monitor" becomes the main monitor's size, and an unset
/// resolution becomes it too where the adapter matches by default (`Support::match_default`) and the monitor is
/// not 16:9. "" when nothing can be written (`why` says why); "default" when the host keeps its own value.
std::string host_choice(const Support& s, const std::string& key, const std::string& value, const Hardware& hw,
                        std::string& why);

/// Per key: the effective value, where it comes from, and what the selected host does with it.
/// `adapter` may be null (no reviewed adapter: nothing applies).
Value effective_json(const Values& preset, const Values& host, const Values& install, const Adapter* adapter,
                     const std::string& no_adapter_reason, const Hardware& hw);

// ---- applying -----------------------------------------------------------------------------------------
struct Target {
    std::filesystem::path settings_ini; // the host's settings file in the SixM-owned profile
    std::filesystem::path options_ini;  // Larp's options.ini (empty when the host has none)
    std::filesystem::path launch_env;   // launch variables for a staged host (empty when not used)
    std::filesystem::path record;       // what SixM changed (launcher profile)
    std::filesystem::path backups;      // backup folder (launcher profile)
};
/// Writes the effective values the adapter supports. `report` lists written, restored, skipped
/// and unchanged keys. On any failure every file is left as it was (or restored from its backup).
bool apply(const Adapter& adapter, const Values& preset, const Values& host, const Values& install, const Hardware& hw,
           const Target& target, std::int64_t now_ms, Value& report, std::string& error);
/// The launch-env.json apply would write now ({"schema":"sixm.host-launch-env.v1","env":{...}}).
std::string launch_env_text(const Adapter& adapter, const Values& preset, const Values& host, const Values& install,
                            const Hardware& hw);
/// Rewrites only `target.launch_env` when it differs from launch_env_text (settings files are left alone).
/// True when nothing needed writing or the write succeeded; `changed` says whether it was written.
bool refresh_launch_env(const Adapter& adapter, const Values& preset, const Values& host, const Values& install,
                        const Hardware& hw, const Target& target, bool& changed, std::string& error);
/// What SixM writes right before it starts the game (Join and Play offline alike): preferences changed since they were
/// last written (`pending`) are applied as `apply` does (`report` is set); otherwise only launch-env.json follows the
/// monitor (`refresh_launch_env`; `changed` says whether it was written) and the settings files stay as they are.
bool before_start(const Adapter& adapter, bool pending, const Values& preset, const Values& host, const Values& install,
                  const Hardware& hw, const Target& target, std::int64_t now_ms, Value& report, bool& changed,
                  std::string& error);
/// Restores the most recent backup of each file SixM wrote, and forgets what it changed.
bool rollback(const Target& target, Value& report, std::string& error);
/// What SixM last wrote for this target: {"at": ms, "files": [...]}, or null.
Value applied_json(const Target& target);

// ---- settings files (pure; exposed for tests) ------------------------------------------------------
bool ini_text_ok(const std::string& text, std::string& error);
std::optional<std::string> ini_get(const std::string& text, const std::string& key);
struct IniEdit {
    std::string section, key, value;
};
std::string ini_set(const std::string& text, const std::vector<IniEdit>& edits);

/// Writes `data` to `file` through a temporary file in the same folder and an atomic replace.
/// Refuses links (reparse points, hard links) at the destination.
bool atomic_write(const std::filesystem::path& file, const std::string& data, std::string& error);
bool safe_destination(const std::filesystem::path& file, std::string& error);

} // namespace sixm_launcher::gfx
