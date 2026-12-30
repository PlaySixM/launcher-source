#pragma once
// SixM Online: Play Online chosen in the game's native pause menu (SixM docs/NATIVE_FRONTEND_PROVIDER.md).
// The game module writes <host profile>\sixm-native-request.json in exactly this shape:
//   {"schema":"sixm.native-request.v1","action":"play_online","serial":N,"pid":P,"stamp":MS}
// The launcher acts on it only for the game process it started (pid), only while fresh (Unix ms), once per serial,
// and only when the game is open offline or after Leave Online; the join is the launcher's own Join.
#include <cstdint>
#include <regex>
#include <string>
#include <string_view>

namespace sixm::launcher {

struct NativeRequest {
    std::uint64_t serial{}, stampMs{};
    std::uint32_t pid{};
};

inline constexpr std::uint64_t nativeRequestFreshMs = 30000;

// A finished controller can leave a live game after a user disconnect, failed
// admission or cancellation. Its last progress message is not an ownership signal.
inline bool can_consume_native_join(std::string_view connection, bool controllerOrSetupActive) {
    return !controllerOrSetupActive && (connection == "idle" || connection == "failed");
}

// True and filled for a well-formed Play Online request; nothing else is accepted.
inline bool parse_native_request(const std::string& text, NativeRequest& out) {
    static const std::regex shape(
        R"(^\{"schema":"sixm\.native-request\.v1","action":"play_online","serial":([0-9]{1,19}),"pid":([0-9]{1,10}),"stamp":([0-9]{1,16})\}$)");
    std::smatch m;
    if (text.size() > 256 || !std::regex_match(text, m, shape)) return false;
    try {
        out.serial = std::stoull(m[1].str());
        const auto pid = std::stoull(m[2].str());
        out.stampMs = std::stoull(m[3].str());
        if (!out.serial || !pid || pid > 0xFFFFFFFFull) return false;
        out.pid = static_cast<std::uint32_t>(pid);
    } catch (...) {
        return false;
    }
    return true;
}

// Whether to act: the game the launcher started, fresh (a little clock slack either way), not seen before.
inline bool accept_native_request(const NativeRequest& r, std::uint32_t ownedGamePid, std::uint64_t nowMs,
                                  std::uint64_t lastSerial) {
    if (!ownedGamePid || r.pid != ownedGamePid || r.serial <= lastSerial) return false;
    if (r.stampMs > nowMs + 5000) return false;
    return nowMs - (r.stampMs > nowMs ? nowMs : r.stampMs) <= nativeRequestFreshMs;
}

}  // namespace sixm::launcher
