#pragma once
// Controls (launcher page "Controls"): every SixM key a player can change, read from and written to the files the
// game-side programs already read at start. Nothing here is new to them:
//   * keys.cfg  (%LOCALAPPDATA%\SixM, sixm-client): chat=<VK> and players=<VK>, decimal; only Y or Page Up, different.
//   * voice.cfg (%LOCALAPPDATA%\SixM, sixm-client): ptt_key=<VK 1..254> and ptt_pad=<XInput button bits>, decimal;
//     ptt_ps_mic=0|1 (0.2.43): the DualSense mic button talks too (sixm-client reads it from HID, ps_mic.hpp).
//     radio_key=<VK 1..254, 0 none> (0.2.49): speaks into the channel a server's script put the player in.
//   * the SixM Menu's settings.ini (<ViceHook folder>\SixMMenu in each prepared copy): menu_key=F8, noclip_key=...,
//     menu_pad=RB+Left, ...; key names, "auto" (the menu's own default) or "none".
// The in-game F8 menu writes the same files, so the files are the only record: the page reads them each time it opens.
// Plain functions on text, no Windows calls: tests/controls_test.cpp.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sixm::launcher::controls {

enum class Store { keys_cfg, voice_cfg, menu_ini };
// What keys an action may use: chat and the player list only Y or Page Up (the game passes only those and F2-F12 to
// SixM's pages); push to talk and the radio any key SixM can read; menu hotkeys the keys the SixM Menu can bind.
enum class KeySet { page, any, menu };

struct Action {
    const char* id;
    const char* label;
    const char* group;      // "Online", "Voice", "SixM Menu"
    Store store;
    const char* key_field;  // line name in its file
    const char* pad_field;  // nullptr: no controller binding
    std::uint32_t default_key;  // 0: no key
    std::uint16_t default_pad;  // 0: none
    KeySet keys;
    bool key_required;      // false: "none" is allowed
};

inline constexpr std::uint32_t kY = 0x59, kPageUp = 0x21, kN = 0x4E, kF8 = 0x77, kComma = 0xBC, kF11 = 0x7A, kF12 = 0x7B, kHome = 0x24;
inline constexpr std::uint16_t kPadRB = 0x0200, kPadLeft = 0x0004, kPadRight = 0x0008;

inline const std::vector<Action>& actions() {
    static const std::vector<Action> list = {
        {"chat", "Open chat", "Online", Store::keys_cfg, "chat", nullptr, kY, 0, KeySet::page, true},
        {"players", "Player list", "Online", Store::keys_cfg, "players", nullptr, kPageUp, 0, KeySet::page, true},
        {"push_to_talk", "Push to talk", "Voice", Store::voice_cfg, "ptt_key", "ptt_pad", kN, 0, KeySet::any, true},
        {"radio", "Talk on the radio", "Voice", Store::voice_cfg, "radio_key", nullptr, kComma, 0, KeySet::any, false},
        {"menu", "Open SixM Menu", "SixM Menu", Store::menu_ini, "menu_key", "menu_pad", kF8, kPadRB | kPadLeft, KeySet::menu, true},
        {"noclip", "Noclip", "SixM Menu", Store::menu_ini, "noclip_key", "noclip_pad", kF11, 0, KeySet::menu, false},
        {"first_person", "First person", "SixM Menu", Store::menu_ini, "first_person_key", "first_person_pad", kF12, 0, KeySet::menu, false},
        {"spooner", "Spooner mode", "SixM Menu", Store::menu_ini, "spooner_key", "spooner_pad", kHome, 0, KeySet::menu, false},
        {"waypoint", "Teleport to waypoint", "SixM Menu", Store::menu_ini, "waypoint_key", "waypoint_pad", 0, 0, KeySet::menu, false},
        {"undo_teleport", "Undo last teleport", "SixM Menu", Store::menu_ini, "undo_teleport_key", "undo_teleport_pad", 0, 0, KeySet::menu, false},
        {"auto_drive", "Auto drive to waypoint", "SixM Menu", Store::menu_ini, "auto_drive_key", "auto_drive_pad", 0, 0, KeySet::menu, false},
        {"vehicle_jump", "Vehicle jump", "SixM Menu", Store::menu_ini, "vehicle_jump_key", "vehicle_jump_pad", 0, 0, KeySet::menu, false},
        {"restore_character", "Restore original character", "SixM Menu", Store::menu_ini, "restore_character_key", "restore_character_pad", 0, 0, KeySet::menu, false},
        {"clean", "Clean recording", "SixM Menu", Store::menu_ini, "clean_key", "clean_pad", 0, 0, KeySet::menu, false},
        {"ghost", "Ghost observer", "SixM Menu", Store::menu_ini, "ghost_key", "ghost_pad", 0, 0, KeySet::menu, false},
    };
    return list;
}
inline const Action* find(std::string_view id) {
    for (const auto& a : actions())
        if (id == a.id) return &a;
    return nullptr;
}

