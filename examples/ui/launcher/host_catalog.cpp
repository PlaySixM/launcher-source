// See host_catalog.hpp. Layouts from each port's packaging scripts and docs (2026-12-14), via SixM
// tools/hosts/host-profiles.json.
#include "host_catalog.hpp"
#include "service.hpp"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string_view>
#include <tuple>
#include <system_error>

namespace sixm::launcher::hosts {
namespace fs = std::filesystem;
namespace {

// What a player installs instead of a port SixM cannot run (SixM tools/hosts/host-profiles.json "instead"). The pages are the
// distribution's choice (service.json "port_pages"); without one the launcher names the port and shows no link.
constexpr const char* kLarp131 = "LarpCity 1.3.1";
constexpr const char* kLarp131Url = SERVICE_PAGE_LARPCITY;
constexpr const char* kVodkaLatest = "Vodka Continued 1.1.1";
constexpr const char* kVodkaLatestUrl = SERVICE_PAGE_VODKA_CONTINUED;
// VODKA for AMD Radeon cards: where the Installations page sends a player who chooses VODKA RDNA.
constexpr const char* kVodkaRdna = "VODKA RDNA";
constexpr const char* kVodkaRdnaUrl = SERVICE_PAGE_VODKA_RDNA;

enum class VersionKind { none, build_id, json_version };

/// Another port than the ones with a host profile of their own (SixM tools/hosts/host-profiles.json "forks"), prepared and started
/// as host "vodka": its program, the library that reads its settings when the program does not (a converted game), what to do
/// when the program is not there yet, the prefix of its release names, and the small file, line start and text its version
/// stands behind.
struct Engine {
    const char* program = "";
    const char* library = "";
    const char* missing = "";
    const char* prefix = "";
    const char* file = "";
    const char* line = "";
    const char* after = "";
    const char* needs = "";   ///< one more file its own launcher makes (the graphics programs of a converted game)
};

struct Rule {
    Port port;
    std::vector<const char*> all;      ///< every file must exist
    std::vector<const char*> any;      ///< at least one of these files, or of `text`, or of `extensions`
    std::vector<std::pair<const char*, const char*>> text; ///< (file, contains) case-insensitive
    std::vector<const char*> extensions;
    VersionKind version = VersionKind::none;
    const char* version_file = "";     ///< build_id: the tag; others: the file
    const char* version_prefix = "";
    bool (*also)(const fs::path& root) = nullptr; ///< one more alternative, checked like `any`
    Engine engine{};
};

bool rdna_marked(const fs::path& root);
bool without_larp_exe(const fs::path& root);
bool bogdy_settings(const fs::path& root);

/// A port of the "forks" table: recognised by its files, prepared as host "vodka".
Rule fork(const char* id, const char* label, std::vector<const char*> all, Engine engine, std::vector<const char*> any = {},
          std::vector<std::pair<const char*, const char*>> text = {}) {
    Rule r;
    r.port = {id, label, "vodka", "vodka", ""};
    r.all = std::move(all);
    r.any = std::move(any);
    r.text = std::move(text);
    r.engine = engine;
    return r;
}

const std::vector<Rule>& rules() {
    static const std::vector<Rule> table = {
        // Vodka Continued (ClemEsBot1/vodka-continued): VODKA with its program renamed; prepared as VODKA. Before VODKA: after
        // an update a folder can hold both programs (vodka_program).
        {{"vodka-continued", "Vodka Continued", "vodka", "vodka", ""}, {"vodka-continued.exe"}, {}, {}, {}, VersionKind::build_id, "VODKA-BUILD-ID:"},
        // VODKA RDNA (VGLALALA/vodka-rdna), an AMD fork with VODKA's files, command line, LARP_* settings and mods loader:
        // prepared and started through the VODKA host profile (SixM review of 1.4.0, 2026-12-16). Told apart by its folder
        // (vodka_rdna_folder: play.ps1 or the fork's README beside vodka.exe).
        {{"vodka-rdna", "VODKA RDNA", "vodka", "vodka", ""}, {"vodka.exe"}, {}, {}, {}, VersionKind::build_id, "VODKA-BUILD-ID:", "", rdna_marked},
        {{"vodka", "VODKA", "vodka", "vodka", ""}, {"vodka.exe"}, {}, {}, {}, VersionKind::build_id, "VODKA-BUILD-ID:"},
        fork("coroq", "Coroq", {"native/coroq-engine.exe"}, {"native/coroq-engine.exe", "", "", "coroq-", "RELEASE_NOTES.md", "#"}),
        fork("victory-bogdy", "Victory Bogdy", {"native/bogdy-engine.exe"}, {"native/bogdy-engine.exe", "", "", "bogdy-", "RELEASE_NOTES.md", "#"}),
        // Victory Bogdy 3.2 DELUXE is built on Darner: its launcher makes a Windows program of the player's own game in native\.
        fork("victory-bogdy", "Victory Bogdy", {"victory-amd.exe"}, {"native/victory-amd.exe", "native/bogdy_native.dll", "Start Victory Bogdy DELUXE once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.", "bogdy-deluxe-", "LEEME.md", "", "Bogdy ", "native/render.pack"}, {"native/bogdy_native.dll"}, {{"LEEME.md", "DELUXE"}}),
        // Victory Bogdy 2 and 3 are built on VIctory: told apart from other builds with that program name by its own settings.
        [] {
            Rule r = fork("victory-bogdy", "Victory Bogdy", {"victory-amd.exe"}, {"victory-amd.exe", "", "Start Victory Bogdy DELUXE once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.", "bogdy-"});
            r.also = bogdy_settings;
            return r;
        }(),
        fork("kelvaroq", "Kelvaroq", {"native/kelvaroq-engine.exe"}, {"native/kelvaroq-engine.exe", "", "", "kelvaroq-", "RELEASE_NOTES.md", "#"}),
        fork("indica", "Indica", {"native/indica-engine.exe"}, {"native/indica-engine.exe", "", "", "indica-", "RELEASE_NOTES.md", "#"}),
        fork("pegasus", "PegasusVI", {"bin/pegasus.exe"}, {"bin/pegasus.exe", "", "", "pegasus-", "README.md", "", "PegasusVI v"}),
        fork("revive", "Project ReVIve", {"revive-runtime.exe"}, {"revive-runtime.exe", "", "", "revive-", "MANIFEST.txt", "version "}),
        fork("vespera", "Vespera", {"bin/vespera.exe"}, {"bin/vespera.exe", "", "", "vespera-", "VERSION"}),
        fork("tequila-classic", "TEQUILA", {"tequila.exe"}, {"tequila.exe", "", "", "tequila-", "CHANGELOG.md", "##"}),
        fork("tequila", "TEQUILA", {"launch.exe", "runner/bin/larp.exe"}, {"runner/bin/larp.exe", "", "", "tequila-", "runner/BUILD.txt"}),
        fork("larp-navi", "Larp-Navi", {"bin/larp.exe", "Larp-Navi.exe"}, {"bin/larp.exe", "", "", "navi-", "BUILD.txt", "", "Larp-Navi v"}),
        // Ports with a program of LarpCity's name and no host profile of their own, before LarpCeption, larp-amd and LarpCity.
        fork("sauce", "Sauce", {"bin/larp.exe"}, {"bin/larp.exe", "", "", "sauce-", "BUILD.txt", "", "Sauce v"}, {}, {{"BUILD.txt", "Sauce v"}}),
        fork("kittygasm", "KittyGasm", {"bin/larp.exe"}, {"bin/larp.exe", "", "", "kittygasm-", "BUILD.txt", "", "KittyGasm GTA6 v"}, {}, {{"BUILD.txt", "KittyGasm"}}),
        fork("battlemage", "Battlemage Unified", {"bin/larp.exe", "larp-launcher.exe", "routes/virage-reference.json"}, {"bin/larp.exe", "", "", "battlemage-"}),
        fork("ryuki", "RYUKI", {"RYUKI.exe", "Larp/bin/larp.exe"}, {"Larp/bin/larp.exe", "", "", "ryuki-", "RELEASE-NOTES.txt", "", "RYUKI V"}),
        fork("larpception", "LarpCeption", {"bin/larp.exe"}, {"bin/larp.exe", "", "", "ception-", "BUILD.txt", "", "LarpCeption v"}, {}, {{"BUILD.txt", "LarpCeption"}}),
        fork("larp-amd-rdna1", "larp-amd RDNA1", {"bin/larp.exe", "version.toml"}, {"bin/larp.exe", "", "", "rdna1-", "version.toml", "version"}),
        fork("smoothlarp", "Smoothlarp", {"bin/larp.exe"}, {"bin/larp.exe", "", "", "smooth-", "BUILD.txt"}, {"bin/ultrawide/VI-Ultrawide.dll"},
             {{"BUILD.txt", "zyanth"}, {"logs/play.log", "zyanth"}}),
        fork("clancy", "Clancy", {"bin/clancy.exe"}, {"bin/clancy.exe", "", "", "clancy-", "VERSION"}),
        fork("thanos-larp", "Thanos Larp", {"bin/Thanos Larp.exe"}, {"bin/Thanos Larp.exe", "", "", "thanos-", "version.txt"}),
        fork("bandaid", "bandaid", {}, {"bandaid.exe", "", "", "bandaid-"}, {"bandaid.exe"}),
        fork("bandaid", "bandaid", {}, {"bin/bandaid.exe", "", "", "bandaid-"}, {"bin/bandaid.exe"}),
        fork("whiskey", "Whiskey", {"whiskey.exe"}, {"whiskey.exe", "", "", "whiskey-", "CHANGELOG.md", "##"}),
        fork("dukkan", "DukkanGames Port", {"DukkanGamesEngine.exe"}, {"DukkanGamesEngine.exe", "", "", "dukkan-", "CHANGELOG.md", "##"}),
        fork("victory", "VIctory", {"victory.exe"}, {"victory.exe", "", "", "victory-", "CHANGELOG.md", "##"}),
        fork("port-gellhorn", "Port Gellhorn", {"port-gellhorn.exe"}, {"port-gellhorn.exe", "", "", "gellhorn-"}),
        fork("beer", "Beer", {"bin/beer.exe"}, {"bin/beer.exe", "", "", "beer-", "CHANGELOG.md", "##"}),
        fork("hyperport", "Hyperport", {"Hyperport.exe"}, {"Hyperport.exe", "", "", "hyperport-", "README.md", "", "Hyperport Reborn v"}),
        fork("mandy", "Mandy", {"leonida.exe"}, {"leonida.exe", "", "", "mandy-"}),
        fork("suspect", "Suspect Classic", {"suspect-classic.exe"}, {"suspect-classic.exe", "", "", "suspect-", "build-info.json", "", "\"version\""}),
        fork("darner", "Darner", {"darner.exe"}, {"native/darner.exe", "native/darner_native.dll",
             "Start Darner once with darner.exe and let it load the game (it makes the PC program SixM needs), close it, then press Prepare again.", "darner-"}),
        // Built on CoinTosser's Hustler: a launcher that makes a Windows program of the player's own game (bin\\larp.exe or hustler.exe).
        fork("golden-hour", "Golden Hour", {"GoldenHour.exe", "bin/hustler_game.dll"}, {"bin/larp.exe", "bin/hustler_game.dll", "Start Golden Hour once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.", "goldenhour-", "golden-hour-build.json", "", "\"date\"", "bin/render.pack"}),
        fork("larpsandwich", "LarpSandwich Native", {"LarpSandwich.exe", "bin/hustler_game.dll"}, {"bin/larp.exe", "bin/hustler_game.dll", "Start SETUP.cmd in the LarpSandwich folder, start the game once with LarpSandwich.exe (it makes the PC program SixM needs), close it, then press Prepare again.", "sandwich-", "", "", "", "bin/render.pack"}),
        fork("fidelity", "Fidelity on Hustler", {"bin/hustler_game.dll"}, {"bin/hustler.exe", "bin/hustler_game.dll", "Start SETUP.cmd in the Fidelity folder, start the game once with START.cmd (it makes the PC program SixM needs), close it, then press Prepare again.", "fidelity-", "version.json", "", "Fidelity Hustler v", "bin/render.pack"}, {"Fidelity-Enhance.exe"}, {{"version.json", "Fidelity Hustler"}}),
        fork("hustler-amd", "Hustler AMD", {"HustlerAMD.exe", "amd/hustler_builder.exe"}, {"bin/hustler.exe", "bin/hustler_game.dll", "Start Hustler AMD once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.", "hustleramd-"}),
        fork("arc-cointosser", "Arc-Cointosser", {"arc-cointosser/bin/hustler_game.dll"}, {"arc-cointosser/bin/larp.exe", "arc-cointosser/bin/hustler_game.dll", "Press Set up in Arc VI.exe and start the game once (it makes the PC program SixM needs), close it, then press Prepare again.", "arc-", "arc-cointosser/version.txt", "", "Arc-Cointosser v", "arc-cointosser/bin/render.pack"}),
        fork("hustler", "Hustler", {"bin/hustler_game.dll"}, {"bin/larp.exe", "bin/hustler_game.dll", "Start this port once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.", "hustler-", "", "", "", "bin/render.pack"}),
        fork("nerr", "Nerr", {"runtime/bin/hustler_game.dll"}, {"runtime/bin/larp.exe", "runtime/bin/hustler_game.dll",
             "Start Nerr once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.", "nerr-", "RELEASE.json", "", "\"version\""}),
        // Larp More Better from 0.9 on converts the game into a program of its own (Native Setup), larp.exe beside its launcher.
        // A folder that also has bin\larp.exe is 0.8.1 or older below.
        [] {
            Rule r = fork("larp-more-better-native", "Larp More Better", {"larp-launcher.exe", "release-manifest.json"}, {"larp.exe", "larp_runtime.dll",
                "Start Larp More Better once with its own launcher and let it finish Native Setup (it makes the PC program SixM needs), close it, then press Prepare again.",
                "lmb-", "release-manifest.json", "", "\"version\""});
            r.also = without_larp_exe;
            return r;
        }(),
        {{"pengvin", "PengVIn", "other", "", "A static recompilation with a Vulkan renderer that each player builds; SixM's in-game part draws with Direct3D 12 and has nowhere to load.",
          "SixM can't work with PengVIn, because PengVIn draws the game with Vulkan and SixM needs Direct3D 12; install Vodka Continued 1.1.1 instead.", kVodkaLatest, kVodkaLatestUrl},
         {"PengVIn.exe"}},
        {{"wingvin", "WingVIn", "other", "", "PengVIn for Windows: a Vulkan renderer with its own graphics driver, and its own mod format (mod.toml) with no place for a library.",
          "SixM can't work with WingVIn, because WingVIn draws the game with Vulkan and SixM needs Direct3D 12; install Vodka Continued 1.1.1 instead.", kVodkaLatest, kVodkaLatestUrl},
         {"WingVIn.exe"}},
        {{"kittensx", "KittenSX", "other", "", "It loads libraries (KITTENSX_LOAD_DLLS), but draws the game with Vulkan and a driver of its own; SixM's in-game part draws with Direct3D 12.",
          "SixM can't work with KittenSX, because KittenSX draws the game with Vulkan and SixM needs Direct3D 12; install Vodka Continued 1.1.1 instead.", kVodkaLatest, kVodkaLatestUrl},
         {"kittensx.exe"}},
        {{"enginehook", "EngineHook", "other", "", "Its program has none of the settings SixM's module can be loaded with, only a mod format of its own (3.2, read 2026-12-29).",
          "SixM can't work with EngineHook, because it has no way to load SixM's game files; install Vodka Continued 1.1.1 instead.", kVodkaLatest, kVodkaLatestUrl},
         {"enginehook.exe"}},
        {{"pinga", "PINGA", "other", "", "It runs Direct3D 12 through a translation to Vulkan with an AMD driver of its own that only PINGA.exe sets up, for graphics cards without ray tracing.",
          "SixM can't start PINGA, because only PINGA's own launcher can set up its graphics driver; install Vodka Continued 1.1.1 instead.", kVodkaLatest, kVodkaLatestUrl},
         {"PINGA.exe", "PINGA/engine/amd/larp.exe"}},
        {{"minixs", "MiniXS", "larp", "", "A single-program LarpCity fork that is started in a way of its own (MiniXS.exe play), which SixM does not know, and that has no version mark.",
          "SixM can't start MiniXS, because MiniXS starts the game in its own way; install LarpCity 1.3.1 instead.", kLarp131, kLarp131Url},
         {"MiniXS.exe"}},
        // Larp More Better up to 0.8.1: prepared through the larp-amd profile. No larp-amd build has bin\version.json and
        // larp-launcher.exe; launcher.cmd only up to its 0.6.
        {{"larp-more-better", "Larp More Better", "larp", "larp-amd", ""}, {"bin/larp.exe", "bin/version.json", "larp-launcher.exe"}, {}, {}, {}, VersionKind::json_version, "bin/version.json"},
        {{"larp-amd", "larp-amd", "larp", "larp-amd", ""}, {"bin/larp.exe", "launcher.cmd"}},
        {{"larp", "Larp (LarpCity)", "larp", "larp", ""}, {"bin/larp.exe"}},
        {{"whiplash", "Whiplash", "other", "whiplash", "",
          "Whiplash has no way to load SixM's game files; install LarpCity 1.3.1 instead.", kLarp131, kLarp131Url}, {}, {"whiplash.ini", "whiplash.toml", "bin/run-whiplash.ps1"}},
        {{"linux-only", "Linux-only port", "other", "", "A Linux package (AppImage or Flatpak), such as VIctory-xmem or larp-amd-linux. VIctory-xmem has no mods loader at all; larp-amd-linux runs the game under Wine with an older LarpCity mods loader. The SixM launcher and client run on Windows only.",
          "SixM runs on Windows only, and this Linux build cannot load SixM's game files; on Windows, install LarpCity 1.3.1 instead.", kLarp131, kLarp131Url},
         {}, {}, {}, {".appimage", ".flatpak"}},
    };
    return table;
}

bool is_file(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

bool without_larp_exe(const fs::path& root) { return !is_file(root / L"bin" / L"larp.exe"); }

std::string read_small(const fs::path& p, std::uintmax_t limit = 1u << 20) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) > limit || ec) return {};
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(std::string s) {
    const auto b = s.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
    if (b == std::string::npos) return {};
    s = s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
    return s;
}

/// VODKA RDNA's marks beside vodka.exe (vodka_rdna_folder): play.ps1, or a README.md line that is exactly "# vodka-rdna"
/// (any case; spaces or tabs after "#" and at the end). The same rule as SixM's Prepare-FreeroamHost.ps1 (RdnaFolder),
/// Freeroam-Join.ps1 and tools/hosts/SixMHosts.psm1 (Test-VodkaRdnaFolder): '(?m)^#[ \t]*vodka-rdna[ \t]*\r?$' in a README.md
/// of at most 1 MB.
bool rdna_marked(const fs::path& root) {
    if (is_file(root / L"play.ps1")) return true;
    std::string text = read_small(root / L"README.md");
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    const auto blank = [](char c) { return c == ' ' || c == '\t'; };
    for (std::size_t at = 0; at < text.size();) {
        const auto end = text.find('\n', at);
        std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] == '#') {
            std::size_t i = 1;
            while (i < line.size() && blank(line[i])) ++i;
            if (lower(line.substr(i, 10)) == "vodka-rdna") {
                i += 10;
                while (i < line.size() && blank(line[i])) ++i;
                if (i == line.size()) return true;
            }
        }
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return false;
}

