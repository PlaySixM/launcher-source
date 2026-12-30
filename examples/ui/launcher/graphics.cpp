#include "graphics.hpp"

#include <map>
#include <mutex>

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace sixm_launcher::gfx {

namespace fs = std::filesystem;
namespace json = msix::ui::json;

namespace {

Value obj(std::initializer_list<json::Member> m) { return Value::object(m); }

const std::vector<const char*> kSwitch = {"off", "on"};
const std::vector<const char*> kSharpening = {"off", "0.1", "0.2", "0.3", "0.4", "0.5", "0.6", "0.7", "0.8", "0.9", "1.0"};

std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(" \t\r");
    if (b == std::string_view::npos) return {};
    const auto e = s.find_last_not_of(" \t\r");
    return std::string(s.substr(b, e - b + 1));
}

std::string read_file(const fs::path& p, bool& exists, std::size_t limit = 4u << 20) {
    exists = false;
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    exists = true;
    std::string data;
    data.resize(limit + 1);
    f.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<std::size_t>(f.gcount()));
    return data;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

bool valid_utf8(const std::string& s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    std::size_t i = 0, n = s.size();
    while (i < n) {
        const unsigned c = p[i];
        std::size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!len || i + len > n) return false;
        for (std::size_t k = 1; k < len; ++k)
            if ((p[i + k] >> 6) != 2) return false;
        i += len;
    }
    return true;
}

} // namespace

// ---- schema -------------------------------------------------------------------------------------------

const std::vector<KeyDef>& keys() {
    static const std::vector<KeyDef> k = {
        {"resolution", "display", "Resolution", "Output size the game renders at. Match monitor uses your main monitor's size.",
         {"match_monitor", "5120x2160", "5120x1440", "3840x2400", "3840x2160", "3840x1600", "3840x1080", "3440x1440", "2880x1920", "2880x1800",
          "2560x1600", "2560x1440", "2560x1080", "2160x1440", "1920x1200", "1920x1080", "1680x1050", "1664x936", "1600x1200", "1600x900",
          "1440x1080", "1440x900", "1280x960", "1280x800", "1280x720"}},
        {"window_mode", "display", "Window mode", "Borderless covers the monitor; windowed has a frame.", {"borderless", "windowed"}},
        {"hdr", "display", "HDR10", "HDR output. Windows HDR must be on for the display.", kSwitch},
        {"frame_rate", "display", "Frame-rate cap", "Frames per second the game aims for.", {"20", "30", "40", "60", "120"}},
        {"vsync", "display", "VSync", "Waits for the display's refresh before showing a frame.", kSwitch},
        {"ultrawide", "display", "Ultrawide", "The host's ultrawide patches for 21:9 and wider monitors. Set Resolution to Match monitor too.", kSwitch},
        {"console_profile", "rendering", "Console profile", "Which Xbox Series console the game is told it runs on.", {"series-s", "series-x"}},
        {"upscaler", "rendering", "Upscaler", "What upscales the rendered picture to the output size.", {"off", "dlss", "fsr", "xess", "dittosr"}},
        {"upscaler_quality", "rendering", "Upscaling quality", "Render size while upscaling, as a part of the output size.",
         {"native", "ultra_quality", "quality", "balanced", "performance", "ultra_performance"}},
        {"sharpening", "rendering", "Sharpening", "Sharpening strength for the upscaled picture.", kSharpening},
        {"frame_generation", "rendering", "Frame generation", "Generated pictures between the game's frames.", {"off", "2x", "3x", "4x", "5x", "6x"}},
        {"frame_generator", "rendering", "Frame generator", "What generates the pictures between frames.", {"dlss", "fsr", "xess", "mvfg", "ditto"}},
        {"reflex", "rendering", "NVIDIA Reflex", "Lower input latency on NVIDIA cards. Boost also holds the card's clock.", {"off", "on", "boost"}},
        {"ray_reconstruction", "rendering", "Ray reconstruction", "DLSS denoising of ray-traced reflections and shadows.", kSwitch},
        {"texture_detail", "rendering", "Texture quality", "Streamed textures at full detail, or one or two levels coarser.", {"full", "down1", "down2"}},
        {"depth_of_field", "rendering", "Depth of field", "Background blur. Off keeps everything in focus.", kSwitch},
        {"motion_blur", "rendering", "Motion blur", "The game's own motion blur.", kSwitch},
        {"first_person", "gameplay", "First-person view", "Starts in the character's own view, on foot and driving.", kSwitch},
    };
    return k;
}

const KeyDef* key_def(std::string_view key) {
    for (const auto& k : keys())
        if (key == k.key) return &k;
    return nullptr;
}

bool valid_value(std::string_view key, std::string_view value) {
    const KeyDef* d = key_def(key);
    if (!d) return false;
    if (value == "default") return true;
    return std::any_of(d->values.begin(), d->values.end(), [&](const char* v) { return value == v; });
}

bool parse_values(const Value& v, Values& out, std::string& error) {
    out.clear();
    if (!v.is_object()) return error = "Preferences must be an object of settings.", false;
    if (v.as_object().size() > 64) return error = "Too many settings.", false;
    for (const auto& [k, val] : v.as_object()) {
        if (!key_def(k)) return error = "Unknown setting: " + k.substr(0, 40), false;
        if (!val.is_string() || !valid_value(k, val.as_string()))
            return error = "Invalid value for " + std::string(key_def(k)->label) + ".", false;
        if (val.as_string() != "default") out[k] = val.as_string();
    }
    return true;
}

Value values_json(const Values& v) {
    Value o = Value::object();
    for (const auto& [k, val] : v) o.set(k, val);
    return o;
}

std::string clean_name(std::string s) {
    std::string out;
    for (char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) continue;
        out += c;
    }
    out = trim(out);
    if (out.size() > 40) {
        std::size_t cut = 40;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut; // a UTF-8 boundary
        out.resize(cut);
    }
    if (!valid_utf8(out)) return {};
    return out;
}

// ---- presets and the store ----------------------------------------------------------------------------

namespace {
std::vector<Preset> builtins() {
    // Real configuration only: each preset sets documented host settings and claims no frame rate.
    return {
        {"host-default", "Host defaults", "Changes nothing: the host and the game keep their own settings.", true, {}},
        {"performance", "Performance", "Upscaler in performance mode, sharpening 0.3, textures one level down, motion blur off.", true,
         {{"upscaler_quality", "performance"}, {"sharpening", "0.3"}, {"texture_detail", "down1"}, {"motion_blur", "off"}}},
        {"balanced", "Balanced", "Upscaler in balanced mode, sharpening 0.2.", true,
         {{"upscaler_quality", "balanced"}, {"sharpening", "0.2"}}},
        {"quality", "Quality", "Upscaler in quality mode, sharpening 0.2, full texture detail.", true,
         {{"upscaler_quality", "quality"}, {"sharpening", "0.2"}, {"texture_detail", "full"}}},
    };
}
bool custom_id(const std::string& id) {
    return id.size() > 7 && id.size() <= 12 && id.rfind("custom-", 0) == 0 &&
           id.find_first_not_of("0123456789", 7) == std::string::npos;
}
} // namespace