// ---- key names --------------------------------------------------------------------------------------------------
// The SixM Menu's own names (its settings.ini), so a name written here is one it reads.
struct KeyName { std::uint32_t vk; const char* name; };
inline const std::vector<KeyName>& key_names() {
    static const std::vector<KeyName> list = [] {
        std::vector<KeyName> v;
        static const char* const f[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
        for (int i = 0; i < 12; ++i) v.push_back({0x70u + i, f[i]});
        static const char* const letters[] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                                              "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
        for (int i = 0; i < 26; ++i) v.push_back({std::uint32_t('A' + i), letters[i]});
        static const char* const digits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
        for (int i = 0; i < 10; ++i) v.push_back({std::uint32_t('0' + i), digits[i]});
        static const char* const num[] = {"Num 0", "Num 1", "Num 2", "Num 3", "Num 4", "Num 5", "Num 6", "Num 7", "Num 8", "Num 9"};
        for (int i = 0; i < 10; ++i) v.push_back({0x60u + i, num[i]});
        const KeyName rest[] = {
            {0x04, "Mouse 3"}, {0x05, "Mouse 4"}, {0x06, "Mouse 5"}, {0x08, "Backspace"}, {0x09, "Tab"}, {0x0D, "Enter"},
            {0x10, "Shift"}, {0x11, "Ctrl"}, {0x12, "Alt"}, {0x13, "Pause"}, {0x14, "Caps Lock"}, {0x1B, "Esc"},
            {0x20, "Space"}, {0x21, "Page Up"}, {0x22, "Page Down"}, {0x23, "End"}, {0x24, "Home"}, {0x25, "Left"},
            {0x26, "Up"}, {0x27, "Right"}, {0x28, "Down"}, {0x2D, "Insert"}, {0x2E, "Delete"}, {0x6A, "Num *"},
            {0x6B, "Num +"}, {0x6D, "Num -"}, {0x6E, "Num ."}, {0x6F, "Num /"}, {0x91, "Scroll Lock"},
            {0xA0, "Left Shift"}, {0xA1, "Right Shift"}, {0xA2, "Left Ctrl"}, {0xA3, "Right Ctrl"}, {0xA4, "Left Alt"},
            {0xA5, "Right Alt"}, {0xBA, ";"}, {0xBB, "="}, {0xBC, ","}, {0xBD, "-"}, {0xBE, "."}, {0xBF, "/"},
            {0xC0, "`"}, {0xDB, "["}, {0xDC, "\\"}, {0xDD, "]"}, {0xDE, "'"},
        };
        v.insert(v.end(), std::begin(rest), std::end(rest));
        return v;
    }();
    return list;
}
inline std::string key_name(std::uint32_t vk) {
    if (!vk) return "None";
    for (const auto& k : key_names())
        if (k.vk == vk) return k.name;
    char hex[16];
    std::snprintf(hex, sizeof hex, "Key 0x%02X", unsigned(vk & 0xFF));
    return hex;
}
inline char lower_ascii(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
inline bool same_text(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower_ascii(a[i]) != lower_ascii(b[i])) return false;
    return true;
}
inline std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}
// A key by name ("F8", "page up") or as hex ("0x77"); 0 when unknown.
inline std::uint32_t key_from_name(std::string_view text) {
    text = trim(text);
    for (const auto& k : key_names())
        if (same_text(text, k.name)) return k.vk;
    if (text.size() > 2 && text.size() <= 4 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        std::uint32_t n = 0;
        for (char c : text.substr(2)) {
            c = lower_ascii(c);
            if (c >= '0' && c <= '9') n = n * 16 + std::uint32_t(c - '0');
            else if (c >= 'a' && c <= 'f') n = n * 16 + std::uint32_t(c - 'a' + 10);
            else return 0;
        }
        return n > 0 && n < 0xFF ? n : 0;
    }
    return 0;
}

