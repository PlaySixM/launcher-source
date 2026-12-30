#pragma once
// Saved accounts (0.2.41): the SixM accounts signed in on this PC, for "Switch account".
//
// accounts.json in the launcher's profile folder (per Windows user) lists up to kMax accounts per account service:
// player id, display name, avatar and the account's own look. Each session token (with the sign-in email, for a
// prefilled sign-in once the session ends) is sealed by the backend with DPAPI for the current Windows user, exactly
// like account.dat, and kept here as base64: nothing secret is in plain text. This header has no Windows calls, so the
// windowless test (tests/account_store_test.cpp) covers add, switch, remove, the cap and corrupt files.
#include <msix/ui/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace sixm::launcher::accounts {
namespace json = msix::ui::json;

inline constexpr std::size_t kMax = 5;                 // saved accounts per account service
inline constexpr std::size_t kFileMax = 512 * 1024;    // a larger file is not read

struct Saved {
    std::string issuer;          // the account service the session belongs to
    std::string player_id;
    std::string display_name;
    std::string avatar;          // "sixm-avatar:v1:..." or ""
    std::string sealed;          // base64 of the DPAPI-sealed {"token","email"}; "" if none
    bool expired = false;        // the service ended the session: sign in again
    std::int64_t last_used = 0;  // unix ms
    json::Value look;            // the account's look while another account is current (launcher.look's JSON), or null
};

struct Store {
    std::vector<Saved> list;
    std::string current;     // player id of the signed-in account ("" signed out)
    std::string look_owner;  // player id the look in launcher.json belongs to ("" not yet known)
};

/// Player ids as the account service issues them: short, URL-safe.
inline bool valid_player_id(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == ':' || c == '.'; });
}

/// "…" + the last four characters: enough to tell two accounts apart, not the whole id.
inline std::string id_hint(const std::string& id) {
    if (id.size() <= 4) return id;
    return "\xe2\x80\xa6" + id.substr(id.size() - 4);
}

inline std::string base64(const std::string& in) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const unsigned v = (static_cast<unsigned char>(in[i]) << 16) |
                           ((i + 1 < in.size() ? static_cast<unsigned char>(in[i + 1]) : 0u) << 8) |
                           (i + 2 < in.size() ? static_cast<unsigned char>(in[i + 2]) : 0u);
        out += abc[(v >> 18) & 63];
        out += abc[(v >> 12) & 63];
        out += i + 1 < in.size() ? abc[(v >> 6) & 63] : '=';
        out += i + 2 < in.size() ? abc[v & 63] : '=';
    }
    return out;
}

/// Strict: whole groups of four, padding only at the end. False for anything else.
inline bool unbase64(const std::string& in, std::string& out) {
    out.clear();
    if (in.size() % 4) return false;
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        return c == '+' ? 62 : c == '/' ? 63 : -1;
    };
    for (std::size_t i = 0; i < in.size(); i += 4) {
        int v[4];
        int pad = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = in[i + k];
            if (c == '=') {
                if (i + 4 != in.size() || k < 2) return false;
                ++pad;
                v[k] = 0;
            } else {
                if (pad) return false;
                v[k] = val(c);
                if (v[k] < 0) return false;
            }
        }
        const unsigned n = (v[0] << 18) | (v[1] << 12) | (v[2] << 6) | v[3];
        out += static_cast<char>((n >> 16) & 255);
        if (pad < 2) out += static_cast<char>((n >> 8) & 255);
        if (pad < 1) out += static_cast<char>(n & 255);
    }
    return true;
}

inline Saved* find(Store& s, const std::string& issuer, const std::string& id) {
    for (auto& a : s.list)
        if (a.issuer == issuer && a.player_id == id) return &a;
    return nullptr;
}
inline const Saved* find(const Store& s, const std::string& issuer, const std::string& id) {
    return find(const_cast<Store&>(s), issuer, id);
}

inline std::size_t count(const Store& s, const std::string& issuer) {
    return static_cast<std::size_t>(std::count_if(s.list.begin(), s.list.end(), [&](const Saved& a) { return a.issuer == issuer; }));
}

/// Adds or updates an account (matched by service and player id) and makes it current. At the cap, the account used
/// longest ago (never the current one) makes room; it goes to `evicted` (the caller ends its session).
inline bool upsert(Store& s, Saved a, Saved* evicted = nullptr) {
    if (!valid_player_id(a.player_id) || a.issuer.empty()) return false;
    if (Saved* have = find(s, a.issuer, a.player_id)) {
        if (a.look.is_null()) a.look = std::move(have->look);
        *have = std::move(a);
        s.current = have->player_id;
        return true;
    }
    while (count(s, a.issuer) >= kMax) {
        auto oldest = s.list.end();
        for (auto it = s.list.begin(); it != s.list.end(); ++it)
            if (it->issuer == a.issuer && it->player_id != s.current && (oldest == s.list.end() || it->last_used < oldest->last_used))
                oldest = it;
        if (oldest == s.list.end()) return false;
        if (evicted) *evicted = *oldest;
        if (s.look_owner == oldest->player_id) s.look_owner.clear();
        s.list.erase(oldest);
    }
    s.current = a.player_id;
    s.list.push_back(std::move(a));
    return true;
}

/// Forgets an account on this PC. Removing the current one leaves the store signed out.
inline bool remove(Store& s, const std::string& issuer, const std::string& id) {
    const auto before = s.list.size();
    s.list.erase(std::remove_if(s.list.begin(), s.list.end(), [&](const Saved& a) { return a.issuer == issuer && a.player_id == id; }),
                 s.list.end());
    if (s.list.size() == before) return false;
    if (s.current == id) s.current.clear();
    return true;
}