/// Printable ASCII only, at most 64 characters: a version shown in the launcher.
std::string clean(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c < 0x20 || c > 0x7e; }), s.end());
    return s.substr(0, 64);
}

bool matches(const Rule& r, const fs::path& root) {
    for (const char* f : r.all)
        if (!is_file(root / fs::path(f))) return false;
    const bool alternatives = !r.any.empty() || !r.text.empty() || !r.extensions.empty() || r.also;
    if (!alternatives) return !r.all.empty();
    for (const char* f : r.any)
        if (is_file(root / fs::path(f))) return true;
    for (const auto& [file, needle] : r.text)
        if (lower(read_small(root / fs::path(file))).find(lower(needle)) != std::string::npos) return true;
    if (r.also && r.also(root)) return true;
    if (!r.extensions.empty()) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
            if (!e.is_regular_file(ec)) continue;
            std::wstring ext = e.path().extension().wstring();
            for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(c));
            for (const char* want : r.extensions)
                if (ext == std::wstring(want, want + std::char_traits<char>::length(want))) return true;
        }
    }
    return false;
}

/// How a port's program takes SixM's module, read from its own setting names (the file is read, never run): "mods", "list",
/// "host" or "early"; "none" when it has no way in; empty when it is no such program. The same rules as Get-PortSwitches in
/// SixM's Prepare-FreeroamHost.ps1. Remembered for as long as the file is the same: the launcher looks at a folder often.
struct Switches {
    std::string prefix; ///< of its own settings, COROQ in COROQ_DATA_DIR
    std::string way;
    bool engine = false; ///< runs the game itself, drawn with Direct3D 12: a port's launcher has the same setting names, not these
};
Switches switches(const fs::path& file) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size > (512u << 20)) return {};
    const auto written = fs::last_write_time(file, ec);
    static std::mutex mutex;
    static std::map<std::wstring, std::tuple<std::uintmax_t, fs::file_time_type, Switches>> known;
    {
        const std::lock_guard lock(mutex);
        const auto it = known.find(file.native());
        if (it != known.end() && std::get<0>(it->second) == size && std::get<1>(it->second) == written) return std::get<2>(it->second);
    }
    const std::string text = read_small(file, size);
    const auto capital = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); };
    std::vector<std::string> prefixes;
    for (const char* name : {"_DATA_DIR", "_CACHE_DIR", "_GAME_DIR"}) {
        for (auto at = text.find(name); at != std::string::npos; at = text.find(name, at + 1)) {
            // The program's strings lie one after another without a gap: the shortest run of capitals is the prefix alone.
            auto from = at;
            while (from > 0 && at - from < 24 && capital(text[from - 1])) --from;
            if (at - from >= 3 && at - from < 24) prefixes.push_back(text.substr(from, at - from));
        }
    }
    std::sort(prefixes.begin(), prefixes.end(), [](const auto& a, const auto& b) { return a.size() != b.size() ? a.size() < b.size() : a < b; });
    prefixes.erase(std::unique(prefixes.begin(), prefixes.end()), prefixes.end());
    static constexpr std::string_view module = "vicehook";
    const auto same = [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; };
    const bool knows_vicehook = !prefixes.empty() && std::search(text.begin(), text.end(), module.begin(), module.end(), same) != text.end();
    const bool engine = text.find("XGameRuntime") != std::string::npos && text.find("D3D12CreateDevice") != std::string::npos;
    Switches out{prefixes.empty() ? "" : prefixes.front(), prefixes.empty() ? "" : "none", engine};
    for (const auto& prefix : prefixes) {
        const auto has = [&](const char* setting) { return text.find(prefix + setting) != std::string::npos; };
        const char* found = knows_vicehook && has("_MODS_DIR") ? "mods" : has("_LOAD_DLLS") ? "list" : has("_PLUGIN_HOST") ? "host" : has("_MFG_UNLOCKER_DLL") ? "early" : "";
        if (*found) { out = {prefix, found, engine}; break; }
    }
    const std::lock_guard lock(mutex);
    if (known.size() > 256) known.clear();
    known[file.native()] = {size, written, out};
    return out;
}
std::string way_in(const fs::path& file) { return switches(file).way; }
bool bogdy_settings(const fs::path& root) { return switches(root / L"victory-amd.exe").prefix == "BOGDY"; }