// ---- controller buttons (XInput bits; LT and RT are the SixM Menu's own bits 0x0400 and 0x0800) --------------------
struct PadButton { std::uint16_t bit; const char* name; };
inline const std::vector<PadButton>& pad_buttons() {
    static const std::vector<PadButton> list = {
        {0x0100, "LB"}, {0x0200, "RB"}, {0x0400, "LT"}, {0x0800, "RT"}, {0x0040, "LS"}, {0x0080, "RS"},
        {0x0020, "View"}, {0x0010, "Menu"}, {0x1000, "A"}, {0x2000, "B"}, {0x4000, "X"}, {0x8000, "Y"},
        {0x0001, "Up"}, {0x0002, "Down"}, {0x0004, "Left"}, {0x0008, "Right"},
    };
    return list;
}
inline int bit_count(std::uint32_t m) { int n = 0; for (; m; m &= m - 1) ++n; return n; }
inline std::string pad_name(std::uint16_t combo) {
    if (!combo) return "None";
    std::string out;
    for (const auto& b : pad_buttons())
        if (combo & b.bit) out += (out.empty() ? "" : "+") + std::string(b.name);
    return out;
}
// "RB+Left" in any case and order; 0 when a part is unknown or repeated.
inline std::uint16_t pad_from_name(std::string_view text) {
    std::uint16_t combo = 0;
    text = trim(text);
    if (text.empty()) return 0;
    while (true) {
        const auto plus = text.find('+');
        const auto part = trim(text.substr(0, plus));
        std::uint16_t bit = 0;
        for (const auto& b : pad_buttons())
            if (same_text(part, b.name)) bit = b.bit;
        if (!bit || (combo & bit)) return 0;
        combo = std::uint16_t(combo | bit);
        if (plus == std::string_view::npos) break;
        text = text.substr(plus + 1);
    }
    return combo;
}

// ---- which keys an action may take ----------------------------------------------------------------------------------
// Keys no SixM binding takes: SixM's pages (F2-F6), the keys players type and leave pages with, the mouse buttons the
// game aims with, and the Windows key. Returns who has it, or nullptr.
inline const char* reserved(std::uint32_t vk) {
    switch (vk) {
    case 0x01: case 0x02: return "the mouse buttons the game aims and shoots with";
    case 0x08: return "Backspace (typing)";
    case 0x0D: return "Enter (the game's confirm key)";
    case 0x1B: return "Esc (it closes pages and opens the pause menu)";
    case 0x5B: case 0x5C: return "the Windows key";
    case 0x71: return "the character page (F2)";
    case 0x72: return "the inventory (F3)";
    case 0x73: return "the bank (F4)";
    case 0x74: return "the HUD (F5)";
    case 0x75: return "the Online menu (F6)";
    case 0x76: return "the host's first-person view (F7)";
    case 0x78: return "the host's performance panel (F9)";
    case 0x79: return "the host's settings (F10)";
    default: return nullptr;
    }
}
// The SixM Menu's hotkey keys (its kKeyNames): no keys it navigates with (arrows, Enter, Backspace, -, Num 0-8),
// not W A S D, not Insert while ViceHook reloads plugins with it, not VODKA's [ and ].
inline bool menu_key(std::uint32_t vk) {
    if (vk >= 0x70 && vk <= 0x7B) return true;
    if (vk >= 'A' && vk <= 'Z') return vk != 'W' && vk != 'A' && vk != 'S' && vk != 'D';
    if (vk >= '0' && vk <= '9') return true;
    switch (vk) {
    case 0x24: case 0x23: case 0x21: case 0x22: case 0x2E: case 0x6A: case 0x6F: case 0x6D: case 0x6B: case 0x91:
    case 0x13: case 0x69: case 0x6E: case 0xBA: case 0xDE: case 0xBC: case 0xBE: case 0xBF: case 0xBB:
        return true;
    default: return false;
    }
}
// Keys the game module uses itself while you play: a binding there would do both.
inline const char* game_key(std::uint32_t vk) {
    switch (vk) {
    case 'E': return "Interact (E)";
    case 'H': return "the furniture editor (H)";
    case 'W': case 'A': case 'S': case 'D': return "walking and driving";
    case 0x20: return "jump and handbrake (Space)";
    default: return nullptr;
    }
}
// Whether `a` may use vk (0: no key). On refusal `why` is a sentence for the player.
inline bool key_allowed(const Action& a, std::uint32_t vk, std::string* why) {
    auto refuse = [&](std::string text) { if (why) *why = std::move(text); return false; };
    const std::string label = a.label;
    if (!vk) return a.key_required ? refuse(label + " needs a key.") : true;
    if (vk > 0xFE) return refuse("That key can't be used.");
    if (a.keys == KeySet::page)
        return vk == kY || vk == kPageUp ? true : refuse(label + " can use Y or Page Up: the game passes only those to SixM.");
    if (a.keys == KeySet::menu && vk == kF8) return true;  // the menu's own key; F8 is free for it on every host
    if (const char* who = reserved(vk)) return refuse(key_name(vk) + " is " + who + ".");
    if (const char* who = game_key(vk)) return refuse(key_name(vk) + " is " + who + " in SixM.");
    if (a.keys == KeySet::menu && !menu_key(vk)) return refuse("The SixM Menu can't use " + key_name(vk) + " as a hotkey.");
    return true;
}
inline bool pad_allowed(const Action& a, std::uint16_t combo, std::string* why) {
    auto refuse = [&](std::string text) { if (why) *why = std::move(text); return false; };
    if (!a.pad_field) return combo == 0 ? true : refuse(std::string(a.label) + " has no controller binding.");
    if (!combo) return a.default_pad && a.key_required ? refuse(std::string(a.label) + " always has a controller combination.") : true;
    if (a.store == Store::voice_cfg) {
        if (combo & 0x0C00) return refuse("Push to talk can't use LT or RT.");
        return bit_count(combo) <= 2 ? true : refuse("Pick one or two buttons.");
    }
    if (bit_count(combo) != 2) return refuse("SixM Menu hotkeys use two buttons held together, like RB+Left.");
    if (combo == (kPadRB | kPadRight)) return refuse("RB+Right is ViceMenu's.");
    return true;
}

