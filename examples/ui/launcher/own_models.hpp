#pragma once
// SixM's own models (the hoverbike, SixM Arcade's pieces; SixM docs/developers/HOVERBIKE_LOOK.md). Start-VisibleGame.ps1 -OwnModels and -ArenaModels build
// them from the player's game before it starts, and the game module then takes part in the game's own file loading. That is asked for
// only when the server this join goes to says in its status reply that hoverbikes or arenas are on, each for itself. A server
// without them, an older server that says nothing and playing offline start the game without any of it. Tests: tests/own_models_test.cpp.
#include <string>
#include <string_view>

#include "msix/ui/json.hpp"

namespace sixm::launcher {

struct OwnModels {
    bool hoverbike = false;
    bool arena = false;
    explicit operator bool() const { return hoverbike || arena; }
};

/// "hoverbike": true and "arena": true in a server's status reply. Anything else, or nothing (older servers), is no.
inline OwnModels wants_own_models(const msix::ui::json::Value& status) {
    return {status.get_bool("hoverbike"), status.get_bool("arena")};
}

/// The switches for Start-VisibleGame.ps1, or nothing. Only those the script has: an older one would refuse the start.
inline std::wstring own_models_arg(OwnModels wanted, std::string_view script) {
    std::wstring out;
    if (wanted.hoverbike && script.find("[switch]$OwnModels") != std::string_view::npos) out += L" -OwnModels";
    if (wanted.arena && script.find("[switch]$ArenaModels") != std::string_view::npos) out += L" -ArenaModels";
    return out;
}

} // namespace sixm::launcher
