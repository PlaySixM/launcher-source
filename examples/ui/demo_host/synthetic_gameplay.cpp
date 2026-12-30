// Gameplay mocks for the demo interfaces: the character service (with appearance and
// outfits) and the property service, shaped after the server's contracts
// (docs/gameplay/SCRIPTING_API.md, PROPERTY.md, EVENT_CONTRACTS.md and the appearance and
// capabilities schemas on assignment/001-transport). Pages reach them the way they will
// reach the real services: msix.script.call('<domain>.<fn>', { ...args }) to a resource
// function, and gameplay.* script events. Everything here is synthetic and in memory;
// nothing talks to a game. See docs/ui/GAMEPLAY_API_MOCKS.md.
#include "synthetic_server.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <ctime>

namespace demo {

using msix::ui::json::Value;

namespace {

Value obj(std::initializer_list<msix::ui::json::Member> m) { return Value::object(m); }

// Error codes from msix_scripting's set; gameplay reasons go at the start of the message.
constexpr const char* kInvalidArgument = "invalid-argument";
constexpr const char* kNotFound = "not-found";
constexpr const char* kAlreadyExists = "already-exists";
constexpr const char* kInvalidState = "invalid-state";
constexpr const char* kLimitExceeded = "limit-exceeded";
constexpr const char* kPermissionDenied = "permission-denied";

constexpr std::size_t kMaxCharacters = 3;
constexpr std::size_t kMaxOutfits = 8;

bool valid_name_part(const std::string& s) {
    if (s.size() < 2 || s.size() > 20) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '\'')) return false;
    return s[0] >= 'A' && s[0] <= 'Z';
}

/// "First Last": two parts, each a valid name.
bool valid_character_name(const std::string& s) {
    const auto sp = s.find(' ');
    return sp != std::string::npos && s.find(' ', sp + 1) == std::string::npos &&
           valid_name_part(s.substr(0, sp)) && valid_name_part(s.substr(sp + 1));
}

bool valid_token(const std::string& s) { // ^[a-z0-9._-]{1,64}$
    if (s.empty() || s.size() > 64) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return false;
    return true;
}

bool index_ok(const Value* v, std::int64_t count) {
    return v && v->is_integer() && v->as_int() >= 0 && v->as_int() < count;
}

bool unit_ok(const Value* v, double lo, double hi) {
    return v && v->is_number() && v->as_number() >= lo && v->as_number() <= hi;
}

std::string money(std::int64_t minor) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "$%lld.%02lld", static_cast<long long>(minor / 100),
                  static_cast<long long>(std::llabs(minor % 100)));
    return buf;
}

int level_rank(const std::string& level) {
    static const char* order[] = {"none", "guest", "resident", "manager", "tenant", "co_owner", "owner"};
    for (int i = 0; i < 7; ++i)
        if (level == order[i]) return i;
    return 0;
}

/// The single map argument of a gameplay call (script.call passes an argument list).
const Value& map_arg(const Value& args) {
    static const Value empty = Value::object();
    if (args.is_array() && !args.as_array().empty() && args.as_array()[0].is_object()) return args.as_array()[0];
    return empty;
}

} // namespace

void SyntheticServer::init_gameplay() {
    account_id_ = "5d0c1a7e-0000-4000-8000-00000000a001"; // the demo player's synthetic account
    directory_ = {{"9b2e4f10-0000-4000-8000-0000000c0101", "Alex Moreno"},
                  {"9b2e4f10-0000-4000-8000-0000000c0102", "Sam Okafor"},
                  {"9b2e4f10-0000-4000-8000-0000000c0103", "Jordan Lee"}};
    auto prop = [](std::string id, std::string kind, std::string name, std::int64_t price, std::int64_t rent,
                   int resale, std::string interior, std::string mode, int storage) {
        MockProperty p;
        p.id = std::move(id);
        p.kind = std::move(kind);
        p.name = std::move(name);
        p.price = price;
        p.rent_price = rent;
        p.rent_period_s = rent ? 7 * 24 * 3600 : 0;
        p.resale_percent = resale;
        p.interior_id = std::move(interior);
        p.instance_mode = std::move(mode);
        p.storage_slots = storage;
        return p;
    };
    properties_ = {
        prop("apt.harbor.1", "apartment", "Harbor Street, flat 1", 1'250'000, 45'000, 70, "interior.apartment.small",
             "per_owner", 20),
        prop("apt.harbor.4", "apartment", "Harbor Street, flat 4", 1'480'000, 52'000, 70, "interior.apartment.small",
             "per_owner", 20),
        prop("apt.linden.12", "apartment", "Linden Court 12", 3'200'000, 0, 75, "interior.apartment.loft", "per_owner",
             40),
        prop("house.quarry.3", "house", "3 Quarry Road", 8'900'000, 0, 80, "interior.house.medium", "per_owner", 80),
        prop("garage.orchard.b", "garage", "Orchard lock-up B", 200'000, 8'000, 60, "interior.garage.two",
             "per_owner", 0),
        prop("biz.route9.diner", "business", "Route 9 diner", 12'500'000, 0, 65, "interior.business.diner",
             "shared", 60),
    };
    // One listing is already owned by someone else, so ownership states are visible.
    properties_[1].owner = directory_.begin()->first;
}