/// The first version number in a line: digits and what follows ("1.5.1", "0.3.0-testfix.1"), after a "v" or not. `dotted`: with a dot
/// after its first digits.
std::string version_in(const std::string& line, bool dotted) {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto word = [&](char c) { return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (!digit(line[i])) continue;
        const std::size_t before = i > 0 && line[i - 1] == 'v' ? i - 1 : i;
        std::size_t end = i;
        while (end < line.size() && digit(line[end])) ++end;
        if ((before > 0 && word(line[before - 1])) || (dotted && !(end + 1 < line.size() && line[end] == '.' && digit(line[end + 1])))) { i = end; continue; }
        while (end < line.size() && end - i < 22 && (digit(line[end]) || (line[end] >= 'a' && line[end] <= 'z') || line[end] == '.' || line[end] == '-')) ++end;
        while (line[end - 1] == '.' || line[end - 1] == '-') --end;
        return line.substr(i, end - i);
    }
    return {};
}

std::string engine_version(const Engine& e, const fs::path& root) {
    if (!*e.file) return {};
    const std::string text = read_small(root / fs::path(e.file)), start = e.line, after = e.after;
    for (std::size_t at = 0; at < text.size();) {
        const auto end = text.find('\n', at);
        std::string line = trim(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
        at = end == std::string::npos ? text.size() : end + 1;
        if (line.rfind(trim(start), 0) != 0) continue;
        if (!after.empty()) {
            const auto found = line.find(after);
            if (found == std::string::npos) continue;
            // "PegasusVI v": the v belongs to the number.
            line = line.substr(found + after.size() - (after.back() == 'v' ? 1 : 0));
        }
        if (const auto v = version_in(line, start == "#"); !v.empty()) return v;
    }
    return {};
}

std::string version_of(const Rule& r, const fs::path& root, bool read_build_ids, std::string& source) {
    switch (r.version) {
    case VersionKind::build_id: {
        if (!read_build_ids) return {};
        const std::string bytes = read_small(root / fs::path(r.all.front()), 128u << 20);
        const std::string tag = r.version_file;
        for (auto at = bytes.find(tag); at != std::string::npos; at = bytes.find(tag, at + tag.size())) {
            const auto start = at + tag.size();
            if (bytes.size() - start < 28) break;
            const std::string id = bytes.substr(start, 12);
            if (id.find_first_not_of("0123456789abcdef") == std::string::npos && bytes[start + 12] == '-' &&
                bytes.substr(start + 13, 14).find_first_not_of("0123456789") == std::string::npos && bytes[start + 27] == ';') {
                source = "build ID";
                return "build " + id;
            }
        }
        return {};
    }
    case VersionKind::json_version: {
        // {"version": "0.8.1"} or "v0.6.0", as text: the first "version" and the string after it.
        const std::string text = read_small(root / fs::path(r.version_file), 1u << 16);
        const auto at = text.find("\"version\"");
        const auto colon = at == std::string::npos ? at : text.find(':', at + 9);
        const auto q1 = colon == std::string::npos ? colon : text.find('"', colon + 1);
        const auto q2 = q1 == std::string::npos ? q1 : text.find('"', q1 + 1);
        if (q2 == std::string::npos || q2 - q1 < 2 || q2 - q1 > 26) return {};
        std::string v = lower(text.substr(q1 + 1, q2 - q1 - 1));
        if (v[0] == 'v') v.erase(0, 1);
        if (v.empty() || !std::isdigit(static_cast<unsigned char>(v[0])) || v.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos) return {};
        source = r.version_file;
        return v;
    }
    case VersionKind::none: break;
    }
    return {};
}

} // namespace