const Preset* find_preset(const Store& store, const std::string& id) {
    for (const auto& p : store.presets)
        if (p.id == id) return &p;
    return nullptr;
}
Preset* find_preset(Store& store, const std::string& id) {
    for (auto& p : store.presets)
        if (p.id == id) return &p;
    return nullptr;
}

void load(Store& store, const fs::path& file) {
    store = Store{};
    store.presets = builtins();
    bool exists = false;
    std::string text = read_file(file, exists, 1u << 20);
    if (!exists) return;
    const auto fail = [&](const std::string& why) {
        Store fresh;
        fresh.presets = builtins();
        fresh.read_only = true;
        fresh.load_error = why;
        store = fresh;
    };
    if (text.size() > (1u << 20)) return fail("graphics.json is larger than 1 MiB.");
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object()) return fail("graphics.json is not valid JSON.");
    const std::string schema = doc->get_string("schema");
    // Migration point: older schemas are converted here. v1 is the first, so there is none yet.
    if (schema != kSchema) {
        if (schema.rfind("sixm.graphics.v", 0) == 0) return fail("graphics.json was written by a newer SixM launcher (" + schema.substr(0, 40) + ").");
        return fail("graphics.json has an unknown format.");
    }
    std::string error;
    if (const Value* list = doc->find("presets"); list) {
        if (!list->is_array() || list->as_array().size() > 64) return fail("graphics.json: the preset list is invalid.");
        for (const auto& p : list->as_array()) {
            Preset preset;
            preset.id = p.get_string("id");
            preset.name = clean_name(p.get_string("name"));
            const Value* vals = p.find("values");
            if (!custom_id(preset.id) || preset.name.empty() || !vals || !parse_values(*vals, preset.values, error) ||
                find_preset(store, preset.id))
                return fail("graphics.json: a saved preset is invalid" + (error.empty() ? std::string(".") : ": " + error));
            store.next_custom = std::max(store.next_custom, std::atoi(preset.id.c_str() + 7) + 1);
            store.presets.push_back(std::move(preset));
        }
    }
    if (const Value* hosts = doc->find("host_overrides"); hosts) {
        if (!hosts->is_object()) return fail("graphics.json: host overrides are invalid.");
        for (const auto& [host, vals] : hosts->as_object()) {
            if (host.size() > 24 || host.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
                return fail("graphics.json: an unknown host override.");
            Values v;
            if (!parse_values(vals, v, error)) return fail("graphics.json: " + error);
            if (!v.empty()) store.host_overrides[host] = v;
        }
    }
    const std::string def = doc->get_string("default_preset", "host-default");
    if (find_preset(store, def)) store.default_preset = def;
}

bool save(const Store& store, const fs::path& file) {
    if (store.read_only) return false;
    Value presets = Value::array();
    for (const auto& p : store.presets)
        if (!p.builtin) presets.push(obj({{"id", p.id}, {"name", p.name}, {"values", values_json(p.values)}}));
    Value hosts = Value::object();
    for (const auto& [h, v] : store.host_overrides)
        if (!v.empty()) hosts.set(h, values_json(v));
    const Value doc = obj({{"schema", kSchema}, {"default_preset", store.default_preset}, {"presets", presets}, {"host_overrides", hosts}});
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::string error;
    return atomic_write(file, json::serialize(doc), error);
}

Value store_json(const Store& store) {
    Value presets = Value::array();
    for (const auto& p : store.presets)
        presets.push(obj({{"id", p.id}, {"name", p.name}, {"about", p.about}, {"builtin", p.builtin}, {"values", values_json(p.values)}}));
    Value hosts = Value::object();
    for (const auto& [h, v] : store.host_overrides) hosts.set(h, values_json(v));
    Value schema = Value::array();
    for (const auto& k : keys()) {
        Value vals = Value::array();
        for (const char* v : k.values) vals.push(v);
        schema.push(obj({{"key", k.key}, {"group", k.group}, {"label", k.label}, {"about", k.about}, {"values", vals}}));
    }
    return obj({{"schema", kSchema}, {"keys", schema}, {"presets", presets}, {"default_preset", store.default_preset},
                {"host_overrides", hosts}, {"read_only", store.read_only}, {"load_error", store.load_error}});
}

std::optional<Preset> parse_preset_file(const std::string& raw, std::string& error) {
    if (raw.size() > 65536) return error = "The preset file is larger than 64 KiB.", std::nullopt;
    std::string text = raw;
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    if (!valid_utf8(text)) return error = "The preset file is not UTF-8 text.", std::nullopt;
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object()) return error = "The preset file is not valid JSON.", std::nullopt;
    for (const auto& [k, v] : doc->as_object()) {
        if (k != "schema" && k != "name" && k != "values" && k != "exported_by")
            return error = "The preset file has an unexpected field (" + k.substr(0, 32) + "). Presets contain settings only.", std::nullopt;
        if (k == "exported_by" && (!v.is_string() || v.as_string().size() > 64)) return error = "The preset file is invalid.", std::nullopt;
    }
    if (doc->get_string("schema") != kPresetSchema) return error = "This is not a SixM graphics preset (" + std::string(kPresetSchema) + ").", std::nullopt;
    Preset p;
    const Value* name = doc->find("name");
    if (!name || !name->is_string()) return error = "The preset has no name.", std::nullopt;
    p.name = clean_name(name->as_string());
    if (p.name.empty()) return error = "The preset has no name.", std::nullopt;
    const Value* vals = doc->find("values");
    if (!vals || !parse_values(*vals, p.values, error)) {
        if (error.empty()) error = "The preset has no settings.";
        return std::nullopt;
    }
    return p;
}

std::string export_preset(const Preset& preset) {
    return json::serialize(obj({{"schema", kPresetSchema}, {"name", preset.name}, {"values", values_json(preset.values)},
                                {"exported_by", "SixM launcher"}}));
}

Value hardware_json(const Hardware& hw) {
    Value displays = Value::array();
    for (const auto& d : hw.displays)
        displays.push(obj({{"name", d.name}, {"width", d.width}, {"height", d.height}, {"refresh", d.refresh},
                           {"primary", d.primary}, {"hdr_on", d.hdr_on}}));
    return obj({{"known", hw.known}, {"gpu", hw.gpu}, {"gpu_vendor", hw.gpu_vendor}, {"rtx", hw.rtx},
                {"gpu_memory", static_cast<double>(hw.gpu_memory)}, {"system_memory", static_cast<double>(hw.system_memory)},
                {"cpu", hw.cpu}, {"cpu_threads", static_cast<int>(hw.cpu_threads)}, {"avx2", hw.avx2}, {"displays", displays}});
}