std::string SyntheticServer::new_uuid() {
    // A version-4-shaped id from the demo's seeded generator (synthetic, not secure).
    char buf[40];
    const unsigned a = static_cast<unsigned>(rng_()), b = static_cast<unsigned>(rng_()),
                   c = static_cast<unsigned>(rng_()), d = static_cast<unsigned>(rng_());
    std::snprintf(buf, sizeof buf, "%08x-%04x-4%03x-%04x-%04x%08x", a, b & 0xffff, (b >> 16) & 0xfff,
                  0x8000 | (c & 0x3fff), (c >> 16) & 0xffff, d);
    return buf;
}

Value SyntheticServer::capabilities_json() const {
    auto slots = [](std::initializer_list<std::tuple<const char*, int, int>> list) {
        Value v = Value::object();
        for (const auto& [name, drawables, textures] : list)
            v.set(name, obj({{"max_drawable", drawables}, {"max_texture", textures}}));
        return v;
    };
    return obj({{"schema", 1},
                {"archetypes", Value::array({"base_a", "base_b"})},
                {"skin_tones", 12},
                {"eye_colors", 10},
                {"hair_styles", 16},
                {"hair_colors", 12},
                {"facial_hair_styles", 8},
                {"face_shapes", 20},
                {"face_morphs", Value::array({"nose_width", "nose_length", "brow_height", "cheek_width", "jaw_width",
                                              "chin_length", "lip_fullness", "eye_size"})},
                {"body_parameters", Value::array({"height", "build", "shoulders"})},
                {"clothing", slots({{"top", 12, 4}, {"legs", 10, 4}, {"shoes", 8, 3}, {"jacket", 6, 3}})},
                {"accessories", slots({{"hat", 6, 3}, {"glasses", 5, 2}, {"watch", 4, 2}, {"earrings", 3, 2}})},
                {"tattoo_zones", Value::array({"left_arm", "right_arm", "back", "chest"})},
                {"max_tattoos", 8},
                {"extensions", Value::array()}});
}