// ---- bindings in effect -------------------------------------------------------------------------------------------
struct Binding {
    std::string id;
    std::uint32_t key = 0;
    std::uint16_t pad = 0;
    bool ps_mic = false;  // push to talk only: the DualSense / DualSense Edge mic button
};
using Bindings = std::vector<Binding>;

inline Bindings defaults() {
    Bindings b;
    for (const auto& a : actions()) b.push_back({a.id, a.default_key, a.default_pad});
    return b;
}
inline Binding* binding(Bindings& b, std::string_view id) {
    for (auto& x : b)
        if (x.id == id) return &x;
    return nullptr;
}
inline const Binding* binding(const Bindings& b, std::string_view id) {
    for (const auto& x : b)
        if (x.id == id) return &x;
    return nullptr;
}

struct Conflict {
    std::string a, b;  // action ids
    bool pad = false;  // a controller combination, else a key
};
// Two actions on one key or one controller combination. Push to talk on a pad is a set of buttons all held, so it
// clashes with a menu combination it is part of, or that is part of it.
inline std::vector<Conflict> conflicts(const Bindings& b) {
    std::vector<Conflict> out;
    for (std::size_t i = 0; i < b.size(); ++i)
        for (std::size_t j = i + 1; j < b.size(); ++j) {
            if (b[i].key && b[i].key == b[j].key) out.push_back({b[i].id, b[j].id, false});
            const auto p = b[i].pad, q = b[j].pad;
            if (p && q && (p == q || (p & q) == p || (p & q) == q)) out.push_back({b[i].id, b[j].id, true});
        }
    return out;
}
// Whose key (or combination) vk already is, other than `self`, or nullptr.
inline const Action* key_owner(const Bindings& b, std::string_view self, std::uint32_t vk, bool pad) {
    if (!vk) return nullptr;
    for (const auto& x : b) {
        if (x.id == self) continue;
        const bool clash = pad ? (x.pad && (x.pad == vk || (x.pad & vk) == x.pad || (x.pad & vk) == vk)) : x.key == vk;
        if (clash) return find(x.id);
    }
    return nullptr;
}