std::string monitor_size(const Hardware& hw) {
    const Hardware::Display* d = nullptr;
    for (const auto& x : hw.displays)
        if (x.primary) { d = &x; break; }
    if (!d && !hw.displays.empty()) d = &hw.displays.front();
    if (!d || d->width <= 0 || d->height <= 0) return {};
    return std::to_string(d->width) + "x" + std::to_string(d->height);
}

Hardware::Display primary_display() {
    Hardware::Display d;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    // The primary display's current mode: physical pixels, whatever the launcher's DPI awareness.
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        d.width = static_cast<int>(dm.dmPelsWidth);
        d.height = static_cast<int>(dm.dmPelsHeight);
        d.refresh = static_cast<int>(dm.dmDisplayFrequency);
        d.primary = true;
    }
    return d;
}

namespace {
bool sixteen_nine(const std::string& size) {
    const auto x = size.find('x');
    if (x == std::string::npos) return false;
    const long long w = std::atoll(size.c_str()), h = std::atoll(size.c_str() + x + 1);
    return w > 0 && h > 0 && w * 9 == h * 16;
}
} // namespace

std::string host_choice(const Support& s, const std::string& key, const std::string& value, const Hardware& hw,
                        std::string& why) {
    if (key != "resolution") return value;
    const std::string monitor = monitor_size(hw);
    if (value == "match_monitor") {
        if (monitor.empty()) return why = "SixM could not read your monitor's size, so the game keeps its own.", std::string();
        if (!s.map.count(monitor))
            return why = "Your monitor is " + monitor + ", a size this host does not offer; the game keeps its own.", std::string();
        return monitor;
    }
    if (value == "default" && s.match_default && !monitor.empty() && !sixteen_nine(monitor) && s.map.count(monitor))
        return monitor;
    return value;
}

// ---- adapters ---------------------------------------------------------------------------------------------