const std::vector<Port>& ports() {
    static const std::vector<Port> list = [] {
        std::vector<Port> out;
        for (const auto& r : rules())
            if (out.empty() || std::string(out.back().id) != r.port.id) out.push_back(r.port);
        return out;
    }();
    return list;
}

const char* release_page(const std::string& label) {
    if (label == kLarp131) return kLarp131Url;
    if (label == kVodkaLatest) return kVodkaLatestUrl;
    if (label == kVodkaRdna) return kVodkaRdnaUrl;
    return "";
}

fs::path vodka_program(const fs::path& dir) {
    const fs::path renamed = dir / L"vodka-continued.exe";
    return is_file(renamed) ? renamed : dir / L"vodka.exe";
}

bool vodka_rdna_folder(const fs::path& dir) {
    return !dir.empty() && is_file(dir / L"vodka.exe") && rdna_marked(dir);
}

const Port* port(const std::string& id) {
    for (const auto& p : ports())
        if (id == p.id) return &p;
    return nullptr;
}

bool other_port(const std::string& id) {
    if (id == kOtherPort) return true;
    return std::any_of(rules().begin(), rules().end(), [&](const Rule& r) { return id == r.port.id && *r.engine.program; });
}

std::string shown_port_version(const std::string& version) {
    if (version.rfind("port-", 0) == 0)  // port-<name>-build-<hash>
        if (const auto at = version.find("-build"); at != std::string::npos) return version.substr(at + 1);
    std::size_t longest = 0; // "bogdy-deluxe-" before "bogdy-"
    for (const auto& r : rules())
        if (const std::string_view prefix = r.engine.prefix; prefix.size() > longest && version.starts_with(prefix)) longest = prefix.size();
    return version.substr(longest);
}

