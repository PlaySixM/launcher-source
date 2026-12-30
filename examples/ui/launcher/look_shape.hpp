#pragma once
// SixM Online body shape in the launcher's look: Body Fat and Muscle, on top of the chosen person's own body, and (0.2.40)
// the body type, per-part body and face shape. The same keys and ranges as the SixM server (online.creator clamps to
// them) and the game's F8 creator (SixM shared/body_look.hpp): fat -100 (lean) .. 100 (heavy), muscle -40 .. 100, every
// part and face value -100 .. 100; all 0 is the person as the game draws them. Kept in launcher.json "look" and in each
// prepared copy's sixm-look.json as "shape": {"fat", "muscle", "type"?, "parts"?, "face"?} (only values other than 0);
// the server stays the authority when the player joins.
#include <msix/ui/json.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace sixm::launcher {

inline constexpr int look_fat_min = -100, look_fat_max = 100, look_muscle_min = -40, look_muscle_max = 100;
inline constexpr int look_value_min = -100, look_value_max = 100;

// The keys, in SixM's order (shared/body_look.hpp): a key never changes meaning.
inline constexpr const char* look_part_keys[] = {
    "chest_fat", "chest_muscle", "belly_fat", "belly_muscle", "hips_fat", "hips_muscle", "legs_fat", "legs_muscle", "arms_fat",
    "arms_muscle", "back_fat", "back_muscle", "neck_fat", "neck_muscle", "breasts", "belly_round", "hip_width", "butt_size"};
inline constexpr const char* look_face_keys[] = {
    "head_width", "head_height", "head_depth", "head_back", "jaw_size", "jaw_width", "jaw_forward", "jaw_height", "chin_size",
    "chin_width", "chin_forward", "chin_height", "cheek_fullness", "cheeks_out", "cheek_height", "eye_size", "eye_spacing",
    "eye_height", "eye_depth", "ear_size", "ears_out", "ear_height", "throat", "neck_sides"};
inline constexpr const char* look_type_keys[] = {"own", "slim", "athletic", "muscular", "heavy", "curvy", "stocky", "custom"};

struct LookShape {
    int fat = 0, muscle = 0;
    std::string type;                 ///< a body type key ("" or "own": the person's own build)
    std::map<std::string, int> parts;  ///< key -> -100..100, only values other than 0
    std::map<std::string, int> face;
    bool operator==(const LookShape&) const = default;
    bool has_detail() const { return (!type.empty() && type != "own") || !parts.empty() || !face.empty(); }
};

template <std::size_t N> bool look_known(const char* const (&keys)[N], std::string_view k) {
    for (const char* x : keys)
        if (k == x) return true;
    return false;
}

/// A body value: a whole number inside its range (rounded, clamped); `fallback` when `v` is not a finite number.
inline int look_shape_value(const msix::ui::json::Value* v, int lo, int hi, int fallback) {
    if (!v || !v->is_number() || !std::isfinite(v->as_number())) return fallback;
    const double n = std::clamp(v->as_number(), double(lo), double(hi));
    return static_cast<int>(std::lround(n));
}

/// {key: value} of an object, kept by `keys`: whole numbers -100..100 (rounded, clamped), 0 and non-numbers left out.
template <std::size_t N>
std::map<std::string, int> look_values_of(const msix::ui::json::Value* o, const char* const (&keys)[N]) {
    std::map<std::string, int> out;
    if (!o || !o->is_object()) return out;
    for (const auto& [k, v] : o->as_object()) {
        if (!look_known(keys, k)) continue;
        const int n = look_shape_value(&v, look_value_min, look_value_max, 0);
        if (n) out[k] = n;
    }
    return out;
}

/// The shape an object carries as {"fat", "muscle", "type", "parts", "face"} (fat or muscle absent or not numbers:
/// `fallback`'s; none of type, parts and face: `fallback`'s detail, else the object's replaces it).
inline LookShape look_shape_of(const msix::ui::json::Value* o, LookShape fallback = {}) {
    if (!o || !o->is_object()) return fallback;
    LookShape s = fallback;
    s.fat = look_shape_value(o->find("fat"), look_fat_min, look_fat_max, fallback.fat);
    s.muscle = look_shape_value(o->find("muscle"), look_muscle_min, look_muscle_max, fallback.muscle);
    const auto* t = o->find("type");
    const auto* p = o->find("parts");
    const auto* f = o->find("face");
    if (t || p || f) {
        s.parts = look_values_of(p, look_part_keys);
        s.face = look_values_of(f, look_face_keys);
        const std::string type = t && t->is_string() ? t->as_string() : std::string();
        s.type = look_known(look_type_keys, type) ? type : (s.parts.empty() ? std::string() : std::string("custom"));
        if (s.type == "own") s.type.clear();
    }
    return s;
}