namespace {
std::map<std::string, std::string> same(const std::vector<const char*>& v) {
    std::map<std::string, std::string> m;
    for (const char* x : v) m[x] = x;
    return m;
}
Support ini(const char* section, const char* name, std::map<std::string, std::string> map, const char* when = "launch",
            const char* gpu = "", const char* note = "") {
    Support s;
    s.supported = true;
    s.file = "settings.ini";
    s.section = section;
    s.name = name;
    s.map = std::move(map);
    s.when = when;
    s.requires_gpu = gpu;
    s.reason = note;
    return s;
}
Support none(const char* why) {
    Support s;
    s.reason = why;
    return s;
}
const std::map<std::string, std::string> kQuality = {{"native", "native"}, {"ultra_quality", "ultra quality"}, {"quality", "quality"},
                                                     {"balanced", "balanced"}, {"performance", "performance"}, {"ultra_performance", "ultra performance"}};
const std::map<std::string, std::string> kTexture = {{"full", "full"}, {"down1", "1 level down"}, {"down2", "2 levels down"}};
std::map<std::string, std::string> sharpening() {
    auto m = same(kSharpening);
    m["1.0"] = "1";
    return m;
}

// Larp 1.3.0 (larpcity/larp v1.3.0, f2d29fe: crates/larp-game/src/settings.rs, docs/environment-variables.md,
// and the release's bin/launch.ps1). SixM starts it through launch.ps1, which removes every LARP_* variable
// and sets LARP_DATA_DIR=<Larp>\data and LARP_FRAME_RATE from options.ini. So: settings.ini in the prepared
// host's data folder, the frame-rate cap in options.ini, and nothing that only a variable can set.
// LarpCity 1.3.1 (v1.3.1 and its AMD and Arc branches): settings.rs keeps every key and value below; it adds HDR
// options read from LARP_HDR* (cleared by launch.ps1) and one more resolution (source review, 2026-12-14).
Adapter larp_130(const char* version = "1.3.0") {
    Adapter a;
    a.host = "larp";
    a.version = version;
    a.label = std::string("Larp ") + version;
    a.note = "Written to the prepared host's data\\7952987A\\settings.ini and options.ini while the game is closed.";
    a.keys["resolution"] = ini("picture", "resolution",
                               same({"match_monitor", "3840x2160", "5120x1440", "3440x1440", "2560x1440", "1920x1080", "1664x936", "1280x720"}),
                               "restart");
    a.keys["window_mode"] = none("Larp 1.3.0 reads the window mode only from LARP_DISPLAY_MODE, which its launch script clears.");
    a.keys["hdr"] = none("Larp 1.3.0 reads HDR only from LARP_HDR, which its launch script clears.");
    Support fps;
    fps.supported = true;
    fps.file = "options.ini";
    fps.name = "frame_rate";
    fps.map = same({"30", "40", "60"});
    fps.when = "launch";
    fps.reason = "options.ini sets it at each launch and wins over the in-game menu.";
    a.keys["frame_rate"] = fps;
    a.keys["vsync"] = none("Larp 1.3.0 documents no VSync setting.");
    a.keys["ultrawide"] = none("LarpCity has no ultrawide setting; set Resolution to your monitor's size.");
    a.keys["console_profile"] = none("The SixM controller always starts Larp as an Xbox Series S.");
    a.keys["upscaler"] = ini("picture", "upscaler", {{"off", "off"}, {"dlss", "dlss"}, {"fsr", "fsr"}, {"dittosr", "dittosr"}});
    a.keys["upscaler_quality"] = ini("picture", "upscaler_mode", kQuality);
    a.keys["sharpening"] = ini("picture", "upscaler_sharpening", sharpening());
    a.keys["frame_generation"] = ini("picture", "frame_generation", same({"off", "2x", "3x", "4x", "5x", "6x"}), "launch", "",
                                     "Needs an upscaler (DLSS, FSR or DittoSR).");
    a.keys["frame_generator"] = ini("picture", "frame_generator", same({"dlss", "fsr", "mvfg", "ditto"}));
    a.keys["reflex"] = ini("picture", "reflex", same({"off", "on", "boost"}), "launch", "nvidia");
    a.keys["ray_reconstruction"] = none("Not a Larp 1.3.0 setting.");
    a.keys["texture_detail"] = ini("picture", "texture_detail", kTexture);
    a.keys["depth_of_field"] = none("Not a Larp 1.3.0 setting.");
    a.keys["motion_blur"] = ini("picture", "motion_blur", same(kSwitch));
    a.keys["first_person"] = ini("picture", "first_person", same(kSwitch));
    // DLSS upscaling and frame generation need an NVIDIA card; the host falls back otherwise.
    return a;
}

// VODKA 0.5.4 (skuza-oss/vodka 901ec6c: crates/larp-game/src/settings.rs, crates/larp-hle/src/settings/file.rs,
// launcher/src-tauri/src/{settings,process}.rs). settings.ini under LARP_DATA_DIR\7952987A; the output size
// only through LARP_RESOLUTION and VSync only through LARP_VSYNC at launch. VODKA 0.7.0-0.7.3 keep every key and
// value below (settings.rs @ v0.7.3, 2026-12-14). SixM's prepared copy starts VODKA with LARP_DATA_DIR=<Larp>\data
// and the launch variables from launch-env.json (SixM Start-VisibleGame.ps1).
// 0.8.0 and 0.8.1 keep the 0.7.6+ resolution choices and launch switches.
// 0.9.x and Vodka Continued 1.0.x and 1.1.x keep every key and value too, and list 24 output sizes (vodka-continued's
// settings.rs @ 1.1.0 = 1.1.1; the size list, the key names and LARP_VSYNC and LARP_ULTRAWIDE read in the programs of 1.0.2,
// 1.1.0, 1.1.1 and 1.1.2-beta.2; for 0.9.x the history of settings.rs: the 24 sizes came with 0.9.0. 2026-12-29).
// Only enable known builds here so a new settings schema needs review first.
bool vodka08(const std::string& version) {
    return version == "0.8.0" || version == "0.8.1";
}
/// "0.9.2" with prefix "0.9.": the prefix and then a number. `tail`: a pre-release may follow ("1.1.2-beta.2").
bool of_line(const std::string& version, const std::string& prefix, bool tail = false) {
    if (version.rfind(prefix, 0) != 0 || version.size() > prefix.size() + 12) return false;
    const auto end = version.find_first_not_of("0123456789", prefix.size());
    if (end == prefix.size() || version.size() == prefix.size()) return false;
    return end == std::string::npos || (tail && (version.compare(end, 6, "-beta.") == 0 || version.compare(end, 4, "-rc.") == 0));
}
bool vodka09(const std::string& version) {
    return of_line(version, "0.9.") || of_line(version, "continued-1.0.", true) || of_line(version, "continued-1.1.", true);
}
const std::vector<const char*> kSizes12 = {"match_monitor", "3840x2400", "3840x2160", "3440x1440", "2560x1600", "2560x1440", "1920x1200",
                                           "1920x1080", "1680x1050", "1664x936", "1280x800", "1280x720"};
Support launch_variable(const char* name, std::map<std::string, std::string> map) {
    Support s;
    s.supported = true;
    s.file = "launch-env";
    s.name = name;
    s.map = std::move(map);
    s.when = "restart";
    s.reason = "A launch variable: used when the SixM controller starts VODKA.";
    return s;
}

Adapter vodka_054(const char* version = "0.5.4") {
    Adapter a;
    a.host = "vodka";
    a.version = version;
    a.label = of_line(version, "continued-1.0.", true) || of_line(version, "continued-1.1.", true)
                  ? "Vodka Continued " + std::string(version).substr(10) : std::string("VODKA ") + version;
    a.note = "Written to SixM's prepared copy (data\\7952987A\\settings.ini and launch-env.json) while the game is closed.";
    // VODKA 0.7.4 to 0.7.6 (crates/larp-game/src/settings.rs, the resolution setting's choices, the same list in all
    // three): the title's own 16:9 sizes,
    // and 16:10 and 3440x1440 through its any-resolution patches. Without LARP_RESOLUTION the title keeps a 16:9 size,
    // which VODKA letterboxes on any other monitor; so an unset resolution matches the main monitor when that is not
    // 16:9 and VODKA offers its size (match_default). A 16:9 monitor keeps the game's own size.
    // Before 0.7.4 (0.5.4, 0.7.0-0.7.3 reviewed) only the five 16:9 sizes.
    const std::string v = version;
    // 0.9.0 and later: every size of the schema.
    const bool any_size = vodka08(v) || (v.rfind("0.7.", 0) == 0 && std::atoi(v.c_str() + 4) >= 4);
    Support res = launch_variable("LARP_RESOLUTION", vodka09(v) ? same(key_def("resolution")->values) : any_size ? same(kSizes12)
                       : same({"match_monitor", "3840x2160", "2560x1440", "1920x1080", "1664x936", "1280x720"}));
    res.match_default = true;
    a.keys["resolution"] = res;
    a.keys["window_mode"] = ini("picture", "display_mode", same({"borderless", "windowed"}));
    a.keys["hdr"] = ini("picture", "hdr", same(kSwitch), "restart");
    a.keys["frame_rate"] = ini("picture", "frame_rate", vodka08(v) || vodka09(v) ? same({"20", "30", "40", "60", "120"}) // 120: 0.8.0
                                                                                   : same({"20", "30", "40", "60"}));
    a.keys["vsync"] = launch_variable("LARP_VSYNC", {{"on", "1"}, {"off", ""}}); // VODKA's launcher sets it only when on
    // Ultrawide (12-17, a player: VODKA's own menu has it, SixM's page did not): VODKA 0.7.6 applies its built-in
    // VI-Ultrawide patches when the launch variable LARP_ULTRAWIDE is set (vodka.exe 0.7.6: "LARP_ULTRAWIDE ...
    // Ultrawide on (VI-Ultrawide by outcome)"). Set only when on, like LARP_VSYNC. Not found in releases before 0.7.6.
    {
        const bool has_uw = vodka08(v) || vodka09(v) || (v.rfind("0.7.", 0) == 0 && std::atoi(v.c_str() + 4) >= 6);
        if (has_uw) {
            a.keys["ultrawide"] = launch_variable("LARP_ULTRAWIDE", {{"on", "1"}, {"off", ""}});
        } else {
            a.keys["ultrawide"] = none("Needs VODKA 0.7.6 or newer.");
        }
    }
    a.keys["console_profile"] = none("SixM's VODKA launch plan starts it as an Xbox Series S (host-profiles.json).");
    a.keys["upscaler"] = ini("picture", "upscaler", {{"off", "off"}, {"dlss", "dlss"}, {"fsr", "fsr"}, {"xess", "xess"}});
    a.keys["upscaler_quality"] = ini("picture", "upscaler_mode", kQuality);
    a.keys["sharpening"] = ini("picture", "upscaler_sharpening", sharpening());
    a.keys["frame_generation"] = ini("picture", "frame_generation", same({"off", "2x", "3x", "4x"}), "launch", "",
                                     "Needs DLSS, FSR or XeSS upscaling.");
    a.keys["frame_generator"] = ini("picture", "frame_generator", same({"dlss", "fsr", "xess"}));
    a.keys["reflex"] = ini("picture", "reflex", same({"off", "on", "boost"}), "launch", "nvidia");
    a.keys["ray_reconstruction"] = ini("picture", "ray_reconstruction", same(kSwitch), "launch", "nvidia");
    a.keys["texture_detail"] = ini("picture", "texture_detail", kTexture);
    a.keys["depth_of_field"] = ini("picture", "depth_of_field", same(kSwitch), "restart");
    a.keys["motion_blur"] = ini("picture", "motion_blur", same(kSwitch));
    a.keys["first_person"] = ini("picture", "first_person", same(kSwitch));
    return a;
}

// A VODKA build SixM has no release for ("build 8d539d402a1c") and VODKA RDNA: only the launch variables, which every VODKA
// since 0.7.4 reads and which change nothing where the port does not know a value (RDNA 1.4.1-pre.4 and 1.5.0-pre.4 have
// LARP_RESOLUTION with these sizes and LARP_ULTRAWIDE, no LARP_VSYNC). Its settings file is the player's own.
Adapter vodka_launch_only(const std::string& version) {
    const bool rdna = version.rfind("rdna-", 0) == 0;
    Adapter a;
    a.host = "vodka";
    a.version = version;
    a.label = rdna ? "VODKA RDNA " + version.substr(5) : "VODKA " + version;
    a.note = "SixM sets only what is given at the start of this version. Everything else keeps the values you set in the game's F10 menu or in "
             "its own launcher.";
    for (const auto& k : keys()) a.keys[k.key] = none("SixM does not set this for this version. Change it in the game with F10.");
    a.keys["resolution"] = launch_variable("LARP_RESOLUTION", same(kSizes12));
    a.keys["resolution"].match_default = true;
    a.keys["ultrawide"] = launch_variable("LARP_ULTRAWIDE", {{"on", "1"}, {"off", ""}});
    if (!rdna) a.keys["vsync"] = launch_variable("LARP_VSYNC", {{"on", "1"}, {"off", ""}});
    return a;
}
} // namespace

