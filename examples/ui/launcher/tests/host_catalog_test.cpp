// Port recognition on fixture folders built in a temporary directory: names and small text files only,
// never a real host, game or program. Mirrors SixM tests/host-profiles.ps1 for the launcher's own table.
#include "../host_catalog.hpp"

#include <cstdio>
#include <fstream>
#include <vector>
#include <map>
#include <random>
#include <set>
#include <string>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;
using namespace sixm::launcher::hosts;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
fs::path base;
fs::path fixture(const std::string& name, const std::vector<std::pair<const char*, const char*>>& files) {
    const fs::path dir = base / name;
    for (const auto& [rel, text] : files) {
        const fs::path file = dir / fs::path(rel);
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
    fs::create_directories(dir);
    return dir;
}
std::set<std::string> seen;
// Another port, prepared as host "vodka": its name, version and release name; nothing to say.
void engine(const fs::path& dir, const std::string& id, const std::string& label, const std::string& version, const std::string& prefix);
Detected expect(const fs::path& dir, const std::string& id, const std::string& why) {
    const Detected d = identify(dir);
    if (d.found) seen.insert(d.id);
    check(d.found && d.id == id, why + " (" + (d.found ? d.id + " " + d.version : std::string("nothing")) + ")");
    return d;
}
void engine(const fs::path& dir, const std::string& id, const std::string& label, const std::string& version, const std::string& prefix) {
    const Detected d = expect(dir, id, label);
    check(d.host == "vodka" && other_port(d.id) && d.label == label && d.version == version && d.version_prefix == prefix && d.message.empty() &&
              fs::is_regular_file(d.program) && shown_port_version(prefix + version) == version,
          label + ": prepared as host vodka, " + d.version_prefix + d.version + " " + d.message);
}
} // namespace