Detected identify_unknown(const fs::path& root) {
    Detected d;
    std::error_code ec;
    if (root.empty() || is_file(root / L"vodka.exe") || is_file(root / L"vodka-continued.exe")) return d;
    // LarpCity and larp-amd are started by their own scripts.
    if (is_file(root / L"bin/larp.exe") && (is_file(root / L"bin/launch.ps1") || is_file(root / L"bin/launch2.ps1") || is_file(root / L"launcher.cmd"))) return d;
    std::vector<std::pair<std::uintmax_t, fs::path>> programs;
    for (const wchar_t* sub : {L"", L"bin", L"native", L"runtime/bin"}) {
        const fs::path folder = *sub ? root / sub : root;
        for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code file_ec;
            if (!it->is_regular_file(file_ec) || file_ec) continue;
            std::wstring name = it->path().filename().wstring();
            for (wchar_t& c : name) c = static_cast<wchar_t>(std::towlower(c));
            const auto size = it->file_size(file_ec);
            if (file_ec || !name.ends_with(L".exe") || size < (1u << 20) || size > (128u << 20) || name.find(L"launcher") != std::wstring::npos ||
                name.find(L"setup") != std::wstring::npos) continue;
            programs.emplace_back(size, it->path());
        }
        ec.clear();
    }
    std::stable_sort(programs.begin(), programs.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (programs.size() > 6) programs.resize(6);
    for (const auto& [size, path] : programs) {
        const Switches found = switches(path);
        if (found.way.empty() || found.way == "none" || !found.engine) continue;
        std::string label;
        for (const wchar_t c : path.stem().wstring()) label += c >= 0x20 && c <= 0x7e ? static_cast<char>(c) : '_';
        std::string slug;
        for (const char c : lower(label))
            if (std::isalnum(static_cast<unsigned char>(c))) slug += c;
            else if (!slug.empty() && slug.back() != '-') slug += '-';
        while (!slug.empty() && slug.back() == '-') slug.pop_back();
        if (slug.empty()) slug = "port";
        d.found = true;
        d.id = kOtherPort;
        d.label = clean(label);
        d.family = d.host = "vodka";
        d.root = root;
        d.program = path;
        d.version_prefix = "port-" + slug.substr(0, 24) + "-";
        return d;
    }
    return d;
}