/// Checks an appearance against appearance.v1 and the capabilities. Returns "" when valid,
/// else the reason. Counts are exclusive upper bounds (0..n-1); max_drawable and
/// max_texture are treated the same way (docs/ui/GAMEPLAY_API_MOCKS.md lists this as an
/// assumption to confirm with SixM's server).
std::string SyntheticServer::validate_appearance(const Value& a) const {
    const Value caps = capabilities_json();
    if (!a.is_object()) return "appearance must be an object";
    static const char* keys[] = {"schema", "archetype", "skin_tone", "eye_color", "hair", "facial_hair", "face",
                                 "body", "clothing", "accessories", "tattoos", "extensions"};
    for (const auto& [k, v] : a.as_object())
        if (std::find(std::begin(keys), std::end(keys), k) == std::end(keys)) return "unknown field '" + k + "'";
    if (a.get_int("schema", -1) != 1) return "schema must be 1";
    const std::string arch = a.get_string("archetype");
    const auto& archs = caps.find("archetypes")->as_array();
    if (std::find(archs.begin(), archs.end(), Value(arch)) == archs.end()) return "unknown archetype";
    auto count = [&](const char* k) { return caps.get_int(k); };
    if (a.find("skin_tone") && !index_ok(a.find("skin_tone"), count("skin_tones"))) return "skin_tone out of range";
    if (a.find("eye_color") && !index_ok(a.find("eye_color"), count("eye_colors"))) return "eye_color out of range";
    if (const Value* h = a.find("hair")) {
        if (!h->is_object()) return "hair must be an object";
        for (const auto& [k, v] : h->as_object()) {
            const std::int64_t n = k == "style" ? count("hair_styles") : (k == "color" || k == "highlight") ? count("hair_colors") : -1;
            if (n < 0) return "unknown hair field '" + k + "'";
            if (!index_ok(&v, n)) return "hair." + k + " out of range";
        }
    }
    if (const Value* f = a.find("facial_hair")) {
        if (!f->is_object()) return "facial_hair must be an object";
        for (const auto& [k, v] : f->as_object()) {
            if (k == "style" ? !index_ok(&v, count("facial_hair_styles"))
                : k == "color" ? !index_ok(&v, count("hair_colors"))
                : k == "opacity" ? !unit_ok(&v, 0, 1)
                : true)
                return "facial_hair." + k + " is invalid";
        }
    }
    auto unit_map = [&](const Value& m, const char* names_key, const std::string& what) -> std::string {
        if (!m.is_object() || m.as_object().size() > 64) return what + " must be an object of at most 64 values";
        const auto& names = caps.find(names_key)->as_array();
        for (const auto& [k, v] : m.as_object()) {
            if (std::find(names.begin(), names.end(), Value(k)) == names.end()) return what + ": unknown '" + k + "'";
            if (!unit_ok(&v, -1, 1)) return what + "." + k + " must be between -1 and 1";
        }
        return {};
    };
    if (const Value* f = a.find("face")) {
        if (!f->is_object()) return "face must be an object";
        for (const auto& [k, v] : f->as_object()) {
            if (k == "morphs") {
                if (auto e = unit_map(v, "face_morphs", "face.morphs"); !e.empty()) return e;
            } else if (k == "shape") {
                if (!v.is_object()) return "face.shape must be an object";
                for (const auto& [sk, sv] : v.as_object()) {
                    if (sk == "mix" ? !unit_ok(&sv, 0, 1)
                        : (sk == "mother" || sk == "father") ? !index_ok(&sv, count("face_shapes"))
                        : true)
                        return "face.shape." + sk + " is invalid";
                }
            } else {
                return "unknown face field '" + k + "'";
            }
        }
    }
    if (const Value* b = a.find("body"))
        if (auto e = unit_map(*b, "body_parameters", "body"); !e.empty()) return e;
    for (const char* group : {"clothing", "accessories"}) {
        const Value* list = a.find(group);
        if (!list) continue;
        if (!list->is_array() || list->as_array().size() > 32) return std::string(group) + " must be a list of at most 32";
        const Value& slots = *caps.find(group);
        std::vector<std::string> seen;
        for (const auto& item : list->as_array()) {
            if (!item.is_object()) return std::string(group) + " items must be objects";
            for (const auto& [k, v] : item.as_object())
                if (k != "slot" && k != "drawable" && k != "texture")
                    return std::string(group) + ": unknown field '" + k + "'";
            const std::string slot = item.get_string("slot");
            const Value* limits = slots.find(slot);
            if (!limits) return std::string(group) + ": unknown slot '" + slot + "'";
            if (std::find(seen.begin(), seen.end(), slot) != seen.end())
                return std::string(group) + ": slot '" + slot + "' appears twice";
            seen.push_back(slot);
            if (!index_ok(item.find("drawable"), limits->get_int("max_drawable") + 1))
                return std::string(group) + "." + slot + ".drawable out of range";
            if (item.find("texture") && !index_ok(item.find("texture"), limits->get_int("max_texture") + 1))
                return std::string(group) + "." + slot + ".texture out of range";
        }
    }
    if (const Value* t = a.find("tattoos")) {
        if (!t->is_array() || t->as_array().size() > static_cast<std::size_t>(caps.get_int("max_tattoos")))
            return "too many tattoos";
        const auto& zones = caps.find("tattoo_zones")->as_array();
        for (const auto& item : t->as_array()) {
            if (!item.is_object() || item.as_object().size() != 3) return "tattoos need zone, collection and overlay";
            if (std::find(zones.begin(), zones.end(), Value(item.get_string("zone"))) == zones.end())
                return "unknown tattoo zone";
            if (!valid_token(item.get_string("collection")) || !valid_token(item.get_string("overlay")))
                return "tattoo collection and overlay use a-z 0-9 . _ -";
        }
    }
    if (const Value* x = a.find("extensions"))
        if (!x->is_object() || !x->as_object().empty()) return "this runtime supports no appearance extensions";
    return {};
}