int main() {
    std::error_code ec;
    base = fs::temp_directory_path(ec) / ("sixm-host-catalog-" + std::to_string(std::random_device{}()));
    fs::create_directories(base, ec);

    auto d = expect(fixture("vodka", {{"vodka.exe", "MZ VODKA-BUILD-ID:901ec6ca149c-20261211005000; end"}, {"D3D12/D3D12Core.dll", "x"}}), "vodka", "VODKA");
    check(d.host == "vodka" && d.version == "build 901ec6ca149c", "VODKA hands over to its host profile; build ID read without running it");
    d = expect(fixture("vodka-rdna", {{"vodka.exe", "MZ VODKA-BUILD-ID:abcdefabcdef-20261213000000;"}, {"play.ps1", "param()"}}), "vodka-rdna", "VODKA RDNA before VODKA");
    check(d.host == "vodka" && d.reason.empty() && d.message.empty() && d.version == "build abcdefabcdef", "VODKA RDNA goes to the VODKA host profile (0.2.41: an unreviewed build is allowed with a warning)");
    check(identify(base / "vodka-rdna", false).version.empty(), "build IDs are skipped when asked (frequent state refreshes)");
    // One folder rule with SixM's Prepare-FreeroamHost.ps1 / Freeroam-Join.ps1 / SixMHosts.psm1 (tests/host-preparation.ps1
    // runs the same README cases): play.ps1, or a README.md line that is exactly "# vodka-rdna", beside vodka.exe.
    check(vodka_rdna_folder(base / "vodka-rdna") && !vodka_rdna_folder(base / "vodka"), "vodka_rdna_folder: play.ps1 beside vodka.exe, not VODKA");
    const std::pair<const char*, bool> readmes[] = {
        {"# vodka-rdna", true}, {"\xEF\xBB\xBF# vodka-rdna\r\nmore", true}, {"intro\r\n#   VODKA-RDNA \t\r\nmore", true},
        {"# vodka-rdna for AMD", false}, {"#\nvodka-rdna", false}, {"vodka-rdna", false}, {" # vodka-rdna", false}};
    int n = 0;
    for (const auto& [text, rdna] : readmes) {
        const std::string name = "readme-" + std::to_string(n++);
        const fs::path dir = fixture(name, {{"vodka.exe", "MZ VODKA-BUILD-ID:c5764df12f19-20261215213443;"}, {"README.md", text}});
        d = identify(dir);
        check(vodka_rdna_folder(dir) == rdna && (d.id == (rdna ? "vodka-rdna" : "vodka")),
              std::string("README ") + name + ": " + (rdna ? "VODKA RDNA" : "VODKA") + " (" + d.id + ")");
    }
    check(!vodka_rdna_folder(fixture("readme-noexe", {{"play.ps1", "x"}, {"README.md", "# vodka-rdna"}})), "no vodka.exe: not VODKA RDNA");
    // Other ports: how SixM's module gets in is read from the program's setting names (the same cases as SixM's tests/host-profiles.ps1).
    const char *early = "MZ LARP_GAME_DIRLARP_DATA_DIRLARP_MFG_UNLOCKER_DLL", *mods = "MZ LARP_DATA_DIR vicehook.dll LARP_MODS_DIR";
    engine(fixture("whiskey", {{"whiskey.exe", mods}, {"CHANGELOG.md", "## 0.7.0"}}), "whiskey", "Whiskey", "0.7.0", "whiskey-");
    engine(fixture("dukkan", {{"DukkanGamesEngine.exe", mods}}), "dukkan", "DukkanGames Port", "", "dukkan-");
    d = expect(fixture("larpcity", {{"Larp/bin/larp.exe", "x"}, {"Larp/series-s.cmd", "x"}, {"Larp/BUILD.txt", "LarpCity v1.3.0 - Windows AMD (FULL)"}}), "larp", "LarpCity from the folder that holds Larp\\");
    check(d.host == "larp" && d.root.filename() == L"Larp", "LarpCity goes to the Larp host profile (it checks the published hashes)");
    engine(fixture("smooth-a", {{"bin/larp.exe", early}, {"bin/ultrawide/VI-Ultrawide.dll", "x"}}), "smoothlarp", "Smoothlarp", "", "smooth-");
    expect(fixture("smooth-b", {{"bin/larp.exe", early}, {"logs/play.log", "larp build v1.2.4-ZYANTH"}}), "smoothlarp", "Smoothlarp by its build name");
    // Vodka Continued (its program renamed) and Larp More Better (no launcher.cmd from 0.7 on), 2026-12-26.
    d = expect(fixture("continued", {{"vodka-continued.exe", "MZ VODKA-BUILD-ID:aeb1a96139ed-20261226010843;"}, {"vodka-continued-launcher.exe", "MZ"}}), "vodka-continued", "Vodka Continued");
    check(d.host == "vodka" && d.version == "build aeb1a96139ed" && d.message.empty(), "Vodka Continued goes to the VODKA host profile");
    check(vodka_program(base / "continued").filename() == L"vodka-continued.exe" && vodka_program(base / "vodka").filename() == L"vodka.exe", "vodka_program names the program that is there");
    d = expect(fixture("continued-both", {{"vodka-continued.exe", "MZ VODKA-BUILD-ID:aeb1a96139ed-20261226010843;"}, {"vodka.exe", "MZ VODKA-BUILD-ID:da4549a76632-20261219000000;"}}), "vodka-continued", "both programs in one folder: the newer one");
    check(d.version == "build aeb1a96139ed", "and its build ID");
    d = expect(fixture("lmb6", {{"bin/larp.exe", "x"}, {"launcher.cmd", "x"}, {"larp-launcher.exe", "MZ"}, {"bin/version.json", "\xEF\xBB\xBF{\"version\": \"v0.6.0\"}"}}), "larp-more-better", "Larp More Better 0.6, not larp-amd");
    check(d.host == "larp-amd" && d.version == "0.6.0", "Larp More Better is prepared through the larp-amd profile, its version from bin\\version.json");
    d = expect(fixture("lmb8", {{"bin/larp.exe", "x"}, {"larp-launcher.exe", "MZ"}, {"bin/version.json", "{\n  \"channel\": \"stable\",\n  \"version\" : \"0.8.1\"\n}"}}), "larp-more-better", "Larp More Better 0.8, not LarpCity");
    check(d.host == "larp-amd" && d.version == "0.8.1" && d.message.empty(), "and its version");
    check(identify(fixture("lmb-odd", {{"bin/larp.exe", "x"}, {"larp-launcher.exe", "MZ"}, {"bin/version.json", "{\"version\": \"<b>1\"}"}})).version.empty(), "a version that is not one is not shown");
    d = expect(fixture("lmb9", {{"larp-launcher.exe", "MZ"}, {"release-manifest.json", "{\"version\": \"0.9.0\"}"}}), "larp-more-better-native", "Larp More Better 0.9 before Native Setup");
    check(d.host.empty() && d.message.find("Native Setup") != std::string::npos && d.instead_url.empty(), "0.9: says what to do first");
    engine(fixture("lmb9-made", {{"larp-launcher.exe", "MZ"}, {"larp.exe", "MZ"}, {"larp_runtime.dll", "LARP_DATA_DIR LARP_PLUGIN_HOST"}, {"release-manifest.json", "{\"schema_version\": 1, \"version\": \"0.9.1\"}"}}),
           "larp-more-better-native", "Larp More Better", "0.9.1", "lmb-");
    d = expect(fixture("larp-amd", {{"bin/larp.exe", "x"}, {"launcher.cmd", "x"}, {"bin/launch2.ps1", "x"}, {"series-s.cmd", "x"}}), "larp-amd", "larp-amd (iceboerg00), as its 4.7.3 ZIP unpacks (no launcher.ini yet)");
    check(d.host == "larp-amd" && d.message.empty(), "larp-amd 4.7.x goes to its own host profile (prepared and joined)");
    for (const char* v : {"ad61e45734ef", "0585b4086b34", "eeb86aeed707", "8ae22b02f19c",
                          "fba7fab2a79d", "926b76cb0a93", "0f331e0875b1", "6a4f304a73eb", "7fc1ea06e380", "da4549a76632"}) {
        const std::string exe = std::string("MZ VODKA-BUILD-ID:") + v + "-20261214090000; VODKA-CPU:x86-64-v3;";
        d = expect(fixture(std::string("vodka-07-") + v, {{"vodka.exe", exe.c_str()}}), "vodka", std::string("VODKA 0.7.x build ") + v);
        check(d.host == "vodka" && d.version == std::string("build ") + v && d.message.empty(), "VODKA 0.7.x goes to its host profile (no refusal)");
    }
    engine(fixture("rdna1", {{"bin/larp.exe", early}, {"version.toml", "[fork]\nname = \"larp-amd-rdna1\"\nversion = \"0.3.0-testfix.1\"\n"}}), "larp-amd-rdna1", "larp-amd RDNA1", "0.3.0-testfix.1", "rdna1-");

    engine(fixture("tequila", {{"launch.exe", "MZ"}, {"runner/bin/larp.exe", early}, {"runner/BUILD.txt", "\r\nTEQUILA v2.12.1\r\nmore"}}), "tequila", "TEQUILA", "2.12.1", "tequila-");

    engine(fixture("clancy", {{"bin/clancy.exe", "CLANCY_DATA_DIR CLANCY_MFG_UNLOCKER_DLL"}, {"VERSION", "1.8.6\n"}}), "clancy", "Clancy", "1.8.6", "clancy-");
    engine(fixture("thanos", {{"bin/Thanos Larp.exe", "THANOS_CACHE_DIR THANOS_MFG_UNLOCKER_DLL"}, {"version.txt", "v5.6.0"}}), "thanos-larp", "Thanos Larp", "5.6.0", "thanos-");
    engine(fixture("revive", {{"revive-runtime.exe", "CACHE_DIRVICTORYX_DATA_DIR VICTORYX_DATA_DIR VICTORYX_MFG_UNLOCKER_DLL"}, {"MANIFEST.txt", "Project ReVIve package x\nversion 2026.12.14-112\n"}}), "revive", "Project ReVIve", "2026.12.14-112", "revive-");

    expect(fixture("minixs", {{"MiniXS.exe", "MZ"}}), "minixs", "MiniXS");
    engine(fixture("bandaid", {{"bin/bandaid.exe", early}}), "bandaid", "bandaid", "", "bandaid-");
    engine(fixture("coroq", {{"Coroq.exe", "MZ"}, {"native/coroq-engine.exe", "COROQ_DATA_DIR COROQ_LOAD_DLLS"}, {"RELEASE_NOTES.md", "# Coroq 1.5.1\n\nStable"}}), "coroq", "Coroq", "1.5.1", "coroq-");
    engine(fixture("bogdy", {{"native/bogdy-engine.exe", "BOGDY_DATA_DIR BOGDY_LOAD_DLLS"}, {"RELEASE_NOTES.md", "# Victory Bogdy 1.0.2"}}), "victory-bogdy", "Victory Bogdy", "1.0.2", "bogdy-");
    engine(fixture("bogdy3", {{"victory-amd.exe", "BOGDY_DATA_DIR BOGDY_LOAD_DLLS"}}), "victory-bogdy", "Victory Bogdy", "", "bogdy-");
    const std::string amd = "VICTORY_DATA_DIR VICTORY_LOAD_DLLS XGameRuntime.dll D3D12CreateDevice" + std::string(1u << 20, ' ');
    d = identify(fixture("victory-amd", {{"victory-amd.exe", amd.c_str()}}));
    check(d.id == kOtherPort && d.label == "victory-amd", "another VIctory build with that program name is not called Victory Bogdy");
    engine(fixture("kelvaroq", {{"native/kelvaroq-engine.exe", "KELVAROQ_DATA_DIR KELVAROQ_LOAD_DLLS"}, {"RELEASE_NOTES.md", "# Kelvaroq 0.3.1-test.46"}}), "kelvaroq", "Kelvaroq", "0.3.1-test.46", "kelvaroq-");
    engine(fixture("indica", {{"native/indica-engine.exe", "INDICA_DATA_DIR INDICA_LOAD_DLLS"}}), "indica", "Indica", "", "indica-");
    engine(fixture("pegasus", {{"bin/pegasus.exe", "PEGASUS_DATA_DIR PEGASUS_MFG_UNLOCKER_DLL"}, {"README.md", "<h1 align=\"center\">PegasusVI v3.4.2</h1>"}}), "pegasus", "PegasusVI", "3.4.2", "pegasus-");
    engine(fixture("vespera", {{"bin/vespera.exe", early}, {"VERSION", "1.3.2"}}), "vespera", "Vespera", "1.3.2", "vespera-");
    engine(fixture("tequila7", {{"tequila.exe", mods}, {"CHANGELOG.md", "# Changelog\n\n## v0.7.1 (2026-12-26)"}}), "tequila-classic", "TEQUILA", "0.7.1", "tequila-");
    engine(fixture("navi", {{"bin/larp.exe", early}, {"bin/launch.ps1", "x"}, {"Larp-Navi.exe", "MZ"}, {"BUILD.txt", "Larp-Navi v17.4 (LarpCity v1.3.1-amd-rc.4)"}}), "larp-navi", "Larp-Navi", "17.4", "navi-");
    engine(fixture("ception", {{"bin/larp.exe", early}, {"BUILD.txt", "LarpCeption v1.2.0-rea-super2 (Round 1)"}}), "larpception", "LarpCeption", "1.2.0-rea-super2", "ception-");
    engine(fixture("gellhorn", {{"port-gellhorn.exe", early}}), "port-gellhorn", "Port Gellhorn", "", "gellhorn-");
    d = expect(fixture("darner-new", {{"darner.exe", "MZ"}}), "darner", "Darner before its first start");
    check(d.host.empty() && d.message.rfind("Start Darner once", 0) == 0 && d.instead_url.empty(), "Darner: says what to do first");
    engine(fixture("darner", {{"darner.exe", "MZ"}, {"native/darner.exe", "MZ"}, {"native/darner_native.dll", "DARNER_DATA_DIR DARNER_MODS_DIR ViceHook.dll"}}), "darner", "Darner", "", "darner-");
    engine(fixture("nerr", {{"runtime/bin/larp.exe", "MZ"}, {"runtime/bin/hustler_game.dll", mods}, {"RELEASE.json", "{\"release\": \"Nerr 7.1\", \"version\": \"7.1\"}"}}), "nerr", "Nerr", "7.1", "nerr-");
    d = expect(fixture("qfv", {{"victory.exe", "VICTORY_DATA_DIR VICTORY_GAME_DIR"}}), "victory", "VIctory (QFV)");
    check(d.host.empty() && d.message.find("no way to load mods; install Vodka Continued 1.1.1") != std::string::npos && release_page(d.instead_label) == d.instead_url,
          "VIctory without a way in: one sentence and what to install");
    expect(fixture("pengvin", {{"PengVIn.exe", "MZ"}}), "pengvin", "PengVIn");
    // 2026-12-29: ports with a folder of their own (the same cases as SixM's tests/host-profiles.ps1).
    engine(fixture("sauce", {{"bin/larp.exe", early}, {"bin/launch.ps1", "x"}, {"BUILD.txt", "Sauce v2.0 - full package of larp\nlike LarpCeption"}}), "sauce", "Sauce", "2.0", "sauce-");
    engine(fixture("kitty", {{"bin/larp.exe", "LARP_DATA_DIR LARP_LOAD_DLLS"}, {"bin/launch.ps1", "x"}, {"BUILD.txt", "KittyGasm GTA6 v0.0.8-hotfix1 (f074761f1)"}}), "kittygasm", "KittyGasm", "0.0.8-hotfix1", "kittygasm-");
    engine(fixture("battlemage", {{"bin/larp.exe", early}, {"larp-launcher.exe", "MZ"}, {"routes/virage-reference.json", "{}"}}), "battlemage", "Battlemage Unified", "", "battlemage-");
    engine(fixture("ryuki", {{"RYUKI.exe", "MZ"}, {"Larp/bin/larp.exe", early}, {"RELEASE-NOTES.txt", "RYUKI V3.2.2 - RELEASE NOTES"}}), "ryuki", "RYUKI", "3.2.2", "ryuki-");
    engine(fixture("beer", {{"beer-launcher.exe", "MZ"}, {"bin/beer.exe", "BEER_DATA_DIR BEER_PLUGIN_HOST"}, {"CHANGELOG.md", "## 0.15.6"}}), "beer", "Beer", "0.15.6", "beer-");
    engine(fixture("hyperport", {{"Hyperport.exe", mods}, {"README.md", "alt=\"Hyperport Reborn v0.6.1 - x\""}}), "hyperport", "Hyperport", "0.6.1", "hyperport-");
    engine(fixture("mandy", {{"leonida.exe", "LEONIDA_DATA_DIR LEONIDA_MFG_UNLOCKER_DLL"}}), "mandy", "Mandy", "", "mandy-");
    engine(fixture("suspect", {{"suspect-classic.exe", "SUSPECT_DATA_DIR vicehook.dll SUSPECT_MODS_DIR"}, {"build-info.json", "{ \"project\": \"victory-suspect\", \"version\": \"3.1.0\" }"}}), "suspect", "Suspect Classic", "3.1.0", "suspect-");
    d = expect(fixture("deluxe-installer", {{"victory-amd.exe", "MZ BOGDY_DATA_DIR"}}), "victory-bogdy", "Victory Bogdy DELUXE, only its launcher yet");
    check(d.host.empty() && d.message.rfind("Start Victory Bogdy DELUXE once", 0) == 0 && d.instead_url.empty(), "DELUXE: says what to do first, not that it cannot work");
    // Converted games: complete only with the program, its library and its graphics programs, which their own launcher makes.
    const std::string front = std::string(mods) + std::string(1u << 20, ' ');
    using Files = std::vector<std::pair<const char*, const char*>>;
    struct Converted { const char *name, *id, *label, *version, *prefix; Files own; const char *program, *library, *pack, *reads; };
    const char* bogdy_mods = "BOGDY_DATA_DIR vicehook.dll BOGDY_MODS_DIR";
    const Converted converted[] = {
        {"deluxe", "victory-bogdy", "Victory Bogdy", "3.2", "bogdy-deluxe-", {{"victory-amd.exe", "MZ BOGDY_DATA_DIR"}, {"LEEME.md", "# VIctory Bogdy 3.2 DELUXE (solo AMD)"}}, "native/victory-amd.exe", "native/bogdy_native.dll", "native/render.pack", bogdy_mods},
        {"golden", "golden-hour", "Golden Hour", "0.7.1.3", "goldenhour-", {{"GoldenHour.exe", front.c_str()}, {"golden-hour-build.json", "{\"name\": \"Golden Hour\", \"date\": \"v0.7.1.3\"}"}}, "bin/larp.exe", "bin/hustler_game.dll", "bin/render.pack", mods},
        {"sandwich", "larpsandwich", "LarpSandwich Native", "", "sandwich-", {{"LarpSandwich.exe", "MZ"}}, "bin/larp.exe", "bin/hustler_game.dll", "bin/render.pack", mods},
        {"fidelity", "fidelity", "Fidelity on Hustler", "10", "fidelity-", {{"Fidelity-Enhance.exe", "MZ"}, {"version.json", "{\"name\": \"Fidelity Hustler v10\"}"}}, "bin/hustler.exe", "bin/hustler_game.dll", "bin/render.pack", mods},
        {"hustler-amd", "hustler-amd", "Hustler AMD", "", "hustleramd-", {{"HustlerAMD.exe", front.c_str()}, {"amd/hustler_builder.exe", "MZ"}}, "bin/hustler.exe", "bin/hustler_game.dll", nullptr, mods},
        {"cointosser", "arc-cointosser", "Arc-Cointosser", "0.1.11", "arc-", {{"Arc VI.exe", "MZ"}, {"arc-cointosser/version.txt", "Arc-Cointosser v0.1.11 Early Playtest Beta"}}, "arc-cointosser/bin/larp.exe", "arc-cointosser/bin/hustler_game.dll", "arc-cointosser/bin/render.pack", mods},
        {"hustler", "hustler", "Hustler", "", "hustler-", {{"PLAY.cmd", "x"}}, "bin/larp.exe", "bin/hustler_game.dll", "bin/render.pack", mods}};
    for (const auto& c : converted) {
        Files files = c.own;
        const std::string id = c.id, name = c.name;
        if (id != "victory-bogdy" && id != "hustler-amd") files.push_back({c.library, c.reads});
        const auto refused = [&](const std::string& folder, const std::string& what) {
            d = expect(fixture(folder, files), c.id, what);
            check(d.host.empty() && d.message.ends_with("then press Prepare again.") && d.message.size() <= 200 && d.instead_url.empty(), what + ": says how to make its PC program");
        };
        refused(name + "-new", std::string(c.label) + " before its first start");
        files.push_back({c.program, "MZ"});
        if (files.size() == c.own.size() + 1) files.push_back({c.library, c.reads});
        if (c.pack) {
            refused(name + "-half", std::string(c.label) + " without its graphics programs");
            files.push_back({c.pack, "HUSTLER2"});
        }
        engine(fixture(name, files), c.id, c.label, c.version, c.prefix);
    }
    for (const char* v : {"wingvin", "kittensx", "enginehook"}) {
        const std::string exe = std::string(v) + ".exe";
        d = expect(fixture(v, {{exe.c_str(), "KITTENSX_DATA_DIR KITTENSX_LOAD_DLLS"}}), v, v);
        check(d.host.empty() && !d.message.empty(), std::string(v) + ": refused with the reason");
    }
    expect(fixture("pinga", {{"PINGA.exe", "MZ"}, {"PINGA/engine/amd/larp.exe", early}}), "pinga", "PINGA");
    const std::string launcher_only = "NEWPORT_DATA_DIR NEWPORT_LOAD_DLLS D3D12CreateDevice" + std::string(1u << 20, ' ');
    check(!identify(fixture("frontend", {{"NewPlay.exe", launcher_only.c_str()}})).found, "a launcher with another name is not taken for the game");
    const std::string big = "NEWPORT_DATA_DIR NEWPORT_LOAD_DLLS XGameRuntime.dll D3D12CreateDevice" + std::string(1u << 20, ' '), plain = std::string(1u << 20, ' ') + "tool";
    d = identify(fixture("newport", {{"native/Newport.exe", big.c_str()}, {"newport-launcher.exe", big.c_str()}}));
    check(d.found && d.id == kOtherPort && d.host == "vodka" && d.label == "Newport" && d.version_prefix == "port-newport-", "a port SixM has never seen, with a way in like the known ones");
    check(shown_port_version("port-newport-build-0123abcd") == "build-0123abcd" && !other_port("vodka") && !other_port("larp"), "its shown version");
    check(!identify(fixture("tool", {{"tool.exe", plain.c_str()}})).found, "any other program is not a port");
    expect(fixture("whiplash", {{"whiplash.ini", "frame_rate = 60"}, {"bin/whiplash-nvidia.exe", "x"}}), "whiplash", "Whiplash");
    expect(fixture("xmem", {{"LarpXmem-x86_64.AppImage", "ELF"}}), "linux-only", "a Linux-only package");
    check(!identify(fixture("empty", {})).found, "an empty folder: nothing");
    check(!identify(base / "missing").found, "a missing folder: nothing");
    check(identify(fixture("noise", {{"version.txt", "x"}, {"BUILD.txt", "zyanth"}})).found == false, "marker files alone are not a port");
    for (const auto& p : ports()) {
        check(seen.count(p.id) == 1, std::string("fixture covers ") + p.id);
        check(*p.host ? port(p.id) == &p : *p.reason != 0, std::string(p.id) + ": a host profile or a reason");
        if (*p.host && std::string(p.host) != "whiplash") continue; // prepared and joined by its host profile
        // One plain sentence for the player, naming what to install, and an official release page the launcher may open.
        const std::string m = p.message;
        check(!m.empty() && m.size() <= 200 && m.back() == '.' && m.find("install ") != std::string::npos && m.find(". ") == std::string::npos &&
                  m.find(p.instead_label) != std::string::npos && release_page(p.instead_label) == std::string(p.instead_url),
              std::string(p.id) + ": one sentence naming " + p.instead_label + ", with its release page");
    }
    // The pages are the distribution's (service.json "port_pages"): https, or none.
    for (const char* label : {"VODKA RDNA", "LarpCity 1.3.1", "Vodka Continued 1.1.1"})
        check(!*release_page(label) || std::string(release_page(label)).rfind("https://", 0) == 0, std::string(label) + ": an https release page or none");
    check(!*release_page("https://example.com") && !*release_page("larp-amd"),
          "the launcher opens only the release pages in its catalogue");
    fs::remove_all(base, ec);
    std::printf(failures ? "HOST CATALOG FAILED (%d)\n" : "HOST CATALOG PASSED\n", failures);
    return failures ? 1 : 0;
}