// ---- the files --------------------------------------------------------------------------------------------------
// The value of the last "name=value" line (spaces around both trimmed), or nullopt.
inline std::optional<std::string> get_line(std::string_view text, std::string_view name) {
    std::optional<std::string> found;
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        line = trim(line);
        const auto eq = line.find('=');
        if (line.empty() || line.front() == '#' || line.front() == ';' || eq == std::string_view::npos) continue;
        if (trim(line.substr(0, eq)) == name) found = std::string(trim(line.substr(eq + 1)));
    }
    return found;
}
// `text` with "name=value" in place of its first such line (later ones removed), or appended. Other lines are kept
// byte for byte, so the programs' own settings in the same file stay as they were.
inline std::string set_line(std::string_view text, std::string_view name, std::string_view value) {
    std::string out;
    bool done = false;
    const std::string line_out = std::string(name) + "=" + std::string(value);
    while (!text.empty()) {
        const auto end = text.find('\n');
        const auto raw = text.substr(0, end == std::string_view::npos ? text.size() : end + 1);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const auto line = trim(raw.substr(0, raw.size() - (raw.back() == '\n' ? 1 : 0)));
        const auto eq = line.find('=');
        const bool match = !line.empty() && line.front() != '#' && line.front() != ';' && eq != std::string_view::npos &&
                           trim(line.substr(0, eq)) == name;
        if (!match) { out += raw; continue; }
        if (done) continue;
        const bool crlf = raw.size() >= 2 && raw[raw.size() - 2] == '\r';
        out += line_out + (raw.back() == '\n' ? (crlf ? "\r\n" : "\n") : "");
        done = true;
    }
    if (!done) {
        if (!out.empty() && out.back() != '\n') out += '\n';
        out += line_out + "\n";
    }
    return out;
}

inline std::uint32_t parse_decimal(std::string_view v, std::uint32_t max_digits) {
    if (v.empty() || v.size() > max_digits) return 0;
    std::uint32_t n = 0;
    for (char c : v) {
        if (c < '0' || c > '9') return 0;
        n = n * 10 + std::uint32_t(c - '0');
    }
    return n;
}

// keys.cfg as sixm-client reads it (shared/key_bindings.hpp parse): Y or Page Up, different, else both defaults.
inline void read_keys_cfg(Bindings& b, std::string_view text) {
    std::uint32_t chat = kY, players = kPageUp;
    if (auto v = get_line(text, "chat")) { const auto n = parse_decimal(*v, 3); if (n == kY || n == kPageUp) chat = n; }
    if (auto v = get_line(text, "players")) { const auto n = parse_decimal(*v, 3); if (n == kY || n == kPageUp) players = n; }
    if (chat == players) chat = kY, players = kPageUp;
    binding(b, "chat")->key = chat;
    binding(b, "players")->key = players;
}
inline std::string write_keys_cfg(const Bindings& b, std::string_view text) {
    std::string out = text.empty() ? std::string("# SixM key bindings (Windows virtual-key codes)\n") : std::string(text);
    out = set_line(out, "chat", std::to_string(binding(b, "chat")->key));
    return set_line(out, "players", std::to_string(binding(b, "players")->key));
}
// voice.cfg (shared/voice_settings.hpp parse): ptt_key 1..254 else N; ptt_pad masked with the buttons it may use;
// ptt_ps_mic on only as "1".
inline void read_voice_cfg(Bindings& b, std::string_view text) {
    auto* ptt = binding(b, "push_to_talk");
    if (auto v = get_line(text, "ptt_key")) { const auto n = parse_decimal(*v, 6); ptt->key = n >= 1 && n <= 254 ? n : kN; }
    if (auto v = get_line(text, "ptt_pad")) { const auto n = parse_decimal(*v, 6); ptt->pad = n <= 0xFFFF ? std::uint16_t(n & 0xF3FF) : 0; }
    if (auto v = get_line(text, "ptt_ps_mic")) ptt->ps_mic = *v == "1";
    if (auto v = get_line(text, "radio_key")) {
        const auto n = parse_decimal(*v, 6);
        binding(b, "radio")->key = *v == "0" ? 0 : n >= 1 && n <= 254 ? n : kComma;
    }
}
inline std::string write_voice_cfg(const Bindings& b, std::string_view text) {
    const auto* ptt = binding(b, "push_to_talk");
    std::string out = text.empty() ? std::string("# SixM voice settings\n") : std::string(text);
    out = set_line(out, "ptt_key", std::to_string(ptt->key));
    out = set_line(out, "ptt_pad", std::to_string(ptt->pad));
    out = set_line(out, "ptt_ps_mic", ptt->ps_mic ? "1" : "0");
    return set_line(out, "radio_key", std::to_string(binding(b, "radio")->key));
}
// The SixM Menu's settings.ini (Kerosene src/settings.cpp load): "auto" or nothing is the default, "none" no key
// (not for the menu itself), else a key name or 0x.. code; pads "RB+Left", "none" or "auto".
inline void read_menu_ini(Bindings& b, std::string_view text) {
    for (const auto& a : actions()) {
        if (a.store != Store::menu_ini) continue;
        auto* x = binding(b, a.id);
        if (auto v = get_line(text, a.key_field)) {
            if (same_text(*v, "none") && !a.key_required) x->key = 0;
            else if (!v->empty() && !same_text(*v, "auto")) {
                const auto vk = key_from_name(*v);
                if (vk && key_allowed(a, vk, nullptr)) x->key = vk;
            }
        }
        if (auto v = get_line(text, a.pad_field)) {
            if (same_text(*v, "none")) x->pad = a.key_required ? a.default_pad : 0;  // the menu always has one
            else if (!v->empty() && !same_text(*v, "auto")) {
                const auto combo = pad_from_name(*v);
                if (combo && pad_allowed(a, combo, nullptr)) x->pad = combo;
            }
        }
    }
}
inline std::string write_menu_ini(const Bindings& b, std::string_view text) {
    std::string out = text.empty() ? std::string("# SixM Menu settings (keys set in the SixM launcher)\n") : std::string(text);
    for (const auto& a : actions()) {
        if (a.store != Store::menu_ini) continue;
        const auto* x = binding(b, a.id);
        // The default is written as "auto", so the menu keeps choosing it (and its own fallback when a host takes it).
        const std::string key = x->key == a.default_key ? "auto" : x->key ? key_name(x->key) : "none";
        const std::string pad = x->pad == a.default_pad ? (a.default_pad ? "auto" : "none") : x->pad ? pad_name(x->pad) : "none";
        out = set_line(out, a.key_field, key);
        out = set_line(out, a.pad_field, pad);
    }
    return out;
}