/// The outfit with a look (0.2.40): one of the person's own looks, 8 hex digits, kept upper case; anything else is "" (none).
/// The launcher keeps it as the player chose it; the game sends it only when it is one of the person's (creator_outfits),
/// and the server accepts only those.
inline std::string look_outfit_of(const msix::ui::json::Value* v) {
    if (!v || !v->is_string() || v->as_string().size() != 8) return {};
    std::string s = v->as_string();
    for (char& c : s) {
        if (c >= 'a' && c <= 'f') c = char(c - 'a' + 'A');
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return {};
    }
    return s == "00000000" ? std::string() : s;
}

/// The pieces with a look (0.2.41.7, SixM look schema v3): pieces of the game's clothing catalogue worn over the person,
/// one per slot, as {slot: item}. A slot is a SixM id (lower case letters and "_", at most 24); an item is the catalogue
/// item id (8 hex digits, kept upper case) or "off" (the person's own piece of that slot taken off). A slot left out is
/// the person's own. At most `look_pieces_max` slots; anything else is left out. The server checks every piece against
/// its catalogue and the person's body, and drops what doesn't fit.
inline constexpr std::size_t look_pieces_max = 64, look_ink_max = 16;
inline bool look_slot_id(std::string_view s) {
    if (s.empty() || s.size() > 24 || !(s[0] >= 'a' && s[0] <= 'z')) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || c == '_')) return false;
    return true;
}
inline std::map<std::string, std::string> look_pieces_of(const msix::ui::json::Value* o) {
    std::map<std::string, std::string> out;
    if (!o || !o->is_object()) return out;
    for (const auto& [slot, v] : o->as_object()) {
        if (out.size() >= look_pieces_max || !look_slot_id(slot)) continue;
        if (v.is_string() && v.as_string() == "off") {
            out[slot] = "off";
            continue;
        }
        const std::string item = look_outfit_of(&v); // the same form: 8 hex digits, upper case
        if (!item.empty()) out[slot] = item;
    }
    return out;
}
/// The tattoos with a look (v3 "ink"): catalogue item ids in the order they go on, each once, at most `look_ink_max`.
inline std::vector<std::string> look_ink_of(const msix::ui::json::Value* a) {
    std::vector<std::string> out;
    if (!a || !a->is_array()) return out;
    for (const auto& v : a->as_array()) {
        const std::string item = look_outfit_of(&v);
        if (item.empty() || std::find(out.begin(), out.end(), item) != out.end()) continue;
        if (out.size() >= look_ink_max) break;
        out.push_back(item);
    }
    return out;
}
inline msix::ui::json::Value look_pieces_json(const std::map<std::string, std::string>& m) {
    msix::ui::json::Object o;
    for (const auto& [slot, item] : m) o.emplace_back(slot, msix::ui::json::Value(item));
    return msix::ui::json::Value(std::move(o));
}
inline msix::ui::json::Value look_ink_json(const std::vector<std::string>& l) {
    msix::ui::json::Array a;
    for (const auto& item : l) a.emplace_back(item);
    return msix::ui::json::Value(std::move(a));
}

inline msix::ui::json::Value look_shape_json(const LookShape& s) {
    using msix::ui::json::Value;
    msix::ui::json::Object o{{"fat", Value(static_cast<double>(s.fat))}, {"muscle", Value(static_cast<double>(s.muscle))}};
    if (!s.type.empty() && s.type != "own") o.emplace_back("type", Value(s.type));
    auto values = [](const std::map<std::string, int>& m, const auto& keys) {
        msix::ui::json::Object out;
        for (const char* k : keys)
            if (const auto it = m.find(k); it != m.end() && it->second) out.emplace_back(k, Value(static_cast<double>(it->second)));
        return out;
    };
    if (!s.parts.empty()) o.emplace_back("parts", Value(values(s.parts, look_part_keys)));
    if (!s.face.empty()) o.emplace_back("face", Value(values(s.face, look_face_keys)));
    return Value(std::move(o));
}

}  // namespace sixm::launcher
