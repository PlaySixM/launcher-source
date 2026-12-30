#pragma once
// The in-game F8 mod menu (SixM Menu) policy of a hosted world: gameplay.toml [menu] and [menu.features].
//
//   [menu]
//   mode = "roles"                  # "everyone" (default) | "roles" | "off"
//   roles = ["admin", "moderator"]  # used when mode = "roles"
//   [menu.features]
//   god_mode = ["admin"]            # true / "allow" (default), false / "deny", or the roles that keep it
//
// The hosting component (SixM-World.ps1) renders gameplay.toml when a world starts and keeps every line it
// does not own, so the launcher edits these two tables in place and leaves the rest of the file byte for
// byte. Before a world's first start there is no gameplay.toml yet: the policy waits in menu-policy.json
// beside world.json and is written into gameplay.toml after that start.
#include "msix/ui/json.hpp"
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sixm_launcher {

enum class MenuMode { everyone, roles, off };
enum class FeatureRule { allow, deny, roles };

inline constexpr std::array<const char*, 13> kMenuFeatures = {
    "teleport", "vehicle_spawn", "vehicle_tools", "god_mode", "never_wanted", "weapons", "noclip",
    "freecam", "sandbox", "visuals", "player_list", "spectate", "appearance"};
inline constexpr std::size_t kMaxMenuRoles = 32;

struct MenuFeature {
    FeatureRule rule = FeatureRule::allow;
    std::vector<std::string> roles; // rule == roles
};

struct MenuPolicy {
    MenuMode mode = MenuMode::everyone;
    std::vector<std::string> roles; // mode == roles
    std::array<MenuFeature, kMenuFeatures.size()> features{};
    bool is_default() const;
};

/// A server role name: the operator roles or a custom [[roles]] name, lower-case [a-z0-9_-], 1-32 characters.
bool valid_menu_role(std::string_view name);

/// The page's form: {mode, roles, features: {teleport: {rule: "allow"|"deny"|"roles", roles: [...]}}}.
/// Absent features are allowed. On failure returns nullopt and a sentence for the player in error.
std::optional<MenuPolicy> menu_policy_from_json(const msix::ui::json::Value& value, std::string& error);
msix::ui::json::Value menu_policy_to_json(const MenuPolicy& policy);

/// Reads [menu] / [menu.features] from gameplay.toml text; no section means the defaults. Refuses forms
/// it cannot edit safely (dotted or inline menu tables, unknown values) with an explanation in error.
std::optional<MenuPolicy> read_menu_policy(std::string_view toml, std::string& error);
/// Returns toml with the menu tables changed to policy. Keys that already say the wanted thing, comments
/// and every other table stay as they are; a key going back to its default is removed, and a menu table
/// left without keys by that is removed too. Text already matching the policy comes back unchanged.
std::optional<std::string> write_menu_policy(std::string_view toml, const MenuPolicy& policy, std::string& error);

/// A hosted world folder (<profile>/hosting/worlds/<id>).
struct WorldMenu {
    std::optional<MenuPolicy> policy; // nullopt when gameplay.toml has a menu section the launcher can't edit
    bool pending = false;             // saved before the first start; not in gameplay.toml yet
    std::string error;
};
WorldMenu load_world_menu(const std::filesystem::path& world);
/// Into data/gameplay.toml when the world has one, otherwise into menu-policy.json (removed at defaults).
bool save_world_menu(const std::filesystem::path& world, const MenuPolicy& policy, std::string& error);
/// True when menu-policy.json waits for the world's gameplay.toml.
bool world_menu_pending(const std::filesystem::path& world);
/// Writes the waiting policy into data/gameplay.toml and removes menu-policy.json.
bool apply_pending_world_menu(const std::filesystem::path& world, std::string& error);

} // namespace sixm_launcher