const Adapter* adapter_for(const std::string& host, const std::string& version, std::string& why) {
    // The keys and values above are the same in LarpCity 1.3.0 and 1.3.1 and in VODKA 0.5.4 to 0.7.6 (0.7.6 adds only
    // HDR calibration and perf_alerts keys, which SixM does not write). A later release
    // of the same line (LarpCity 1.3.x, VODKA 0.7.x) gets the same adapter under its own label; a release whose settings
    // change needs a new adapter. The launcher only asks for versions its release table accepts.
    static std::map<std::string, Adapter> made;
    static std::mutex made_m;
    const auto line = [&](const char* prefix) {
        if (version.rfind(prefix, 0) != 0 || version.size() > 16) return false;
        const std::string rest = version.substr(std::char_traits<char>::length(prefix));
        return !rest.empty() && rest.find_first_not_of("0123456789") == std::string::npos;
    };
    if (host == "larp" && line("1.3.")) {
        std::lock_guard lock(made_m);
        auto it = made.find("larp/" + version);
        if (it == made.end()) it = made.emplace("larp/" + version, larp_130(version.c_str())).first;
        return &it->second;
    }
    if (host == "vodka" && (version == "0.5.4" || line("0.7.") || vodka08(version) || vodka09(version))) {
        std::lock_guard lock(made_m);
        auto it = made.find("vodka/" + version);
        if (it == made.end()) it = made.emplace("vodka/" + version, vodka_054(version.c_str())).first;
        return &it->second;
    }
    if (host == "vodka" && version.size() <= 40 && (version.rfind("build ", 0) == 0 || version.rfind("rdna-", 0) == 0)) {
        std::lock_guard lock(made_m);
        auto it = made.find("vodka/" + version);
        if (it == made.end()) it = made.emplace("vodka/" + version, vodka_launch_only(version)).first;
        return &it->second;
    }
    if (host == "larp") {
        why = version.empty() ? "SixM could not read this Larp version. Graphics settings are reviewed for LarpCity 1.3.x."
                              : "SixM can't change the graphics of Larp " + version + " (only of 1.3.x). Change them in the game with F10.";
        return nullptr;
    }
    if (host == "vodka") {
        why = "SixM can't change the graphics of this port. Change them in the game with F10 or in the port's own launcher.";
        return nullptr;
    }
    if (host == "whiplash") why = "Whiplash cannot join SixM servers, so SixM does not configure it.";
    else why = "SixM has no reviewed configuration interface for this host.";
    return nullptr;
}

Resolved resolve(const std::string& key, const Values& preset, const Values& host, const Values& install) {
    Resolved r;
    if (auto it = preset.find(key); it != preset.end()) r.preset_value = it->second, r.value = it->second, r.source = "preset";
    if (auto it = host.find(key); it != host.end()) r.host_value = it->second, r.value = it->second, r.source = "host";
    if (auto it = install.find(key); it != install.end()) r.install_value = it->second, r.value = it->second, r.source = "installation";
    return r;
}

namespace {
std::string gpu_block(const Support& s, const Hardware& hw) {
    if (s.requires_gpu == "nvidia" && hw.known && hw.gpu_vendor != "nvidia")
        return "Needs an NVIDIA graphics card; this PC uses " + (hw.gpu.empty() ? std::string("another card") : hw.gpu) + ".";
    return {};
}
std::string gpu_value_block(const std::string& key, const std::string& value, const Hardware& hw) {
    if (!hw.known) return {};
    if ((key == "upscaler" || key == "frame_generator") && value == "dlss" && hw.gpu_vendor != "nvidia")
        return "DLSS needs an NVIDIA RTX card; this PC uses " + (hw.gpu.empty() ? std::string("another card") : hw.gpu) + ".";
    if (key == "upscaler" && value == "dlss" && !hw.rtx) return "DLSS needs an NVIDIA RTX card.";
    return {};
}
} // namespace