Value SyntheticServer::character_json(const MockCharacter& c) const {
    return obj({{"character_id", c.id},
                {"account_id", account_id_},
                {"name", c.name},
                {"appearance", c.appearance},
                {"metadata", c.metadata.is_null() ? Value::object() : c.metadata},
                {"retired", c.retired},
                {"selected", c.id == selected_character_}});
}

MockCharacter* SyntheticServer::find_character(const std::string& id) {
    for (auto& c : characters_)
        if (c.id == id && !c.retired) return &c;
    return nullptr;
}

MockProperty* SyntheticServer::find_property(const std::string& id) {
    for (auto& p : properties_)
        if (p.id == id) return &p;
    return nullptr;
}

std::string SyntheticServer::access_level(const MockProperty& p, const std::string& character) const {
    if (character.empty()) return "none";
    if (p.owner == character) return "owner";
    if (p.tenant == character && p.rented_until > clock_s_) return "tenant";
    const auto it = p.grants.find(character);
    if (it != p.grants.end() && (it->second.expires_at == 0 || it->second.expires_at > clock_s_ * 1000))
        return it->second.level;
    return "none";
}

Value SyntheticServer::property_json(const MockProperty& p) const {
    auto pos = [](double x, double y, double z, double heading) {
        return obj({{"x", x}, {"y", y}, {"z", z}, {"heading", heading}, {"world", "demo"}});
    };
    Value owners = Value::array();
    if (!p.owner.empty()) owners.push(obj({{"character_id", p.owner}, {"role", "owner"}}));
    const bool rented = !p.tenant.empty() && p.rented_until > clock_s_;
    return obj({{"id", p.id},
                {"kind", p.kind},
                {"name", p.name},
                {"price", p.price},
                {"currency", "USD"},
                {"rent", p.rent_price ? obj({{"price", p.rent_price}, {"period_s", p.rent_period_s}}) : Value()},
                {"resale_percent", p.resale_percent},
                {"state", !p.owner.empty() ? "owned" : rented ? "rented" : "available"},
                {"owners", owners},
                {"tenant", rented ? Value(p.tenant) : Value()},
                {"rented_until", rented ? Value(p.rented_until) : Value()},
                {"interior_id", p.interior_id},
                {"instance_mode", p.instance_mode},
                {"storage_slots", p.storage_slots},
                {"entry", pos(120.5, -40.25, 21.0, 90)},
                {"exit", pos(118.0, -40.25, 21.0, 270)}});
}

bool SyntheticServer::charge(const std::string& payment, std::int64_t minor, std::string& error_code,
                             std::string& message) {
    std::int64_t& balance = payment == "cash" ? cash_ : bank_; // whole dollars in the demo wallet
    const std::int64_t dollars = (minor + 99) / 100;
    if (balance < dollars) {
        error_code = kInvalidState;
        message = "insufficient-funds: " + payment + " balance is " + money(balance * 100) + ", price is " + money(minor);
        return false;
    }
    balance -= dollars;
    return true;
}

void SyntheticServer::gameplay_event(const std::string& name, Value data) {
    data.set("v", 1);
    (void)host_.emit_script_event("gameplay." + name, data);
}