/// The page's list for one service, most recently used first: name, avatar and a short id hint. No email, no token;
/// `id` is the full player id the page sends back to switch (never shown).
inline json::Value list_json(const Store& s, const std::string& issuer) {
    std::vector<const Saved*> rows;
    for (const auto& a : s.list)
        if (a.issuer == issuer) rows.push_back(&a);
    std::stable_sort(rows.begin(), rows.end(), [](const Saved* x, const Saved* y) { return x->last_used > y->last_used; });
    json::Value out = json::Value::array();
    for (const Saved* a : rows)
        out.push(json::Value::object({{"id", a->player_id}, {"hint", id_hint(a->player_id)}, {"display_name", a->display_name},
                                      {"avatar", a->avatar}, {"current", a->player_id == s.current},
                                      {"expired", a->expired || a->sealed.empty()}}));
    return out;
}

/// Reads accounts.json. A missing file is an empty store; an unreadable, oversized or malformed one is an empty store
/// with `error` set (the caller logs it; the next save replaces the file). Bad entries are skipped one by one.
inline Store load(const std::filesystem::path& file, std::string* error = nullptr) {
    Store s;
    auto fail = [&](const char* why) {
        if (error) *error = why;
        return Store{};
    };
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec) return s; // missing
    if (size > kFileMax) return fail("saved accounts file too large"); // checked before reading any of it
    std::ifstream in(file, std::ios::binary);
    if (!in) return fail("saved accounts file unreadable");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.size() > kFileMax) return fail("saved accounts file too large");
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object() || doc->get_int("v") != 1) return fail("saved accounts file unreadable");
    const json::Value* list = doc->find("accounts");
    if (!list || !list->is_array()) return fail("saved accounts file unreadable");
    for (const auto& item : list->as_array()) {
        if (!item.is_object()) continue;
        Saved a;
        a.issuer = item.get_string("issuer");
        a.player_id = item.get_string("player_id");
        if (a.issuer.empty() || a.issuer.size() > 256 || !valid_player_id(a.player_id) || find(s, a.issuer, a.player_id)) continue;
        if (count(s, a.issuer) >= kMax) continue;
        a.display_name = item.get_string("display_name").substr(0, 64);
        const std::string avatar = item.get_string("avatar");
        a.avatar = avatar.size() < 64 && avatar.rfind("sixm-avatar:v1:", 0) == 0 ? avatar : std::string();
        std::string raw;
        const std::string sealed = item.get_string("sealed");
        a.sealed = sealed.size() <= 16384 && unbase64(sealed, raw) ? sealed : std::string();
        a.expired = item.get_bool("expired");
        a.last_used = item.get_int("last_used");
        if (const json::Value* look = item.find("look"); look && look->is_object()) a.look = *look;
        s.list.push_back(std::move(a));
    }
    const std::string current = doc->get_string("current");
    for (const auto& a : s.list)
        if (a.player_id == current) s.current = current;
    const std::string owner = doc->get_string("look_owner");
    if (valid_player_id(owner)) s.look_owner = owner;
    return s;
}

/// Writes accounts.json through a temporary file; removes it when nothing is left to keep.
inline bool save(const std::filesystem::path& file, const Store& s) {
    std::error_code ec;
    if (s.list.empty() && s.look_owner.empty()) {
        std::filesystem::remove(file, ec);
        return !ec;
    }
    json::Value list = json::Value::array();
    for (const auto& a : s.list)
        list.push(json::Value::object({{"issuer", a.issuer}, {"player_id", a.player_id}, {"display_name", a.display_name},
                                       {"avatar", a.avatar}, {"sealed", a.sealed}, {"expired", a.expired},
                                       {"last_used", a.last_used}, {"look", a.look}}));
    std::filesystem::create_directories(file.parent_path(), ec);
    const auto tmp = std::filesystem::path(file).concat(L".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << json::serialize(json::Value::object({{"v", 1}, {"current", s.current}, {"look_owner", s.look_owner}, {"accounts", list}}));
        if (!out) return false;
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) std::filesystem::remove(tmp, ec);
    return !ec;
}

/// A session may be saved under a player id only when that id was read from the account service (/v1/me) for this very
/// token, or the token came out of that id's own saved entry: never the previous account's id while a new token waits
/// for its profile.
inline bool may_remember(const std::string& token, const std::string& verified_token, const std::string& player_id) {
    return !token.empty() && token == verified_token && valid_player_id(player_id);
}

/// The saved entries Sign out removes: the verified current account, and any entry holding the session being signed
/// out (`holds_token`), so no live session stays on disk when the profile was never read (offline start, service down).
template <class HoldsToken>
inline std::vector<std::string> sign_out_targets(const Store& s, const std::string& issuer, const std::string& verified_id,
                                                 HoldsToken holds_token) {
    std::vector<std::string> ids;
    for (const auto& a : s.list)
        if (a.issuer == issuer && ((!verified_id.empty() && a.player_id == verified_id) || holds_token(a))) ids.push_back(a.player_id);
    return ids;
}

/// Why switching (or adding) an account must wait, or "": the game holds the current account's session and character.
/// `preparing`: a Prepare (setup) runs; `conn_state`: the launcher's connection state; `game_open`: the game is running.
inline std::string switch_blocked(bool preparing, const std::string& conn_state, bool game_open) {
    if (preparing) return "Wait for Prepare to finish before switching accounts.";
    if (conn_state == "launching" || conn_state == "handshaking")
        return "A join is in progress. Wait for it to finish or cancel it before switching accounts.";
    if (game_open || conn_state == "connected" || conn_state == "disconnecting") return "Close the game before switching accounts.";
    return {};
}

}  // namespace sixm::launcher::accounts
