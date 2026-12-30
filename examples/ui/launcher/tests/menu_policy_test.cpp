// The F8 mod menu policy in gameplay.toml (menu_policy.hpp): reading, in-place edits that keep every other
// line, defaults that leave or remove the section, roles mode, per-feature roles, the page's JSON, and the
// pending file of a world that has not started yet. Text and a temporary folder only; no server or game.
#include "../menu_policy.hpp"

#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using msix::ui::json::Value;
using namespace sixm_launcher;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
std::size_t index_of(const char* name) {
    for (std::size_t i = 0; i < kMenuFeatures.size(); ++i)
        if (std::string(name) == kMenuFeatures[i]) return i;
    return 0;
}
MenuFeature& feature(MenuPolicy& p, const char* name) { return p.features[index_of(name)]; }
std::string write(const std::string& toml, const MenuPolicy& p) {
    std::string error;
    auto out = write_menu_policy(toml, p, error);
    if (!out) std::printf("    write failed: %s\n", error.c_str());
    return out ? *out : "<error>";
}
MenuPolicy read(const std::string& toml) {
    std::string error;
    auto p = read_menu_policy(toml, error);
    if (!p) std::printf("    read failed: %s\n", error.c_str());
    return p ? *p : MenuPolicy{};
}
bool same(const MenuPolicy& a, const MenuPolicy& b) {
    // Through the JSON form: every field.
    return msix::ui::json::serialize(menu_policy_to_json(a)) == msix::ui::json::serialize(menu_policy_to_json(b));
}
std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// A gameplay.toml like the hosting preset renders, with operator comments and a multi-line array.
const std::string kBase =
    "# SixM gameplay settings\n"
    "[gameplay]\n"
    "server_id = \"world-1\"   # set by the launcher\n"
    "realm = \"community\"\n"
    "\n"
    "# Approved resources\n"
    "resources = [\n"
    "  \"vehicles.freeroam\",  # cars\n"
    "  \"sandbox.freeroam\",\n"
    "]\n"
    "notes = \"\"\"\n"
    "[menu]\n"
    "not a table\"\"\"\n"
    "\n"
    "# Chat\n"
    "[chat]\n"
    "enabled = true\n";
} // namespace