bool SyntheticServer::gameplay_call(const std::string& fn, const Value& args, Value& result, std::string& code) {
    const bool chars = fn.rfind("characters.", 0) == 0 || fn.rfind("session.", 0) == 0,
               outfits = fn.rfind("outfits.", 0) == 0 || fn.rfind("profiles.", 0) == 0,
               props = fn.rfind("property.", 0) == 0;
    if (!chars && !outfits && !props) return false;
    clock_s_ = static_cast<std::int64_t>(std::time(nullptr));
    const Value& a = map_arg(args);
    auto fail = [&](const char* c, std::string msg) {
        code = c;
        result = Value(std::move(msg));
        return true;
    };
    // Optional fields with the wrong type are refused, as the real services do.
    static const std::pair<const char*, msix::ui::json::Type> typed[] = {
        {"request_key", msix::ui::json::Type::string}, {"metadata", msix::ui::json::Type::object},
        {"filter", msix::ui::json::Type::object},      {"expires_at", msix::ui::json::Type::number},
        {"periods", msix::ui::json::Type::number},     {"payment", msix::ui::json::Type::string},
        {"name", msix::ui::json::Type::string},        {"level", msix::ui::json::Type::string}};
    for (const auto& [key, type] : typed)
        if (const Value* v = a.find(key); v && !v->is_null() && v->type() != type)
            return fail(kInvalidArgument, std::string(key) + " has the wrong type");
    // Idempotency for value-moving calls. A key is scoped to the acting character and bound
    // to the call's parameters: repeating it returns the first result without moving money
    // again; reusing it with different parameters is refused (request-reused).
    const std::string request_key = a.get_string("request_key");
    std::string key_slot, key_params;
    if (!request_key.empty()) {
        if (request_key.size() > 64) return fail(kInvalidArgument, "request_key is at most 64 characters");
        Value params = a;
        params.set("request_key", Value());
        // Scoped to the acting character: the session's for property calls (audit B002 L8).
        key_slot = (props ? selected_character_ : a.get_string("character_id")) + "|" + request_key;
        key_params = fn + "|" + msix::ui::json::serialize(params);
        if (const auto it = idempotent_.find(key_slot); it != idempotent_.end()) {
            if (it->second.get_string("params") != key_params)
                return fail(kInvalidState, "request-reused: this request_key was used for a different request");
            result = *it->second.find("result");
            return true;
        }
    }
    auto remember = [&](Value v) {
        if (!key_slot.empty()) {
            if (idempotent_.size() >= 4096) idempotent_.clear(); // bounded (a real server expires keys)
            idempotent_[key_slot] = obj({{"params", key_params}, {"result", v}});
        }
        result = std::move(v);
        return true;
    };
    auto own_character = [&](const char* key) -> MockCharacter* {
        MockCharacter* c = find_character(a.get_string(key));
        return c;
    };

    // ---- characters ---------------------------------------------------------------------
    if (fn == "characters.capabilities") return result = capabilities_json(), true;
    if (fn == "session.character") { // A007: the session's active character (the resource asks)
        const MockCharacter* active = find_character(selected_character_);
        if (!active) return fail(kPermissionDenied, "no-session: no character is active in this session");
        return result = obj({{"character_id", active->id}, {"name", active->name}}), true;
    }
    if (fn == "characters.list") {
        if (a.get_string("account_id") != account_id_) return fail(kPermissionDenied, "not your account");
        Value list = Value::array();
        for (const auto& c : characters_)
            if (!c.retired) list.push(character_json(c));
        // Bounded replies (SixM 7d3a19f): cursor and limit next to account_id; paginate checks them.
        Value paging = Value::object();
        if (const Value* c = a.find("cursor")) paging.set("cursor", *c);
        if (const Value* l = a.find("limit")) paging.set("limit", *l);
        Value page, meta;
        std::string page_code, message;
        if (!paginate(list, paging, page, meta, page_code, message)) return fail(page_code == "cursor_expired" ? "cursor_expired" : "invalid_params", message);
        return result = obj({{"account_id", account_id_}, {"characters", std::move(page)},
                             {"max_characters", static_cast<std::int64_t>(kMaxCharacters)}, {"total", *meta.find("total")},
                             {"revision", *meta.find("revision")}, {"next_cursor", *meta.find("next_cursor")}}),
               true;
    }
    if (fn == "characters.account") return result = obj({{"account_id", account_id_}}), true; // mock-only
    if (fn == "characters.find") { // A007, permission characters.lookup
        const std::string query = a.get_string("query");
        const std::int64_t limit = std::clamp<std::int64_t>(a.get_int("limit", 10), 1, 50);
        if (query.size() < 2) return fail(kInvalidArgument, "query is at least 2 bytes");
        auto lower = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        Value list = Value::array();
        std::int64_t n = 0;
        for (const auto& [id, name] : directory_)
            if (n < limit && lower(name).find(lower(query)) != std::string::npos) {
                list.push(obj({{"character_id", id}, {"name", name}}));
                ++n;
            }
        return result = list, true;
    }
    if (fn == "characters.create") {
        if (a.get_string("account_id") != account_id_) return fail(kPermissionDenied, "not your account");
        const std::string name = a.get_string("name");
        if (!valid_character_name(name))
            return fail(kInvalidArgument, "name: first and last name, letters, '-' and ''', each starting with a capital");
        const Value* app = a.find("appearance");
        if (!app) return fail(kInvalidArgument, "appearance is required");
        if (auto e = validate_appearance(*app); !e.empty()) return fail(kInvalidArgument, "appearance: " + e);
        const Value* meta = a.find("metadata");
        if (meta && (!meta->is_object() || meta->as_object().size() > 16))
            return fail(kInvalidArgument, "metadata must be an object of at most 16 members");
        std::size_t live = 0;
        for (const auto& c : characters_) {
            if (c.retired) continue;
            ++live;
            if (c.name == name) return fail(kAlreadyExists, "name-taken: another character has this name");
        }
        if (live >= kMaxCharacters) return fail(kLimitExceeded, "slot-limit: an account has at most 3 characters");
        MockCharacter c;
        c.id = new_uuid();
        c.name = name;
        c.appearance = *app;
        c.metadata = meta ? *meta : Value::object();
        characters_.push_back(c);
        gameplay_event("character.created", obj({{"account_id", account_id_}, {"character_id", c.id}, {"name", name}}));
        return result = character_json(characters_.back()), true;
    }
    if (fn == "characters.get") {
        MockCharacter* c = own_character("character_id");
        if (!c) return fail(kNotFound, "no such character");
        return result = character_json(*c), true;
    }
    if (fn == "characters.select") {
        MockCharacter* c = own_character("character_id");
        if (!c || a.get_string("account_id") != account_id_) return fail(kNotFound, "no such character on this account");
        selected_character_ = c->id;
        // The rest of the demo (jobs, HUD) reads the selected character from here.
        const auto sp = c->name.find(' ');
        character_.created = true;
        character_.first_name = c->name.substr(0, sp);
        character_.last_name = c->name.substr(sp + 1);
        gameplay_event("character.selected", obj({{"account_id", account_id_}, {"character_id", c->id}}));
        return result = character_json(*c), true;
    }
    if (fn == "characters.retire") {
        MockCharacter* c = own_character("character_id");
        if (!c || a.get_string("account_id") != account_id_) return fail(kNotFound, "no such character on this account");
        for (const auto& p : properties_)
            if (p.owner == c->id) return fail(kInvalidState, "owns-property: sell or transfer properties first");
        c->retired = true;
        if (selected_character_ == c->id) selected_character_.clear();
        gameplay_event("character.retired", obj({{"account_id", account_id_}, {"character_id", c->id}}));
        return result = obj({{"retired", true}}), true;
    }
    if (fn == "characters.set_appearance") {
        MockCharacter* c = own_character("character_id");
        if (!c) return fail(kNotFound, "no such character");
        // A007: acting calls need the character active in the session (select it first).
        if (c->id != selected_character_) return fail(kPermissionDenied, "no-session: character " + c->id + " is not active in a session");
        const Value* app = a.find("appearance");
        if (!app) return fail(kInvalidArgument, "appearance is required");
        if (auto e = validate_appearance(*app); !e.empty()) return fail(kInvalidArgument, "appearance: " + e);
        c->appearance = *app;
        gameplay_event("character.appearance_changed", obj({{"character_id", c->id}}));
        return result = character_json(*c), true;
    }

    // ---- outfits (A006) and appearance profiles (mock-only) --------------------------------
    // outfits.*:  {clothing?, accessories?}; applying one replaces those and keeps the rest.
    // profiles.*: a whole appearance. NOT part of A006 (a future schema change there); the
    //             demo offers it to show saved appearance profiles, clearly labelled as such.
    if (outfits) {
        const bool profile = fn.rfind("profiles.", 0) == 0;
        const std::string op = fn.substr(fn.find('.') + 1);
        MockCharacter* c = own_character("character_id");
        if (!c) return fail(kNotFound, "no such character");
        // Changes act as the character (A007: session-gated); reading the list is not.
        if (op != "list" && c->id != selected_character_)
            return fail(kPermissionDenied, "no-session: character " + c->id + " is not active in a session");
        auto& store = profile ? c->profiles : c->outfits;
        const char* what = profile ? "profile" : "outfit";
        const std::string name = a.get_string("name");
        if (op == "list") {
            Value list = Value::array();
            for (const auto& [n, o] : store) list.push(obj({{"name", n}, {what, o}}));
            return result = list, true;
        }
        if (name.empty() || name.size() > 32) return fail(kInvalidArgument, "name is 1 to 32 characters");
        if (op == "save") {
            const Value* o = a.find(what);
            if (!o || !o->is_object()) return fail(kInvalidArgument, std::string(what) + " must be an object");
            Value check = c->appearance;
            if (profile) {
                check = *o;
            } else {
                for (const auto& [k, v] : o->as_object()) {
                    if (k != "clothing" && k != "accessories")
                        return fail(kInvalidArgument, "outfit: only clothing and accessories, not '" + k + "'");
                    check.set(k, v);
                }
            }
            if (auto e = validate_appearance(check); !e.empty()) return fail(kInvalidArgument, std::string(what) + ": " + e);
            if (!store.count(name) && store.size() >= kMaxOutfits)
                return fail(kLimitExceeded, std::string(what) + "-limit: at most 8 saved");
            store[name] = *o;
            return result = obj({{"name", name}, {"saved", true}}), true;
        }
        const auto it = store.find(name);
        if (it == store.end()) return fail(kNotFound, std::string("no ") + what + " named '" + name + "'");
        if (op == "delete") {
            store.erase(it);
            return result = obj({{"deleted", true}}), true;
        }
        if (op == "apply") {
            Value next = c->appearance;
            if (profile) {
                next = it->second;
            } else {
                next.set("clothing", Value::array());
                next.set("accessories", Value::array());
                for (const auto& [k, v] : it->second.as_object()) next.set(k, v);
            }
            if (auto e = validate_appearance(next); !e.empty())
                return fail(kInvalidState, std::string(what) + " no longer valid: " + e);
            c->appearance = next;
            gameplay_event("character.appearance_changed", obj({{"character_id", c->id}}));
            return result = character_json(*c), true;
        }
        return fail(kNotFound, "no such function");
    }

    // ---- properties ------------------------------------------------------------------------
    if (fn == "property.list") {
        const Value* filter = a.find("filter");
        const std::string kind = filter ? filter->get_string("kind") : "", state = filter ? filter->get_string("state") : "";
        Value list = Value::array();
        for (const auto& p : properties_) {
            Value j = property_json(p);
            if (!kind.empty() && p.kind != kind) continue;
            if (!state.empty() && j.get_string("state") != state) continue;
            list.push(std::move(j));
        }
        return result = list, true;
    }
    if (fn == "property.get") {
        const MockProperty* p = find_property(a.get_string("property_id"));
        if (!p) return fail(kNotFound, "no such property");
        return result = property_json(*p), true;
    }
    MockProperty* p = find_property(a.get_string("property_id"));
    if (!p) return fail(kNotFound, "no such property");
    if (fn == "property.can_enter") {
        const std::string level = access_level(*p, a.get_string("character_id"));
        return result = obj({{"allowed", level_rank(level) > 0}, {"level", level}}), true;
    }
    // Actions act for the session's active character (A007: character actions are
    // session-gated). A page may name that character, but no other: a page cannot act for
    // someone else, whatever ids it sends.
    const MockCharacter* active = find_character(selected_character_);
    if (!active) return fail(kPermissionDenied, "no-session: no character is active in this session");
    if (const std::string given = a.get_string("character_id"); !given.empty() && given != active->id)
        return fail(kPermissionDenied, "not-session-character: a page acts only for its session's character");
    const std::string actor_id = active->id;
    MockCharacter* c = find_character(actor_id);
    if (fn == "property.access_list") { // A007: managers and above see the grants
        if (level_rank(access_level(*p, actor_id)) < level_rank("manager"))
            return fail(kPermissionDenied, "not-manager: only managers and above see the access list");
        Value list = Value::array();
        for (const auto& [id, g] : p->grants) {
            const auto name = directory_.count(id) ? directory_.at(id) : id;
            list.push(obj({{"character_id", id}, {"name", name}, {"level", g.level}, {"granted_by", g.granted_by},
                           {"expires_at", g.expires_at ? Value(g.expires_at) : Value()}}));
        }
        return result = list, true;
    }
    if (fn == "property.purchase") {
        const std::string payment = a.get_string("payment");
        if (payment != "cash" && payment != "bank") return fail(kInvalidArgument, "payment is cash or bank");
        if (!p->owner.empty() || (!p->tenant.empty() && p->rented_until > clock_s_))
            return fail(kInvalidState, "not-available: this property is not for sale");
        if (p->price <= 0) return fail(kInvalidState, "not-for-sale");
        std::string msg;
        if (!charge(payment, p->price, code, msg)) return result = Value(msg), true;
        p->owner = c->id;
        p->paid = p->price;
        p->grants.clear();
        record("purchase", p->price / 100, p->name);
        wallet_changed();
        gameplay_event("economy.transaction", obj({{"character_id", c->id}, {"kind", "property_purchase"},
                                                   {"amount", -p->price}, {"currency", "USD"}, {"account", payment}}));
        gameplay_event("property.purchased", obj({{"property_id", p->id}, {"character_id", c->id}, {"price", p->price},
                                                  {"currency", "USD"}}));
        notify("success", "Property purchased", p->name + " is yours.");
        return remember(obj({{"property", property_json(*p)}, {"wallet", wallet()}}));
    }
    if (fn == "property.rent") {
        const std::string payment = a.get_string("payment", "bank");
        const std::int64_t periods = a.get_int("periods", 0);
        if (payment != "cash" && payment != "bank") return fail(kInvalidArgument, "payment is cash or bank");
        if (periods < 1 || periods > 52) return fail(kInvalidArgument, "periods is 1 to 52");
        if (p->rent_price <= 0) return fail(kInvalidState, "not-for-rent");
        if (!p->owner.empty()) return fail(kInvalidState, "not-available: this property is owned");
        if (!p->tenant.empty() && p->rented_until > clock_s_ && p->tenant != c->id)
            return fail(kInvalidState, "not-available: rented by someone else");
        std::string msg;
        if (!charge(payment, p->rent_price * periods, code, msg)) return result = Value(msg), true;
        const std::int64_t from = (p->tenant == c->id && p->rented_until > clock_s_) ? p->rented_until : clock_s_;
        p->tenant = c->id;
        p->rented_until = from + periods * p->rent_period_s;
        record("purchase", p->rent_price * periods / 100, "Rent: " + p->name);
        wallet_changed();
        gameplay_event("property.rented", obj({{"property_id", p->id}, {"character_id", c->id},
                                               {"until", p->rented_until}}));
        return remember(obj({{"property", property_json(*p)}, {"wallet", wallet()}}));
    }
    if (fn == "property.sell") {
        if (p->owner != c->id) return fail(kPermissionDenied, "not-owner: only the owner can sell");
        // The market pays resale_percent of what the owner paid, never more than the current
        // price, into the seller's bank account (A006).
        const std::int64_t refund = std::min(p->paid, p->price) * p->resale_percent / 100;
        p->owner.clear();
        p->paid = 0;
        p->grants.clear();
        bank_ += refund / 100;
        record("deposit", refund / 100, "Sold: " + p->name);
        wallet_changed();
        gameplay_event("economy.transaction", obj({{"character_id", c->id}, {"kind", "property_sale"},
                                                   {"amount", refund}, {"currency", "USD"}, {"account", "bank"}}));
        gameplay_event("property.sold", obj({{"property_id", p->id}, {"character_id", c->id}, {"refund", refund},
                                             {"currency", "USD"}}));
        return remember(obj({{"refund", refund}, {"currency", "USD"}, {"wallet", wallet()}}));
    }
    if (fn == "property.grant_access" || fn == "property.revoke_access") {
        const std::string target = a.get_string("target_id");
        if (!directory_.count(target) && !find_character(target)) return fail(kNotFound, "no such character");
        if (target == actor_id) return fail(kInvalidArgument, "cannot change your own access");
        const int actor = level_rank(access_level(*p, actor_id));
        if (fn == "property.grant_access") {
            const std::string level = a.get_string("level");
            if (level != "guest" && level != "resident" && level != "manager")
                return fail(kInvalidArgument, "level is guest, resident or manager");
            const int need = level == "manager" ? level_rank("tenant") : level_rank("manager");
            if (actor < need) return fail(kPermissionDenied, "insufficient-access: you cannot grant " + level);
            const Value* exp = a.find("expires_at");
            std::int64_t expires = 0;
            if (exp && !exp->is_null()) {
                if (!exp->is_integer() || exp->as_int() <= clock_s_ * 1000)
                    return fail(kInvalidArgument, "expires_at (Unix ms) must be in the future");
                expires = exp->as_int();
            }
            p->grants[target] = MockGrant{level, expires, actor_id};
            gameplay_event("property.access_changed", obj({{"property_id", p->id}, {"target_id", target},
                                                           {"level", level}, {"character_id", actor_id}}));
            return result = obj({{"target_id", target}, {"level", level}}), true;
        }
        const auto it = p->grants.find(target);
        if (it == p->grants.end()) return fail(kNotFound, "that character has no grant here");
        const int need = it->second.level == "manager" ? level_rank("tenant") : level_rank("manager");
        if (actor < need) return fail(kPermissionDenied, "insufficient-access: you cannot revoke " + it->second.level);
        p->grants.erase(it);
        gameplay_event("property.access_changed", obj({{"property_id", p->id}, {"target_id", target},
                                                       {"level", "none"}, {"character_id", actor_id}}));
        return result = obj({{"target_id", target}, {"level", "none"}}), true;
    }
    return fail(kNotFound, "no such function");
}

} // namespace demo