Value effective_json(const Values& preset, const Values& host, const Values& install, const Adapter* adapter,
                     const std::string& no_adapter_reason, const Hardware& hw) {
    Value list = Value::array();
    for (const auto& k : keys()) {
        const Resolved r = resolve(k.key, preset, host, install);
        Value host_values = Value::array();
        std::string state, reason, when, mechanism;
        if (!adapter) {
            state = "no_adapter";
            reason = no_adapter_reason;
        } else {
            const auto it = adapter->keys.find(k.key);
            const Support* s = it == adapter->keys.end() ? nullptr : &it->second;
            if (!s || !s->supported) {
                state = "unsupported";
                reason = s ? s->reason : "Not offered by " + adapter->label + ".";
            } else {
                for (const char* v : k.values)
                    if (s->map.count(v)) host_values.push(v);
                when = s->when;
                mechanism = s->file == "launch-env" ? s->name + " (launch variable)"
                           : s->file == "options.ini" ? "options.ini " + s->name
                                                      : s->file + " [" + s->section + "] " + s->name;
                reason = s->reason;
                std::string choice_why;
                const std::string choice = host_choice(*s, k.key, r.value, hw, choice_why);
                if (r.value == "default") {
                    state = "default";
                    if (choice != "default") reason = "Matches your monitor: " + choice + ". " + reason;
                } else if (choice.empty()) {
                    state = "value_unsupported";
                    reason = choice_why;
                } else if (r.value == "match_monitor") {
                    state = adapter->staged ? "staged" : "applies";
                    reason = "Your monitor: " + choice + ". " + reason;
                } else if (!s->map.count(r.value)) {
                    state = "value_unsupported";
                    reason = adapter->label + " does not offer this value. Your preference is kept but not applied.";
                } else if (const auto why = gpu_block(*s, hw); !why.empty()) state = "hardware", reason = why;
                else if (const auto why2 = gpu_value_block(k.key, r.value, hw); !why2.empty()) state = "hardware", reason = why2;
                else state = adapter->staged ? "staged" : "applies";
            }
        }
        list.push(obj({{"key", k.key}, {"value", r.value}, {"source", r.source}, {"preset_value", r.preset_value},
                       {"host_value", r.host_value}, {"install_value", r.install_value}, {"state", state}, {"reason", reason},
                       {"when", when}, {"mechanism", mechanism}, {"host_values", host_values}}));
    }
    return list;
}

// ---- settings files --------------------------------------------------------------------------------------

namespace {
std::optional<std::pair<std::string, std::string>> entry(const std::string& line) {
    const std::string t = trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#' || t[0] == '[') return std::nullopt;
    const auto eq = t.find('=');
    if (eq == std::string::npos) return std::nullopt;
    std::string value = t.substr(eq + 1);
    const auto c = value.find_first_of(";#");
    if (c != std::string::npos) value.resize(c);
    return std::make_pair(trim(t.substr(0, eq)), trim(value));
}
struct Split {
    std::string bom, newline = "\r\n";
    std::vector<std::string> lines;
};
Split split(const std::string& text) {
    Split s;
    std::string body = text;
    if (body.rfind("\xEF\xBB\xBF", 0) == 0) s.bom = "\xEF\xBB\xBF", body.erase(0, 3);
    if (!body.empty() && body.find("\r\n") == std::string::npos && body.find('\n') != std::string::npos) s.newline = "\n";
    std::size_t start = 0;
    while (start < body.size()) {
        auto end = body.find('\n', start);
        if (end == std::string::npos) end = body.size();
        std::string line = body.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        s.lines.push_back(std::move(line));
        start = end + 1;
    }
    return s;
}
} // namespace

bool ini_text_ok(const std::string& text, std::string& error) {
    if (text.size() > (1u << 20)) return error = "The file is larger than 1 MiB.", false;
    if (text.find('\0') != std::string::npos) return error = "The file is not plain text (it may be UTF-16).", false;
    std::string body = text.rfind("\xEF\xBB\xBF", 0) == 0 ? text.substr(3) : text;
    if (!valid_utf8(body)) return error = "The file is not UTF-8 text.", false;
    return true;
}

std::optional<std::string> ini_get(const std::string& text, const std::string& key) {
    std::optional<std::string> found;
    for (const auto& line : split(text).lines)
        if (auto e = entry(line); e && e->first == key) found = e->second;
    return found;
}

std::string ini_set(const std::string& text, const std::vector<IniEdit>& edits) {
    Split s = split(text);
    for (const auto& edit : edits) {
        // The key's last line keeps its spacing and its comment; only the value changes.
        std::optional<std::size_t> at;
        for (std::size_t i = 0; i < s.lines.size(); ++i)
            if (auto e = entry(s.lines[i]); e && e->first == edit.key) at = i;
        if (at) {
            std::string& line = s.lines[*at];
            const auto eq = line.find('=');
            const std::string after = line.substr(eq + 1);
            const auto lead = after.find_first_not_of(" \t");
            std::string ws = lead == std::string::npos ? std::string(" ") : after.substr(0, lead);
            if (ws.empty()) ws = " ";
            std::string comment;
            if (const auto c = after.find_first_of(";#"); c != std::string::npos) {
                std::size_t k = c;
                while (k > 0 && (after[k - 1] == ' ' || after[k - 1] == '\t')) --k;
                comment = after.substr(k);
            }
            line = line.substr(0, eq + 1) + ws + edit.value + comment;
            continue;
        }
        const std::string newline = edit.key + " = " + edit.value;
        if (edit.section.empty()) {
            s.lines.push_back(newline);
            continue;
        }
        const std::string header = "[" + edit.section + "]";
        std::optional<std::size_t> start;
        for (std::size_t i = 0; i < s.lines.size(); ++i)
            if (trim(s.lines[i]) == header) { start = i; break; }
        if (!start) {
            if (!s.lines.empty() && !trim(s.lines.back()).empty()) s.lines.emplace_back();
            s.lines.push_back(header);
            s.lines.push_back(newline);
            continue;
        }
        std::size_t end = s.lines.size();
        for (std::size_t i = *start + 1; i < s.lines.size(); ++i)
            if (trim(s.lines[i]).rfind('[', 0) == 0) { end = i; break; }
        std::size_t after = *start;
        for (std::size_t i = end; i-- > *start + 1;)
            if (entry(s.lines[i])) { after = i; break; }
        s.lines.insert(s.lines.begin() + static_cast<std::ptrdiff_t>(after + 1), newline);
    }
    std::string out = s.bom;
    for (const auto& l : s.lines) out += l + s.newline;
    return out;
}

bool safe_destination(const fs::path& file, std::string& error) {
    for (const auto& p : {file.parent_path(), file}) {
        const DWORD a = GetFileAttributesW(p.c_str());
        if (a == INVALID_FILE_ATTRIBUTES) {
            if (p == file) continue; // a new file
            return error = "The folder does not exist.", false;
        }
        if (a & FILE_ATTRIBUTE_REPARSE_POINT) return error = "The destination is a link; SixM does not write through links.", false;
        if (p == file) {
            if (a & FILE_ATTRIBUTE_DIRECTORY) return error = "The destination is a folder.", false;
            if (a & FILE_ATTRIBUTE_READONLY) return error = "The file is read-only.", false;
            std::error_code ec;
            if (fs::hard_link_count(file, ec) != 1 || ec) return error = "The file has other hard links; SixM does not write through links.", false;
        }
    }
    return true;
}

bool atomic_write(const fs::path& file, const std::string& data, std::string& error) {
    if (!safe_destination(file, error)) return false;
    const fs::path tmp = file.parent_path() / (file.filename().wstring() + L".sixm-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                                  std::to_wstring(GetTickCount64()) + L".tmp");
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return error = "Cannot write in " + utf8(file.parent_path().wstring()) + ".", false;
    DWORD written = 0;
    const bool ok = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size() &&
                    FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return error = "Could not replace " + utf8(file.filename().wstring()) + " (is it open in another program?).", false;
    }
    return true;
}