// ---- a change ---------------------------------------------------------------------------------------------------
// The name of an action's controller binding: its combination, "PS Mic button", both, or "None".
inline constexpr const char* kPsMicName = "PS Mic button";
inline std::string controller_name(const Binding& x) {
    if (x.ps_mic) return x.pad ? pad_name(x.pad) + " / " + kPsMicName : kPsMicName;
    return pad_name(x.pad);
}
// Whether an action may use the DualSense mic button: push to talk only (sixm-client reads it; the SixM Menu doesn't).
inline bool ps_mic_allowed(const Action& a) { return a.store == Store::voice_cfg; }
// The controller binding is one slot: the mic button takes the place of a combination (assign_ps_mic), and a
// combination the place of the mic button (assign with pad). The mic button is nobody else's, so it never conflicts.
inline bool assign_ps_mic(Bindings& b, const Action& a, bool on, std::string* why) {
    if (!ps_mic_allowed(a)) {
        if (why) *why = std::string(a.label) + " can't use the PS mic button.";
        return false;
    }
    auto* self = binding(b, a.id);
    self->ps_mic = on;
    if (on) self->pad = 0;
    return true;
}
// Sets one action's key (or pad combination) in `b`. When another action has it: with `swap` that action takes this
// one's previous key (when it may use it, else none when it may have none); without, the change is refused and `owner`
// names who has it. Returns false with `why` set on refusal; `b` is unchanged then.
inline bool assign(Bindings& b, const Action& a, std::uint32_t value, bool pad, bool swap, std::string* why,
                   const Action** owner = nullptr) {
    std::string reason;
    const bool ok = pad ? pad_allowed(a, std::uint16_t(value), &reason) : key_allowed(a, value, &reason);
    if (!ok) { if (why) *why = reason; return false; }
    auto* self = binding(b, a.id);
    const std::uint32_t previous = pad ? self->pad : self->key;
    if (previous == value) {
        if (pad) self->ps_mic = false;  // a combination (or none) in place of the mic button
        return true;
    }
    const Action* other = key_owner(b, a.id, value, pad);
    if (owner) *owner = other;
    if (other) {
        const std::string what = pad ? pad_name(std::uint16_t(value)) : key_name(value);
        if (!swap) { if (why) *why = what + " is " + other->label + "'s."; return false; }
        auto* o = binding(b, other->id);
        std::uint32_t give = previous;
        if (pad ? !pad_allowed(*other, std::uint16_t(give), nullptr) : !key_allowed(*other, give, nullptr)) give = 0;
        const bool can_be_empty = pad ? pad_allowed(*other, 0, nullptr) : !other->key_required;
        if (!give && !can_be_empty) {
            if (why) *why = std::string(other->label) + " can't take " + (pad ? pad_name(std::uint16_t(previous)) : key_name(previous)) + ".";
            return false;
        }
        if (pad) o->pad = std::uint16_t(give); else o->key = give;
    }
    if (pad) self->pad = std::uint16_t(value), self->ps_mic = false; else self->key = value;
    return true;
}

}  // namespace sixm::launcher::controls