int main() {
    std::printf("menu policy\n");

    // ---- defaults -----------------------------------------------------------------------------------------
    check(read(kBase).is_default(), "no [menu] section reads as the defaults (a [menu] inside a string is not a table)");
    check(write(kBase, MenuPolicy{}) == kBase, "defaults leave a file without [menu] byte for byte");
    check(write("", MenuPolicy{}).empty(), "defaults leave an empty file empty");
    check(MenuPolicy{}.is_default(), "a new policy is the default");

    // ---- roles mode, per-feature roles: parse -> edit -> serialize -> parse ----------------------------------
    MenuPolicy p;
    p.mode = MenuMode::roles;
    p.roles = {"admin", "moderator"};
    feature(p, "god_mode") = {FeatureRule::roles, {"admin"}};
    feature(p, "never_wanted").rule = FeatureRule::deny;
    feature(p, "noclip") = {FeatureRule::roles, {"admin", "moderator"}};
    feature(p, "spectate") = {FeatureRule::roles, {"admin", "event_staff"}};
    const std::string withMenu = write(kBase, p);
    check(withMenu == kBase +
              "\n[menu]\n"
              "mode = \"roles\"\n"
              "roles = [\"admin\", \"moderator\"]\n"
              "\n[menu.features]\n"
              "god_mode = [\"admin\"]\n"
              "never_wanted = false\n"
              "noclip = [\"admin\", \"moderator\"]\n"
              "spectate = [\"admin\", \"event_staff\"]\n",
          "roles mode and per-feature rules are appended as [menu] and [menu.features]");
    check(withMenu.compare(0, kBase.size(), kBase) == 0, "everything before the new section is unchanged");
    check(same(read(withMenu), p), "the written file reads back as the same policy");
    check(write(withMenu, p) == withMenu, "writing the same policy again changes nothing");

    // ---- back to defaults: the section goes ------------------------------------------------------------------
    check(write(withMenu, MenuPolicy{}) == kBase, "defaults remove the [menu] tables the launcher wrote");

    // ---- Off mode keeps the feature list; switching mode edits one line ----------------------------------------
    MenuPolicy off = p;
    off.mode = MenuMode::off;
    const std::string offText = write(withMenu, off);
    check(offText == kBase +
              "\n[menu]\n"
              "mode = \"off\"\n"
              "\n[menu.features]\n"
              "god_mode = [\"admin\"]\n"
              "never_wanted = false\n"
              "noclip = [\"admin\", \"moderator\"]\n"
              "spectate = [\"admin\", \"event_staff\"]\n",
          "off mode: mode = \"off\" in place, the roles line goes, feature rules stay");
    check(same(read(offText), [&] { MenuPolicy x = off; x.roles.clear(); return x; }()), "off mode reads back with its feature rules");

    // ---- hand-written section: comments, spacing, explicit defaults and unknown keys are kept --------------------
    const std::string hand =
        "[gameplay]\r\n"
        "realm = \"community\"\r\n"
        "\r\n"
        "# Who can open F8\r\n"
        "[menu]\r\n"
        "mode   = 'roles'          # staff only\r\n"
        "roles = [\r\n"
        "  \"admin\",   # owners too\r\n"
        "]\r\n"
        "title = \"Staff menu\"\r\n"
        "\r\n"
        "[menu.features]\r\n"
        "teleport = \"allow\"\r\n"
        "weapons = \"deny\"\r\n"
        "future_thing = [\"admin\"]\r\n"
        "\r\n"
        "[chat]\r\n"
        "enabled = true\r\n";
    MenuPolicy h = read(hand);
    check(h.mode == MenuMode::roles && h.roles == std::vector<std::string>{"admin"} && feature(h, "weapons").rule == FeatureRule::deny &&
              feature(h, "teleport").rule == FeatureRule::allow,
          "single quotes, multi-line arrays, \"allow\" and \"deny\" are read");
    check(write(hand, h) == hand, "the same policy leaves a hand-written file untouched");
    MenuPolicy h2 = h;
    h2.roles = {"admin", "moderator"};
    feature(h2, "weapons") = {FeatureRule::roles, {"admin"}};
    const std::string hand2 = write(hand, h2);
    check(hand2 ==
              "[gameplay]\r\n"
              "realm = \"community\"\r\n"
              "\r\n"
              "# Who can open F8\r\n"
              "[menu]\r\n"
              "mode   = 'roles'          # staff only\r\n"
              "roles = [\"admin\", \"moderator\"]\r\n"
              "title = \"Staff menu\"\r\n"
              "\r\n"
              "[menu.features]\r\n"
              "teleport = \"allow\"\r\n"
              "weapons = [\"admin\"]\r\n"
              "future_thing = [\"admin\"]\r\n"
              "\r\n"
              "[chat]\r\n"
              "enabled = true\r\n",
          "only the changed keys are rewritten; CRLF, comments and unknown keys stay");
    MenuPolicy h3;
    const std::string hand3 = write(hand, h3);
    check(hand3 ==
              "[gameplay]\r\n"
              "realm = \"community\"\r\n"
              "\r\n"
              "# Who can open F8\r\n"
              "[menu]\r\n"
              "title = \"Staff menu\"\r\n"
              "\r\n"
              "[menu.features]\r\n"
              "teleport = \"allow\"\r\n"
              "future_thing = [\"admin\"]\r\n"
              "\r\n"
              "[chat]\r\n"
              "enabled = true\r\n",
          "defaults keep tables that still hold keys the launcher doesn't own");
    check(read(hand3).is_default(), "and read back as the defaults");

    // ---- only features limited: [menu.features] without [menu] -------------------------------------------------
    MenuPolicy f;
    feature(f, "spectate") = {FeatureRule::roles, {"admin"}};
    const std::string featuresOnly = write("[gameplay]\nrealm = \"community\"", f);
    check(featuresOnly == "[gameplay]\nrealm = \"community\"\n\n[menu.features]\nspectate = [\"admin\"]\n",
          "a file without a final newline gets one, and only [menu.features] is written");
    MenuPolicy f2 = f;
    f2.mode = MenuMode::off;
    check(write(featuresOnly, f2) == "[gameplay]\nrealm = \"community\"\n\n[menu]\nmode = \"off\"\n\n[menu.features]\nspectate = [\"admin\"]\n",
          "a new [menu] goes before an existing [menu.features]");
    check(write(featuresOnly, MenuPolicy{}) == "[gameplay]\nrealm = \"community\"\n", "and defaults remove it again");

    // ---- [menu] between other tables: removed with its comments, neighbours kept ---------------------------------
    const std::string middle = "[a]\nx = 1\n\n# menu\n[menu]\nmode = \"off\"\n\n# Chat settings\n[chat]\ny = 2\n";
    check(write(middle, MenuPolicy{}) == "[a]\nx = 1\n\n# Chat settings\n[chat]\ny = 2\n",
          "a [menu] table between others goes with its own comment; the next table's comment stays");
    check(write("\xEF\xBB\xBF[a]\nx = 1\n", off).compare(0, 3, "\xEF\xBB\xBF") == 0, "a byte-order mark is kept");

    // ---- forms the launcher refuses to edit ---------------------------------------------------------------------
    std::string error;
    for (const char* bad : {"menu.mode = \"off\"\n", "menu = { mode = \"off\" }\n", "[menu]\nfeatures = { teleport = false }\n",
                            "[menu]\nmode = \"off\"\n[menu]\nmode = \"roles\"\n", "[menu]\nmode = \"nobody\"\n",
                            "[menu]\nroles = [\"Admin\"]\n", "[menu.features]\nteleport = 3\n", "[[menu]]\nmode = \"off\"\n",
                            "[menu.features.teleport]\nroles = []\n", "[menu]\nmode = \"off\n"}) {
        const bool refused = !read_menu_policy(bad, error) && !write_menu_policy(bad, off, error) && !error.empty();
        std::string shown(bad);
        for (auto& c : shown) if (c == '\n') c = ' ';
        check(refused, "refused: " + shown + "(" + error + ")");
    }

    // ---- role names -------------------------------------------------------------------------------------------
    check(valid_menu_role("admin") && valid_menu_role("event_staff-2") && valid_menu_role(std::string(32, 'a')), "valid role names");
    check(!valid_menu_role("") && !valid_menu_role("Admin") && !valid_menu_role("a b") && !valid_menu_role(std::string(33, 'a')) &&
              !valid_menu_role("r\xC3\xB4le") && !valid_menu_role("\"x\""),
          "invalid role names: empty, upper case, spaces, too long, non-ASCII, quotes");

    // ---- the page's JSON ----------------------------------------------------------------------------------------
    {
        auto parsed = msix::ui::json::parse(R"({"mode":"roles","roles":["admin","moderator","admin"],
            "features":{"god_mode":{"rule":"roles","roles":["admin"]},"never_wanted":{"rule":"deny"},"teleport":{"rule":"allow"},"weapons":true}})");
        auto j = menu_policy_from_json(parsed.value(), error);
        check(j && j->mode == MenuMode::roles && j->roles == std::vector<std::string>{"admin", "moderator"} &&
                  feature(*j, "god_mode").rule == FeatureRule::roles && feature(*j, "never_wanted").rule == FeatureRule::deny,
              "page JSON: roles deduplicated, rules read");
        check(j && same(*menu_policy_from_json(menu_policy_to_json(*j), error), *j), "page JSON round trip");
        const auto refuse = [&](const char* text, const char* why) {
            auto v = msix::ui::json::parse(text);
            const bool refused = v && !menu_policy_from_json(v.value(), error);
            check(refused, std::string("page JSON refused: ") + why + " (" + error + ")");
        };
        refuse(R"({"mode":"roles","roles":[]})", "roles mode without roles");
        refuse(R"({"mode":"roles","roles":["Admin"]})", "upper-case role");
        refuse(R"({"mode":"everyone","features":{"god_mode":{"rule":"roles","roles":[]}}})", "feature roles without roles");
        refuse(R"({"mode":"everyone","features":{"fly":{"rule":"deny"}}})", "unknown feature");
        refuse(R"({"mode":"admins"})", "unknown mode");
        refuse(R"({"mode":"everyone","features":{"teleport":{"rule":"maybe"}}})", "unknown rule");
    }

    // ---- a world folder: pending before the first start, then in gameplay.toml ---------------------------------------
    {
        GUID id{};
        wchar_t guid[40]{};
        CoCreateGuid(&id);
        StringFromGUID2(id, guid, 40);
        const fs::path world = fs::temp_directory_path() / (std::wstring(L"sixm-menu-test-") + guid);
        fs::create_directories(world);
        check(load_world_menu(world).policy && load_world_menu(world).policy->is_default() && !world_menu_pending(world),
              "a new world has the default policy");
        check(save_world_menu(world, MenuPolicy{}, error) && !world_menu_pending(world), "defaults before the first start write nothing");
        check(save_world_menu(world, p, error) && world_menu_pending(world), "a policy before the first start waits in menu-policy.json");
        const auto waiting = load_world_menu(world);
        check(waiting.pending && waiting.policy && same(*waiting.policy, p), "the waiting policy is shown");
        fs::create_directories(world / L"data");
        std::ofstream(world / L"data" / L"gameplay.toml", std::ios::binary) << kBase; // what the first start renders
        check(apply_pending_world_menu(world, error) && !world_menu_pending(world), "first start: the waiting policy moves into gameplay.toml");
        check(slurp(world / L"data" / L"gameplay.toml") == withMenu, "gameplay.toml holds the policy after the rest of the file");
        const auto applied = load_world_menu(world);
        check(!applied.pending && applied.policy && same(*applied.policy, p), "and is read from gameplay.toml");
        check(save_world_menu(world, MenuPolicy{}, error) && slurp(world / L"data" / L"gameplay.toml") == kBase,
              "back to defaults: gameplay.toml is as rendered again");
        std::ofstream(world / L"data" / L"gameplay.toml", std::ios::binary) << "menu.mode = \"off\"\n";
        const auto damaged = load_world_menu(world);
        check(!damaged.policy && !damaged.error.empty(), "a menu the launcher can't edit is reported, not overwritten");
        check(!save_world_menu(world, p, error) && slurp(world / L"data" / L"gameplay.toml") == "menu.mode = \"off\"\n",
              "and saving leaves that file alone");
        std::error_code ec;
        fs::remove_all(world, ec);
    }

    std::printf(failures ? "%d failure(s)\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