// ---- apply and roll back -----------------------------------------------------------------------------------

namespace {
struct Change {
    fs::path path;
    std::string before;
    bool existed = false;
};
void undo(const std::vector<Change>& done) {
    std::string ignored;
    for (auto it = done.rbegin(); it != done.rend(); ++it) {
        if (it->existed) atomic_write(it->path, it->before, ignored);
        else DeleteFileW(it->path.c_str());
    }
}
bool backup(const fs::path& dir, const std::string& name, const std::string& data, std::int64_t now, std::string& error) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path original = dir / wide(name + ".original.bak");
    if (!fs::exists(original, ec) && !atomic_write(original, data, error)) return false;
    if (!atomic_write(dir / wide(name + "." + std::to_string(now) + ".bak"), data, error)) return false;
    // Keep the newest eight timed backups.
    std::vector<fs::path> timed;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        const std::string f = utf8(e.path().filename().wstring());
        if (f.rfind(name + ".", 0) == 0 && f.size() > name.size() + 5 && f.find(".original.") == std::string::npos &&
            f.substr(f.size() - 4) == ".bak")
            timed.push_back(e.path());
    }
    std::sort(timed.begin(), timed.end());
    while (timed.size() > 8) {
        fs::remove(timed.front(), ec);
        timed.erase(timed.begin());
    }
    return true;
}
} // namespace

Value applied_json(const Target& target) {
    bool exists = false;
    const auto text = read_file(target.record, exists, 1u << 20);
    if (!exists) return Value();
    auto doc = json::parse(text);
    if (!doc || !doc->is_object() || doc->get_int("schema") != 1) return Value();
    Value files = Value::array();
    if (const Value* f = doc->find("files"); f && f->is_object())
        for (const auto& [name, rec] : f->as_object()) {
            Value written = Value::object();
            if (const Value* k = rec.find("keys"); k && k->is_object())
                for (const auto& [key, v] : k->as_object()) written.set(key, v.get_string("written"));
            files.push(obj({{"file", name}, {"values", written}}));
        }
    return obj({{"at", doc->get_number("at")}, {"files", files}});
}

namespace {
struct Want {
    std::string section, text, key;
};
using Plan = std::map<std::string, std::map<std::string, Want>>; // file -> host name -> value

Plan plan(const Adapter& adapter, const Values& preset, const Values& host, const Values& install, const Hardware& hw,
          Value& skipped) {
    Plan desired;
    for (const auto& k : keys()) {
        const auto it = adapter.keys.find(k.key);
        if (it == adapter.keys.end() || !it->second.supported) continue;
        const Support& s = it->second;
        const Resolved r = resolve(k.key, preset, host, install);
        std::string why;
        const std::string value = host_choice(s, k.key, r.value, hw, why);
        if (value.empty()) {
            skipped.push(obj({{"key", k.key}, {"reason", why}}));
            continue;
        }
        if (value == "default") continue;
        const auto m = s.map.find(value);
        why = m == s.map.end() ? "not offered by " + adapter.label : gpu_block(s, hw);
        if (why.empty()) why = gpu_value_block(k.key, value, hw);
        if (!why.empty()) {
            skipped.push(obj({{"key", k.key}, {"reason", why}}));
            continue;
        }
        desired[s.file][s.name] = {s.section, m->second, k.key};
    }
    return desired;
}

std::string env_text(const Plan& desired) {
    Value env = Value::object();
    if (const auto it = desired.find("launch-env"); it != desired.end())
        for (const auto& [name, want] : it->second)
            if (!want.text.empty()) env.set(name, want.text);
    return json::serialize(obj({{"schema", "sixm.host-launch-env.v1"}, {"env", env}}));
}
} // namespace

std::string launch_env_text(const Adapter& adapter, const Values& preset, const Values& host, const Values& install,
                            const Hardware& hw) {
    Value skipped = Value::array();
    return env_text(plan(adapter, preset, host, install, hw, skipped));
}

bool refresh_launch_env(const Adapter& adapter, const Values& preset, const Values& host, const Values& install,
                        const Hardware& hw, const Target& target, bool& changed, std::string& error) {
    changed = false;
    if (target.launch_env.empty()) return true;
    const std::string data = launch_env_text(adapter, preset, host, install, hw);
    bool existed = false;
    const std::string before = read_file(target.launch_env, existed, 1u << 20);
    if (existed ? before == data : data == env_text({})) return true; // no file and nothing to set: none is made
    std::error_code ec;
    fs::create_directories(target.launch_env.parent_path(), ec);
    if (!atomic_write(target.launch_env, data, error)) return false;
    changed = true;
    return true;
}

bool before_start(const Adapter& adapter, bool pending, const Values& preset, const Values& host, const Values& install,
                  const Hardware& hw, const Target& target, std::int64_t now_ms, Value& report, bool& changed,
                  std::string& error) {
    changed = false;
    if (!pending) return refresh_launch_env(adapter, preset, host, install, hw, target, changed, error);
    if (!apply(adapter, preset, host, install, hw, target, now_ms, report, error)) return false;
    changed = true;
    return true;
}