Detected identify(const fs::path& dir, bool read_build_ids) {
    Detected d;
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) return d;
    // LarpCity FULL archives unpack into a Larp\ folder: the folder above it works too.
    for (const fs::path root : {dir, dir / L"Larp"}) {
        if (!fs::is_directory(root, ec)) continue;
        for (const auto& r : rules()) {
            if (!matches(r, root)) continue;
            d.found = true;
            d.id = r.port.id;
            d.label = r.port.label;
            d.family = r.port.family;
            d.host = r.port.host;
            d.reason = r.port.reason;
            d.message = r.port.message;
            d.instead_label = r.port.instead_label;
            d.instead_url = r.port.instead_url;
            d.root = root;
            if (*r.engine.program) {
                d.program = root / fs::path(r.engine.program);
                d.version_prefix = r.engine.prefix;
                d.version = engine_version(r.engine, root);
                if (!d.version.empty()) d.version_source = r.engine.file;
                const std::string way = is_file(d.program) ? way_in(*r.engine.library ? root / fs::path(r.engine.library) : d.program) : std::string();
                // A converted game is there once its own launcher has made all of it: its program, library and graphics programs.
                const char* absent = "";
                for (const char* part : {r.engine.program, r.engine.library, r.engine.needs})
                    if (*part && !*absent && !is_file(root / fs::path(part))) absent = part;
                if (*absent) {
                    d.host.clear();
                    d.message = *r.engine.missing ? r.engine.missing : d.label + " is not complete in that folder. Install it again.";
                    d.reason = "Its file " + std::string(absent) + " is not there.";
                } else if ((way.empty() || way == "none") && *r.engine.missing) {
                    // Victory Bogdy DELUXE before its first start: one launcher, the game's program comes later.
                    d.host.clear();
                    d.message = r.engine.missing;
                    d.reason = "Its program has none of the settings SixM's module can be loaded with.";
                } else if (way.empty() || way == "none") {
                    d.host.clear();
                    d.message = "SixM can't work with this " + d.label + " build, because it has no way to load mods; install Vodka Continued 1.1.1 instead.";
                    d.reason = "Its program has none of the settings SixM's module can be loaded with.";
                    d.instead_label = kVodkaLatest;
                    d.instead_url = kVodkaLatestUrl;
                }
                return d;
            }
            d.version = version_of(r, root, read_build_ids, d.version_source);
            return d;
        }
    }
    // A port SixM has never seen whose program takes SixM's module like the known ones.
    for (const fs::path root : {dir, dir / L"Larp"})
        if (fs::is_directory(root, ec))
            if (auto unknown = identify_unknown(root); unknown.found) return unknown;
    return d;
}

} // namespace sixm::launcher::hosts
