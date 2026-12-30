// SixM launcher graphics: resolutions for VODKA 0.7.5 (16:10, ultrawide), Match monitor, and no LARP_RESOLUTION the
// player did not pick on a 16:9 monitor. Writes only under %TEMP%. build: sixm_graphics_test
#include "../graphics.hpp"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace sixm_launcher;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                 \
        }                                                               \
    } while (0)

static gfx::Hardware monitor(int w, int h) {
    gfx::Hardware hw;
    gfx::Hardware::Display other;
    other.width = 1280;
    other.height = 1024;
    hw.displays.push_back(other);
    gfx::Hardware::Display d;
    d.width = w;
    d.height = h;
    d.primary = true;
    hw.displays.push_back(d);
    return hw;
}

static std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

static std::string env_of(const gfx::Adapter& a, const gfx::Values& install, const gfx::Hardware& hw) {
    return gfx::launch_env_text(a, {}, {}, install, hw);
}

int main() {
    std::string why;
    const gfx::Adapter* vodka = gfx::adapter_for("vodka", "0.7.5", why);
    CHECK(vodka != nullptr);
    if (!vodka) return 1;
    const gfx::Support& res = vodka->keys.at("resolution");

    // The schema offers 16:10, ultrawide and Match monitor; VODKA takes each size its 0.7.5 settings list.
    for (const char* v : {"match_monitor", "1920x1200", "2560x1600", "3440x1440", "3840x2400", "1680x1050", "1280x800"}) {
        CHECK(gfx::valid_value("resolution", v));
        CHECK(res.map.count(v) == 1);
    }
    CHECK(res.map.count("5120x1440") == 0); // not a VODKA 0.7.5 choice
    // VODKA 0.7.4 and 0.7.6 list the same sizes as 0.7.5 (settings.rs); before 0.7.4 its five 16:9 sizes.
    for (const char* v : {"0.7.4", "0.7.6", "0.8.0", "0.8.1"}) {
        const gfx::Adapter* same = gfx::adapter_for("vodka", v, why);
        CHECK(same && same->keys.at("resolution").map.count("3440x1440") == 1 && same->keys.at("resolution").map.count("1920x1200") == 1);
    }
    const gfx::Adapter* old = gfx::adapter_for("vodka", "0.7.3", why);
    CHECK(old && old->keys.at("resolution").map.count("1920x1200") == 0 && old->keys.at("resolution").map.count("1920x1080") == 1);
    const gfx::Adapter* later = gfx::adapter_for("vodka", "0.7.12", why);
    CHECK(later && later->keys.at("resolution").map.count("3440x1440") == 1);
    // Larp keeps its own seven sizes (and Match monitor); no 16:10 it does not list.
    const gfx::Adapter* larp = gfx::adapter_for("larp", "1.3.1", why);
    CHECK(larp && larp->keys.at("resolution").map.count("1920x1200") == 0);
    CHECK(larp && larp->keys.at("resolution").map.count("match_monitor") == 1);
    CHECK(larp && !larp->keys.at("resolution").match_default);

    // monitor_size: the primary display, else the first.
    CHECK(gfx::monitor_size(monitor(3440, 1440)) == "3440x1440");
    CHECK(gfx::monitor_size(gfx::Hardware{}).empty());

    // Unset resolution: a 16:9 monitor gets no LARP_RESOLUTION; 16:10 and ultrawide get their own size.
    CHECK(env_of(*vodka, {}, monitor(1920, 1080)).find("LARP_RESOLUTION") == std::string::npos);
    CHECK(env_of(*vodka, {}, monitor(2560, 1440)).find("LARP_RESOLUTION") == std::string::npos);
    CHECK(env_of(*vodka, {}, monitor(3440, 1440)).find("\"LARP_RESOLUTION\":\"3440x1440\"") != std::string::npos);
    CHECK(env_of(*vodka, {}, monitor(1920, 1200)).find("\"LARP_RESOLUTION\":\"1920x1200\"") != std::string::npos);
    // A size VODKA does not offer (5120x1440, 2560x1080) and an unknown monitor: nothing is forced.
    CHECK(env_of(*vodka, {}, monitor(5120, 1440)).find("LARP_RESOLUTION") == std::string::npos);
    CHECK(env_of(*vodka, {}, monitor(2560, 1080)).find("LARP_RESOLUTION") == std::string::npos);
    CHECK(env_of(*vodka, {}, gfx::Hardware{}).find("LARP_RESOLUTION") == std::string::npos);

    // A picked size wins over the monitor; Match monitor picks the monitor's size even when it is 16:9.
    CHECK(env_of(*vodka, {{"resolution", "1920x1080"}}, monitor(3440, 1440)).find("\"LARP_RESOLUTION\":\"1920x1080\"") !=
          std::string::npos);
    CHECK(env_of(*vodka, {{"resolution", "match_monitor"}}, monitor(2560, 1440)).find("\"LARP_RESOLUTION\":\"2560x1440\"") !=
          std::string::npos);
    std::string choice_why;
    CHECK(gfx::host_choice(res, "resolution", "match_monitor", monitor(5120, 1440), choice_why).empty() && !choice_why.empty());
    CHECK(env_of(*vodka, {{"resolution", "match_monitor"}}, monitor(5120, 1440)).find("LARP_RESOLUTION") == std::string::npos);

    // effective_json tells the player what Match monitor and the default do.
    const auto eff = gfx::effective_json({}, {}, {{"resolution", "match_monitor"}}, vodka, "", monitor(3440, 1440));
    bool seen = false;
    for (const auto& e : eff.as_array())
        if (e.get_string("key") == "resolution") {
            seen = true;
            CHECK(e.get_string("state") == "applies");
            CHECK(e.get_string("reason").find("3440x1440") != std::string::npos);
        }
    CHECK(seen);

    // apply and refresh_launch_env write launch-env.json in a temporary SixM profile.
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const fs::path root = fs::path(tmp) / (L"sixm-graphics-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / L"Larp/data/7952987A", ec);
    gfx::Target t;
    t.settings_ini = root / L"Larp/data/7952987A/settings.ini";
    t.launch_env = root / L"launch-env.json";
    t.record = root / L"profile/vodka-applied.json";
    t.backups = root / L"profile/backups";
    gfx::Value report;
    std::string error;
    CHECK(gfx::apply(*vodka, {}, {}, {}, monitor(3440, 1440), t, 1, report, error));
    CHECK(read(t.launch_env).find("\"LARP_RESOLUTION\":\"3440x1440\"") != std::string::npos);
    // The monitor changes to 16:9: Join's refresh drops the variable, and then has nothing left to do.
    bool changed = false;
    CHECK(gfx::refresh_launch_env(*vodka, {}, {}, {}, monitor(2560, 1440), t, changed, error) && changed);
    CHECK(read(t.launch_env).find("LARP_RESOLUTION") == std::string::npos);
    CHECK(gfx::refresh_launch_env(*vodka, {}, {}, {}, monitor(2560, 1440), t, changed, error) && !changed);
    // After a Restore (no launch-env.json) on a 16:9 monitor, no file is made.
    fs::remove(t.launch_env, ec);
    CHECK(gfx::refresh_launch_env(*vodka, {}, {}, {}, monitor(1920, 1080), t, changed, error) && !changed);
    CHECK(!fs::exists(t.launch_env));

    // 12-18, a player: Resolution 2560x1440 for VODKA 0.7.6, and the game still started at 1920x1080. before_start runs
    // before every start SixM makes (Join and Play offline). Not pending: launch-env.json follows the preferences and the
    // monitor, settings.ini is left alone. Pending (saved while it could not be written): everything is applied.
    const gfx::Adapter* vodka076 = gfx::adapter_for("vodka", "0.7.6", why);
    CHECK(vodka076 != nullptr);
    if (vodka076) {
        const gfx::Values chosen = {{"resolution", "2560x1440"}, {"motion_blur", "off"}};
        report = gfx::Value();
        CHECK(gfx::before_start(*vodka076, false, {}, {}, chosen, monitor(2560, 1440), t, 2, report, changed, error) && changed);
        CHECK(read(t.launch_env).find("\"LARP_RESOLUTION\":\"2560x1440\"") != std::string::npos);
        CHECK(read(t.settings_ini).find("motion_blur") == std::string::npos);
        CHECK(report.is_null());
        fs::remove(t.launch_env, ec);
        CHECK(gfx::before_start(*vodka076, true, {}, {}, chosen, monitor(1920, 1080), t, 3, report, changed, error) && changed);
        CHECK(read(t.launch_env).find("\"LARP_RESOLUTION\":\"2560x1440\"") != std::string::npos);
        CHECK(read(t.settings_ini).find("motion_blur = off") != std::string::npos);
        CHECK(report.is_object() && report.find("written") && report.find("written")->as_array().size() == 2);
        // Back to Host defaults on a 16:9 monitor: the next start takes the variable away again.
        CHECK(gfx::before_start(*vodka076, true, {}, {}, {}, monitor(1920, 1080), t, 4, report, changed, error) && changed);
        CHECK(read(t.launch_env).find("LARP_RESOLUTION") == std::string::npos);
    }
    fs::remove_all(root, ec);

    // 12-27, a player: Vodka Continued stayed at 1920x1080 whatever the Graphics page said. Every version SixM knows.
    for (const char* v : {"0.8.0", "0.8.1", "0.9.0", "0.9.1", "0.9.2", "continued-1.0.2", "continued-1.1.0", "continued-1.1.1",
                          "continued-1.1.2", "continued-1.1.2-beta.2"}) {
        const auto* adapter = gfx::adapter_for("vodka", v, why);
        CHECK(adapter != nullptr);
        if (!adapter) continue;
        const gfx::Values overrides = {{"resolution", "2560x1440"}, {"vsync", "on"}, {"ultrawide", "on"},
                                       {"hdr", "off"}, {"motion_blur", "off"}};
        CHECK(gfx::before_start(*adapter, false, {}, {}, overrides, monitor(1920, 1080), t, 5, report, changed, error));
        const auto env = read(t.launch_env);
        CHECK(env.find("\"LARP_RESOLUTION\":\"2560x1440\"") != std::string::npos);
        CHECK(env.find("\"LARP_ULTRAWIDE\":\"1\"") != std::string::npos);
        CHECK(env.find("\"LARP_VSYNC\":\"1\"") != std::string::npos);
        CHECK(gfx::before_start(*adapter, true, {}, {}, overrides, monitor(1920, 1080), t, 6, report, changed, error));
        CHECK(read(t.settings_ini).find("hdr = off") != std::string::npos);
        CHECK(read(t.settings_ini).find("motion_blur = off") != std::string::npos);
        CHECK(gfx::before_start(*adapter, true, {}, {}, {}, monitor(3440, 1440), t, 7, report, changed, error));
        CHECK(read(t.launch_env).find("\"LARP_RESOLUTION\":\"3440x1440\"") != std::string::npos);
        CHECK(read(t.launch_env).find("LARP_ULTRAWIDE") == std::string::npos);
        CHECK(read(t.launch_env).find("LARP_VSYNC") == std::string::npos);
    }
    CHECK(gfx::adapter_for("vodka", "0.8.2", why) == nullptr);
    // The 24 sizes came with 0.9.0: 2560x1080 is the monitor's size there and nothing before.
    const gfx::Adapter* continued = gfx::adapter_for("vodka", "continued-1.1.1", why);
    CHECK(continued && continued->label == "Vodka Continued 1.1.1");
    CHECK(continued && env_of(*continued, {}, monitor(2560, 1080)).find("\"LARP_RESOLUTION\":\"2560x1080\"") != std::string::npos);
    CHECK(continued && continued->keys.at("frame_rate").map.count("120") == 1 && vodka->keys.at("frame_rate").map.count("120") == 0);
    CHECK(gfx::adapter_for("vodka", "0.8.1", why)->keys.at("resolution").map.count("2560x1080") == 0);
    // A build without a release and VODKA RDNA: what is given at the start works, the rest says where to change it.
    for (const char* v : {"build 8d539d402a1c", "rdna-1.4.0", "rdna-build-c5764df12f19"}) {
        const gfx::Adapter* a = gfx::adapter_for("vodka", v, why);
        CHECK(a != nullptr);
        if (!a) continue;
        CHECK(env_of(*a, {{"resolution", "2560x1440"}, {"ultrawide", "on"}}, monitor(1920, 1080)).find("\"LARP_RESOLUTION\":\"2560x1440\"") != std::string::npos);
        CHECK(a->keys.at("vsync").supported == (v[0] == 'b'));
        CHECK(!a->keys.at("motion_blur").supported && a->keys.at("motion_blur").reason.find("F10") != std::string::npos);
    }
    for (const char* v : {"", "coroq-1.5.1", "continued-2.0.0", "continued-1.1.2-other", "0.9."}) {
        why.clear();
        CHECK(gfx::adapter_for("vodka", v, why) == nullptr && why.find("F10") != std::string::npos);
    }
    fs::remove_all(root, ec);

    if (g_failed) {
        std::printf("sixm_graphics_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("sixm_graphics_test: all passed\n");
    return 0;
}