bool apply(const Adapter& adapter, const Values& preset, const Values& host, const Values& install, const Hardware& hw,
           const Target& target, std::int64_t now_ms, Value& report, std::string& error) {
    Value written = Value::array(), restored = Value::array(), skipped = Value::array(), unchanged = Value::array(), kept = Value::array();
    Plan desired = plan(adapter, preset, host, install, hw, skipped);

    // The record of what SixM wrote: {"schema":1,"at":ms,"files":{"settings.ini":{"existed":b,"keys":{name:{original,written,section}}}}}
    bool rec_exists = false;
    const auto rec_text = read_file(target.record, rec_exists, 1u << 20);
    Value record = obj({{"schema", 1}, {"at", static_cast<double>(now_ms)}, {"files", Value::object()}});
    Value old_files = Value::object();
    if (rec_exists) {
        auto doc = json::parse(rec_text);
        if (doc && doc->is_object() && doc->get_int("schema") == 1)
            if (const Value* f = doc->find("files"); f && f->is_object()) old_files = *f;
    }
    Value new_files = Value::object();
    std::vector<Change> done;

    for (const std::string file : {"settings.ini", "options.ini"}) {
        const fs::path path = file == "settings.ini" ? target.settings_ini : target.options_ini;
        const auto& need = desired[file];
        const Value* old = old_files.find(file);
        // A record written for another file (the installation's host or folder changed) is not ours to apply here.
        if (old && old->get_string("path") != utf8(path.wstring())) old = nullptr;
        const Value* old_keys = old ? old->find("keys") : nullptr;
        if (need.empty() && (!old_keys || !old_keys->is_object() || old_keys->as_object().empty())) continue;
        if (path.empty()) {
            undo(done);
            return error = adapter.label + " has no " + file + " in this installation.", false;
        }
        bool existed = false;
        const std::string before = read_file(path, existed, 1u << 20);
        if (!ini_text_ok(before, error)) {
            undo(done);
            error = utf8(path.filename().wstring()) + " was left unchanged: " + error;
            return false;
        }
        std::vector<IniEdit> edits;
        Value keys_rec = Value::object();
        for (const auto& [name, want] : need) {
            const auto cur = ini_get(before, name);
            Value original = cur ? Value(*cur) : Value();
            if (old_keys && old_keys->is_object())
                if (const Value* prev = old_keys->find(name); prev && prev->is_object())
                    if (const Value* o = prev->find("original")) original = *o;
            if (cur != want.text) {
                edits.push_back({want.section, name, want.text});
                written.push(obj({{"key", want.key}, {"file", file}, {"name", name}, {"value", want.text}}));
            } else {
                unchanged.push(want.key);
            }
            keys_rec.set(name, obj({{"original", original}, {"written", want.text}, {"section", want.section}, {"key", want.key}}));
        }
        if (old_keys && old_keys->is_object())
            for (const auto& [name, prev] : old_keys->as_object()) {
                if (need.count(name)) continue;
                const auto cur = ini_get(before, name);
                if (cur && *cur == prev.get_string("written")) {
                    const Value* o = prev.find("original");
                    const std::string back = o && o->is_string() ? o->as_string() : std::string("default");
                    edits.push_back({prev.get_string("section"), name, back});
                    restored.push(obj({{"key", prev.get_string("key")}, {"file", file}, {"name", name}, {"value", back}}));
                } else {
                    kept.push(obj({{"key", prev.get_string("key")}, {"file", file}, {"name", name},
                                   {"reason", "changed outside SixM since it was applied; left as it is"}}));
                }
            }
        const std::string after = edits.empty() ? before : ini_set(before, edits);
        if (after != before) {
            if (existed && !backup(target.backups, file, before, now_ms, error)) {
                undo(done);
                error = "Could not back up " + file + ": " + error;
                return false;
            }
            std::error_code ec;
            fs::create_directories(path.parent_path(), ec);
            if (!atomic_write(path, after, error)) {
                undo(done);
                return false;
            }
            done.push_back({path, before, existed});
            bool again = false;
            if (read_file(path, again, 2u << 20) != after) {
                undo(done);
                return error = file + " did not read back as written; the previous file was restored.", false;
            }
        }
        const bool created = old ? old->get_bool("created") : !existed;
        if (!keys_rec.as_object().empty()) new_files.set(file, obj({{"created", created}, {"path", utf8(path.wstring())}, {"keys", keys_rec}}));
    }

    if (!target.launch_env.empty()) {
        Value env = Value::object();
        for (const auto& [name, want] : desired["launch-env"])
            if (!want.text.empty()) {
                env.set(name, want.text);
                written.push(obj({{"key", want.key}, {"file", "launch-env.json"}, {"name", name}, {"value", want.text}}));
            }
        const std::string data = json::serialize(obj({{"schema", "sixm.host-launch-env.v1"}, {"env", env}}));
        bool existed = false;
        const std::string before = read_file(target.launch_env, existed, 1u << 20);
        if (before != data) {
            std::error_code ec;
            fs::create_directories(target.launch_env.parent_path(), ec);
            if (!atomic_write(target.launch_env, data, error)) {
                undo(done);
                return false;
            }
            done.push_back({target.launch_env, before, existed});
        }
    }

    record.set("files", new_files);
    std::error_code ec;
    fs::create_directories(target.record.parent_path(), ec);
    if (!atomic_write(target.record, json::serialize(record), error)) {
        undo(done);
        error = "Could not save what SixM changed: " + error;
        return false;
    }
    report = obj({{"written", written}, {"restored", restored}, {"unchanged", unchanged}, {"skipped", skipped}, {"kept", kept},
                  {"at", static_cast<double>(now_ms)}});
    return true;
}

bool rollback(const Target& target, Value& report, std::string& error) {
    bool rec_exists = false;
    const auto rec_text = read_file(target.record, rec_exists, 1u << 20);
    std::optional<Value> doc;
    if (rec_exists)
        if (auto parsed = json::parse(rec_text)) doc = parsed.value();
    if (!doc || !doc->is_object() || doc->get_int("schema") != 1 || !doc->find("files") || !doc->find("files")->is_object())
        return error = "No valid graphics change record to restore.", false;
    Value restored = Value::array();
    std::vector<Change> done;
    if (doc && doc->is_object())
        if (const Value* files = doc->find("files"); files && files->is_object())
            for (const auto& [name, rec] : files->as_object()) {
                if (name != "settings.ini" && name != "options.ini") continue;
                const fs::path path = name == "settings.ini" ? target.settings_ini : target.options_ini;
                if (path.empty() || rec.get_string("path") != utf8(path.wstring())) continue;
                bool existed = false, have = false;
                const std::string before = read_file(path, existed, 1u << 20);
                const std::string original = read_file(target.backups / wide(name + ".original.bak"), have, 1u << 20);
                if ((!have && !rec.get_bool("created")) || original.size() > (1u << 20)) {
                    undo(done);
                    return error = "Cannot restore the original backup for " + name + ".", false;
                }
                if (have) {
                    if (!atomic_write(path, original, error)) {
                        undo(done);
                        return false;
                    }
                    done.push_back({path, before, existed});
                    restored.push(name);
                } else if (rec.get_bool("created") && existed) {
                    // SixM created this file: it goes, as it was not there before.
                    std::string why;
                    if (!safe_destination(path, why) || !DeleteFileW(path.c_str())) {
                        undo(done);
                        return error = "Could not remove " + name + ": " + why, false;
                    }
                    done.push_back({path, before, existed});
                    restored.push(name);
                }
            }
    if (!target.launch_env.empty()) {
        std::error_code ec;
        if (fs::exists(target.launch_env, ec)) {
            std::string why;
            if (!safe_destination(target.launch_env, why) || !DeleteFileW(target.launch_env.c_str())) {
                undo(done);
                return error = "Could not remove the staged launch settings.", false;
            }
            restored.push("launch-env.json");
        }
    }
    std::error_code ec;
    fs::remove(target.record, ec);
    // The original backups are spent: the next apply records the restored files as the new originals.
    for (const char* name : {"settings.ini", "options.ini"}) fs::remove(target.backups / wide(std::string(name) + ".original.bak"), ec);
    report = obj({{"restored", restored}});
    return true;
}

} // namespace sixm_launcher::gfx
