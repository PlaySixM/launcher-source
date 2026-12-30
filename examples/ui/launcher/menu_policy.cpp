#include "menu_policy.hpp"
#include "graphics.hpp"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>

namespace sixm_launcher {
namespace fs = std::filesystem;
using msix::ui::json::Value;

namespace {
constexpr std::array<const char*, kMenuFeatures.size()> kFeatureLabels = {
    "Teleport", "Vehicle spawning", "Vehicle tools", "God mode", "Never wanted", "Weapons", "Noclip and movement",
    "Freecam", "Sandbox", "Visuals", "Player list", "Spectate", "Appearance"};
constexpr std::size_t npos = std::string::npos;

std::size_t feature_index(std::string_view name) {
    for (std::size_t i = 0; i < kMenuFeatures.size(); ++i)
        if (name == kMenuFeatures[i]) return i;
    return npos;
}
const char* mode_name(MenuMode m) { return m == MenuMode::roles ? "roles" : m == MenuMode::off ? "off" : "everyone"; }
std::optional<MenuMode> mode_from(std::string_view s) {
    if (s == "everyone") return MenuMode::everyone;
    if (s == "roles") return MenuMode::roles;
    if (s == "off") return MenuMode::off;
    return std::nullopt;
}
bool same_roles(std::vector<std::string> a, std::vector<std::string> b) {
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}
bool same_feature(const MenuFeature& a, const MenuFeature& b) {
    return a.rule == b.rule && (a.rule != FeatureRule::roles || same_roles(a.roles, b.roles));
}
// What the server sees; roles only count in roles mode.
bool same_policy(const MenuPolicy& a, const MenuPolicy& b) {
    if (a.mode != b.mode || (a.mode == MenuMode::roles && !same_roles(a.roles, b.roles))) return false;
    for (std::size_t i = 0; i < a.features.size(); ++i)
        if (!same_feature(a.features[i], b.features[i])) return false;
    return true;
}
// Adds a validated role list (deduplicated, order kept).
bool take_roles(const std::vector<std::string>& in, std::vector<std::string>& out, std::string& error) {
    out.clear();
    for (const auto& r : in) {
        if (!valid_menu_role(r))
            return error = "\"" + r.substr(0, 40) + "\" is not a role name: use 1-32 lower-case letters, digits, _ or -.", false;
        if (std::find(out.begin(), out.end(), r) == out.end()) out.push_back(r);
    }
    if (out.size() > kMaxMenuRoles) return error = "A mod menu rule can name at most 32 roles.", false;
    return true;
}
std::string toml_roles(const std::vector<std::string>& roles) {
    std::string s = "[";
    for (std::size_t i = 0; i < roles.size(); ++i) s += (i ? ", \"" : "\"") + roles[i] + "\"";
    return s + "]";
}
std::string toml_feature(const MenuFeature& f) {
    return f.rule == FeatureRule::deny ? "false" : f.rule == FeatureRule::roles ? toml_roles(f.roles) : "true";
}

// ---- a line-preserving view of a TOML document ----------------------------------------------------------------
struct Doc {
    std::string bom, nl = "\n";
    bool final_nl = false;
    std::vector<std::string> lines;
};
Doc split(std::string_view text) {
    Doc d;
    if (text.substr(0, 3) == "\xEF\xBB\xBF") d.bom = "\xEF\xBB\xBF", text.remove_prefix(3);
    if (text.find("\r\n") != npos) d.nl = "\r\n";
    if (text.empty()) return d;
    d.final_nl = text.back() == '\n';
    std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == npos) end = text.size();
        std::string line(text.substr(start, end - start));
        if (!line.empty() && line.back() == '\r') line.pop_back();
        d.lines.push_back(std::move(line));
        start = end + 1;
    }
    return d;
}

enum class Kind { blank, comment, header, array_header, keyval };
struct Stmt {
    Kind kind = Kind::blank;
    std::size_t first = 0, last = 0;  // lines
    std::vector<std::string> path;     // header: the table; keyval: the key (relative to its table)
    std::size_t table = npos;          // keyval: index of the header statement it belongs to (npos: root)
    std::string value;                 // keyval: the value without comments
    std::size_t value_end = npos;      // keyval on one line: where the value ends (trailing comment kept from here)
};

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
// A dotted key ("a", "a.b", "\"a\".b"): its parts without quotes.
bool parse_key(std::string_view text, std::vector<std::string>& out) {
    out.clear();
    std::size_t i = 0;
    for (;;) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
        if (i >= text.size()) return false;
        std::string part;
        if (text[i] == '"' || text[i] == '\'') {
            const char q = text[i++];
            for (; i < text.size() && text[i] != q; ++i) {
                if (q == '"' && text[i] == '\\') {
                    if (i + 1 >= text.size()) return false;
                    part += text[++i];
                } else part += text[i];
            }
            if (i >= text.size()) return false;
            ++i;
        } else {
            while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '_' || text[i] == '-')) part += text[i++];
            if (part.empty()) return false;
        }
        out.push_back(std::move(part));
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
        if (i >= text.size()) return true;
        if (text[i] != '.') return false;
        ++i;
    }
}

// Splits the lines into statements; values may span lines (arrays, multi-line strings).
bool parse_doc(const Doc& d, std::vector<Stmt>& out, std::string& error) {
    const auto bad = [&](std::size_t line, const char* what) {
        return error = std::string("gameplay.toml line ") + std::to_string(line + 1) + ": " + what + ".", false;
    };
    std::size_t table = npos;
    for (std::size_t i = 0; i < d.lines.size(); ++i) {
        const std::string& line = d.lines[i];
        const auto t = trim(line);
        Stmt s;
        s.first = s.last = i;
        if (t.empty()) { out.push_back(s); continue; }
        if (t.front() == '#') { s.kind = Kind::comment; out.push_back(s); continue; }
        if (t.front() == '[') {
            const bool array = t.size() > 1 && t[1] == '[';
            std::size_t j = array ? 2 : 1, close = npos;
            for (char q = 0; j < t.size(); ++j) {
                if (q) { if (t[j] == q) q = 0; else if (q == '"' && t[j] == '\\') ++j; continue; }
                if (t[j] == '"' || t[j] == '\'') q = t[j];
                else if (t[j] == ']') { close = j; break; }
            }
            if (close == npos || (array && (close + 1 >= t.size() || t[close + 1] != ']'))) return bad(i, "unclosed table header");
            const auto rest = trim(t.substr(close + (array ? 2 : 1)));
            if (!rest.empty() && rest.front() != '#') return bad(i, "text after a table header");
            if (!parse_key(t.substr(array ? 2 : 1, close - (array ? 2 : 1)), s.path)) return bad(i, "unreadable table name");
            s.kind = array ? Kind::array_header : Kind::header;
            table = out.size();
            out.push_back(std::move(s));
            continue;
        }
        // key = value
        std::size_t eq = npos;
        for (std::size_t j = 0; j < line.size() && eq == npos; ++j) {
            if (line[j] == '"' || line[j] == '\'') {
                const char q = line[j];
                for (++j; j < line.size() && line[j] != q; ++j)
                    if (q == '"' && line[j] == '\\') ++j;
            } else if (line[j] == '=') eq = j;
            else if (line[j] == '#') break;
        }
        if (eq == npos || !parse_key(std::string_view(line).substr(0, eq), s.path)) return bad(i, "expected key = value");
        s.kind = Kind::keyval;
        s.table = table;
        enum { none, basic, literal, ml_basic, ml_literal } mode = none;
        int depth = 0;
        std::size_t li = i, j = eq + 1, comment = npos;
        for (;;) {
            const std::string& l = d.lines[li];
            if (j >= l.size()) {
                if (mode == basic || mode == literal) return bad(li, "unterminated string");
                if (mode == none && depth <= 0) break;
                if (++li >= d.lines.size()) return bad(i, "value is not closed");
                s.value += '\n';
                j = 0;
                continue;
            }
            const char c = l[j];
            const auto at = [&](const char* three) { return l.compare(j, 3, three) == 0; };
            if (mode == none) {
                if (c == '#') { if (li == i) comment = j; j = l.size(); continue; }
                if (at("\"\"\"")) { mode = ml_basic; s.value += "\"\"\""; j += 3; continue; }
                if (at("'''")) { mode = ml_literal; s.value += "'''"; j += 3; continue; }
                if (c == '"') mode = basic;
                else if (c == '\'') mode = literal;
                else if (c == '[' || c == '{') ++depth;
                else if (c == ']' || c == '}') --depth;
            } else if ((mode == basic || mode == ml_basic) && c == '\\' && j + 1 < l.size()) {
                s.value += c;
                s.value += l[++j];
                ++j;
                continue;
            } else if (mode == basic && c == '"') mode = none;
            else if (mode == literal && c == '\'') mode = none;
            else if (mode == ml_basic && at("\"\"\"")) { mode = none; s.value += "\"\"\""; j += 3; continue; }
            else if (mode == ml_literal && at("'''")) { mode = none; s.value += "'''"; j += 3; continue; }
            s.value += c;
            ++j;
        }
        s.last = li;
        if (li == i) {
            const auto end = comment == npos ? line.size() : comment;
            std::size_t v = end;
            while (v > eq + 1 && (line[v - 1] == ' ' || line[v - 1] == '\t')) --v;
            s.value_end = v;
        }
        out.push_back(std::move(s));
        i = li;
    }
    return true;
}

// The values a menu key may hold: a string, a boolean or an array of strings.
struct MValue {
    enum { string, boolean, array } kind = string;
    std::string s;
    bool b = false;
    std::vector<std::string> a;
};
bool parse_mvalue(std::string_view v, MValue& out) {
    std::size_t i = 0;
    const auto ws = [&] { while (i < v.size() && (v[i] == ' ' || v[i] == '\t' || v[i] == '\n' || v[i] == '\r')) ++i; };
    const auto str = [&](std::string& s) {
        if (i >= v.size() || (v[i] != '"' && v[i] != '\'')) return false;
        if (v.compare(i, 3, "\"\"\"") == 0 || v.compare(i, 3, "'''") == 0) return false;
        const char q = v[i++];
        for (; i < v.size() && v[i] != q; ++i) {
            if (v[i] == '\n') return false;
            if (q == '"' && v[i] == '\\') {
                if (i + 1 >= v.size() || (v[i + 1] != '"' && v[i + 1] != '\\')) return false;
                ++i;
            }
            s += v[i];
        }
        if (i >= v.size()) return false;
        ++i;
        return true;
    };
    ws();
    if (v.substr(i, 4) == "true") { out.kind = MValue::boolean; out.b = true; i += 4; }
    else if (v.substr(i, 5) == "false") { out.kind = MValue::boolean; out.b = false; i += 5; }
    else if (i < v.size() && v[i] == '[') {
        out.kind = MValue::array;
        ++i;
        for (;;) {
            ws();
            if (i < v.size() && v[i] == ']') { ++i; break; }
            std::string s;
            if (!str(s)) return false;
            out.a.push_back(std::move(s));
            ws();
            if (i < v.size() && v[i] == ',') { ++i; continue; }
            if (i < v.size() && v[i] == ']') { ++i; break; }
            return false;
        }
    } else if (!str(out.s)) return false;
    ws();
    return i == v.size();
}

// Where the menu lives in a parsed document.
struct Layout {
    std::size_t menu = npos, features = npos;       // header statements
    std::map<std::string, std::size_t> menu_keys;   // mode, roles
    std::map<std::string, std::size_t> feature_keys; // every key of [menu.features]
};
bool locate(const std::vector<Stmt>& st, Layout& lay, std::string& error) {
    const auto refuse = [&](const Stmt& s) {
        return error = "gameplay.toml line " + std::to_string(s.first + 1) +
                       " sets the mod menu in a form the launcher can't edit. Use [menu] and [menu.features] tables, or edit the file by hand.", false;
    };
    for (std::size_t k = 0; k < st.size(); ++k) {
        const Stmt& s = st[k];
        if (s.kind == Kind::header || s.kind == Kind::array_header) {
            if (s.path.empty() || s.path[0] != "menu") continue;
            if (s.kind == Kind::array_header) return refuse(s);
            if (s.path.size() == 1) { if (lay.menu != npos) return refuse(s); lay.menu = k; }
            else if (s.path[1] == "features") {
                if (s.path.size() > 2 || lay.features != npos) return refuse(s);
                lay.features = k;
            }
            continue; // another [menu.*] table: not the launcher's
        }
        if (s.kind != Kind::keyval) continue;
        const auto* table = s.table == npos ? nullptr : &st[s.table].path;
        if (!table) { if (s.path[0] == "menu") return refuse(s); continue; }
        if (s.table == lay.menu) {
            if (s.path[0] == "features") return refuse(s);
            if (s.path.size() == 1 && (s.path[0] == "mode" || s.path[0] == "roles")) {
                if (lay.menu_keys.count(s.path[0])) return refuse(s);
                lay.menu_keys[s.path[0]] = k;
            }
        } else if (s.table == lay.features) {
            if (s.path.size() != 1 || lay.feature_keys.count(s.path[0])) return refuse(s);
            lay.feature_keys[s.path[0]] = k;
        }
    }
    return true;
}
bool feature_value(const MValue& v, MenuFeature& f, std::string& error) {
    if (v.kind == MValue::boolean) f.rule = v.b ? FeatureRule::allow : FeatureRule::deny;
    else if (v.kind == MValue::string && (v.s == "allow" || v.s == "deny")) f.rule = v.s == "allow" ? FeatureRule::allow : FeatureRule::deny;
    else if (v.kind == MValue::array) { f.rule = FeatureRule::roles; return take_roles(v.a, f.roles, error); }
    else return error = "use true, false, \"allow\", \"deny\" or a list of roles", false;
    return true;
}
std::optional<MenuPolicy> policy_of(const std::vector<Stmt>& st, const Layout& lay, std::string& error) {
    MenuPolicy p;
    const auto value = [&](std::size_t k, MValue& v, const std::string& name) {
        if (parse_mvalue(st[k].value, v)) return true;
        return error = "gameplay.toml line " + std::to_string(st[k].first + 1) + ": unsupported value for menu " + name + ".", false;
    };
    for (const auto& [name, k] : lay.menu_keys) {
        MValue v;
        if (!value(k, v, name)) return std::nullopt;
        const auto line = "gameplay.toml line " + std::to_string(st[k].first + 1) + ": ";
        if (name == "mode") {
            const auto m = v.kind == MValue::string ? mode_from(v.s) : std::nullopt;
            if (!m) return error = line + "menu mode must be \"everyone\", \"roles\" or \"off\".", std::nullopt;
            p.mode = *m;
        } else {
            if (v.kind != MValue::array) return error = line + "menu roles must be a list of role names.", std::nullopt;
            if (!take_roles(v.a, p.roles, error)) return error = line + error, std::nullopt;
        }
    }
    for (const auto& [name, k] : lay.feature_keys) {
        const auto i = feature_index(name);
        if (i == npos) continue; // a feature this launcher doesn't know: kept as written
        MValue v;
        if (!value(k, v, name)) return std::nullopt;
        if (!feature_value(v, p.features[i], error))
            return error = "gameplay.toml line " + std::to_string(st[k].first + 1) + ": menu feature " + name + ": " + error + ".", std::nullopt;
    }
    return p;
}

bool read_file(const fs::path& file, std::string& text, std::string& error) {
    std::string name; // gameplay.toml or menu-policy.json
    for (const wchar_t c : file.filename().wstring()) name += static_cast<char>(c < 128 ? c : '?');
    for (const auto& p : {file.parent_path(), file}) {
        const DWORD a = GetFileAttributesW(p.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT))
            return error = "Linked files are not supported in a managed world.", false;
    }
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size > 1024 * 1024) return error = "Could not read " + name + ".", false;
    std::ifstream in(file, std::ios::binary);
    text.assign(std::istreambuf_iterator<char>(in), {});
    if (!in && !in.eof()) return error = "Could not read " + name + ".", false;
    return true;
}
fs::path gameplay_file(const fs::path& world) { return world / L"data" / L"gameplay.toml"; }
fs::path pending_file(const fs::path& world) { return world / L"menu-policy.json"; }
bool present(const fs::path& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
std::optional<MenuPolicy> read_pending(const fs::path& world, std::string& error) {
    std::string text;
    if (!read_file(pending_file(world), text, error)) return std::nullopt;
    auto parsed = msix::ui::json::parse(text);
    if (!parsed) return error = "The saved mod menu settings are damaged. Choose them again.", std::nullopt;
    return menu_policy_from_json(parsed.value(), error);
}
bool write_into_gameplay(const fs::path& world, const MenuPolicy& policy, std::string& error) {
    std::string text;
    if (!read_file(gameplay_file(world), text, error)) return false;
    auto updated = write_menu_policy(text, policy, error);
    if (!updated) return false;
    return *updated == text || gfx::atomic_write(gameplay_file(world), *updated, error);
}
} // namespace

bool MenuPolicy::is_default() const { return same_policy(*this, MenuPolicy{}); }

bool valid_menu_role(std::string_view name) {
    if (name.empty() || name.size() > 32) return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
}

std::optional<MenuPolicy> menu_policy_from_json(const Value& value, std::string& error) {
    if (!value.is_object()) return error = "Invalid mod menu settings.", std::nullopt;
    const auto strings = [&](const Value* v, std::vector<std::string>& out) {
        out.clear();
        if (!v) return true;
        if (!v->is_array()) return error = "Invalid mod menu roles.", false;
        for (const auto& r : v->as_array()) {
            if (!r.is_string()) return error = "Invalid mod menu roles.", false;
            out.push_back(r.as_string());
        }
        return true;
    };
    MenuPolicy p;
    const auto mode = mode_from(value.get_string("mode", "everyone"));
    if (!mode) return error = "Unknown mod menu mode.", std::nullopt;
    p.mode = *mode;
    std::vector<std::string> roles;
    if (!strings(value.find("roles"), roles) || !take_roles(roles, p.roles, error)) return std::nullopt;
    if (p.mode == MenuMode::roles && p.roles.empty())
        return error = "Choose at least one role that can open the mod menu, or turn the menu off.", std::nullopt;
    if (const auto* features = value.find("features")) {
        if (!features->is_object()) return error = "Invalid mod menu features.", std::nullopt;
        for (const auto& [name, f] : features->as_object()) {
            const auto i = feature_index(name);
            if (i == npos) return error = "Unknown mod menu feature: " + name.substr(0, 40) + ".", std::nullopt;
            if (!f.is_object() && !f.is_bool()) return error = "Invalid mod menu features.", std::nullopt;
            const auto rule = f.is_bool() ? (f.as_bool() ? "allow" : "deny") : f.get_string("rule", "allow");
            auto& out = p.features[i];
            if (rule == "allow") out.rule = FeatureRule::allow;
            else if (rule == "deny") out.rule = FeatureRule::deny;
            else if (rule == "roles") {
                out.rule = FeatureRule::roles;
                if (!strings(f.find("roles"), roles) || !take_roles(roles, out.roles, error)) return std::nullopt;
                if (out.roles.empty())
                    return error = std::string("Choose at least one role for ") + kFeatureLabels[i] + ", or set it to Off.", std::nullopt;
            } else return error = "Unknown mod menu rule.", std::nullopt;
        }
    }
    return p;
}

Value menu_policy_to_json(const MenuPolicy& p) {
    const auto list = [](const std::vector<std::string>& v) {
        Value a = Value::array();
        for (const auto& s : v) a.push(s);
        return a;
    };
    Value features = Value::object();
    for (std::size_t i = 0; i < kMenuFeatures.size(); ++i) {
        const auto& f = p.features[i];
        Value item = Value::object({{"rule", f.rule == FeatureRule::deny ? "deny" : f.rule == FeatureRule::roles ? "roles" : "allow"}});
        if (f.rule == FeatureRule::roles) item.set("roles", list(f.roles));
        features.set(kMenuFeatures[i], std::move(item));
    }
    return Value::object({{"mode", mode_name(p.mode)}, {"roles", list(p.roles)}, {"features", std::move(features)}});
}

std::optional<MenuPolicy> read_menu_policy(std::string_view toml, std::string& error) {
    const Doc d = split(toml);
    std::vector<Stmt> st;
    Layout lay;
    if (!parse_doc(d, st, error) || !locate(st, lay, error)) return std::nullopt;
    return policy_of(st, lay, error);
}

std::optional<std::string> write_menu_policy(std::string_view toml, const MenuPolicy& policy, std::string& error) {
    Doc d = split(toml);
    std::vector<Stmt> st;
    Layout lay;
    if (!parse_doc(d, st, error) || !locate(st, lay, error)) return std::nullopt;
    const auto current = policy_of(st, lay, error);
    if (!current) return std::nullopt;
    if (same_policy(*current, policy)) return std::string(toml); // already says this: untouched

    // The keys the server needs to see; any other managed key goes.
    std::vector<std::pair<std::string, std::string>> want_menu, want_features;
    if (policy.mode != MenuMode::everyone) want_menu.emplace_back("mode", std::string("\"") + mode_name(policy.mode) + "\"");
    if (policy.mode == MenuMode::roles) want_menu.emplace_back("roles", toml_roles(policy.roles));
    for (std::size_t i = 0; i < kMenuFeatures.size(); ++i)
        if (policy.features[i].rule != FeatureRule::allow) want_features.emplace_back(kMenuFeatures[i], toml_feature(policy.features[i]));

    const std::size_t n = d.lines.size();
    std::vector<bool> drop(n, false);
    std::vector<std::optional<std::string>> replace(n);
    std::vector<std::vector<std::string>> before(n + 1); // lines inserted before line i (n: at the end)

    // Existing keys: keep when they already mean the wanted value, otherwise rewrite or remove.
    const auto settle = [&](const std::map<std::string, std::size_t>& keys, std::vector<std::pair<std::string, std::string>>& want,
                            const auto& same) {
        for (const auto& [name, k] : keys) {
            const Stmt& s = st[k];
            const auto w = std::find_if(want.begin(), want.end(), [&](const auto& x) { return x.first == name; });
            if (w == want.end()) { // the wanted value is the default: an explicit default stays, anything else goes
                if ((&keys == &lay.menu_keys || feature_index(name) != npos) && !same(name, s))
                    for (auto l = s.first; l <= s.last; ++l) drop[l] = true;
                continue;
            }
            if (!same(name, s)) {
                const std::string& line = d.lines[s.first];
                const auto indent = line.substr(0, line.find_first_not_of(" \t"));
                const auto eq = line.find('=');
                auto key = std::string(trim(std::string_view(line).substr(0, eq)));
                std::string text = indent + key + " = " + w->second;
                if (s.first == s.last && s.value_end != npos) text += line.substr(s.value_end); // the comment after the value
                replace[s.first] = text;
                for (auto l = s.first + 1; l <= s.last; ++l) drop[l] = true;
            }
            want.erase(w);
        }
    };
    settle(lay.menu_keys, want_menu, [&](const std::string& name, const Stmt& s) {
        MValue v;
        parse_mvalue(s.value, v);
        if (name == "mode") return v.s == mode_name(policy.mode);
        return policy.mode == MenuMode::roles && same_roles(v.a, policy.roles); // roles only count in roles mode
    });
    settle(lay.feature_keys, want_features, [&](const std::string& name, const Stmt& s) {
        MValue v;
        MenuFeature f;
        std::string ignored;
        return parse_mvalue(s.value, v) && feature_value(v, f, ignored) && same_feature(f, policy.features[feature_index(name)]);
    });

    // Table extents: a table ends where the next header (and the comments right above it) begin.
    const auto is_comment = [&](std::size_t line) { auto t = trim(d.lines[line]); return !t.empty() && t.front() == '#'; };
    const auto is_blank = [&](std::size_t line) { return trim(d.lines[line]).empty(); };
    std::vector<bool> trivia(n, false); // blank and comment lines outside values
    for (const auto& s : st)
        if (s.kind == Kind::blank || s.kind == Kind::comment) trivia[s.first] = true;
    const auto attached = [&](std::size_t line, std::size_t floor) { // start of the comment block right above line
        while (line > floor && trivia[line - 1] && is_comment(line - 1)) --line;
        return line;
    };
    const auto table_end = [&](std::size_t header) {
        for (std::size_t k = header + 1; k < st.size(); ++k)
            if (st[k].kind == Kind::header || st[k].kind == Kind::array_header) return attached(st[k].first, st[header].first + 1);
        return n;
    };
    const auto last_key_end = [&](std::size_t header) {
        std::size_t end = st[header].first;
        for (std::size_t k = header + 1; k < st.size() && st[k].kind != Kind::header && st[k].kind != Kind::array_header; ++k)
            if (st[k].kind == Kind::keyval) end = st[k].last;
        return end;
    };
    const auto lines_of = [](const char* header, const std::vector<std::pair<std::string, std::string>>& keys) {
        std::vector<std::string> out;
        if (header) out.push_back(header);
        for (const auto& [k, v] : keys) out.push_back(k + " = " + v);
        return out;
    };
    // A new table block: separated from its neighbours by one blank line.
    const auto block = [&](std::size_t at, std::vector<std::string> lines) {
        if (at > 0 && !is_blank(at - 1)) lines.insert(lines.begin(), "");
        if (at < n && !is_blank(at)) lines.push_back("");
        auto& slot = before[at];
        slot.insert(slot.end(), lines.begin(), lines.end());
    };

    if (!want_menu.empty()) {
        if (lay.menu != npos) {
            const auto at = last_key_end(lay.menu) + 1;
            for (auto& l : lines_of(nullptr, want_menu)) before[at].push_back(l);
        } else {
            const auto at = lay.features != npos ? attached(st[lay.features].first, 0) : n;
            block(at, lines_of("[menu]", want_menu));
        }
    }
    if (!want_features.empty()) {
        if (lay.features != npos) {
            const auto at = last_key_end(lay.features) + 1;
            for (auto& l : lines_of(nullptr, want_features)) before[at].push_back(l);
        } else {
            block(lay.menu != npos ? table_end(lay.menu) : n, lines_of("[menu.features]", want_features));
        }
    }

    // A menu table left without keys goes, with its comments, unless it had none to begin with.
    const auto remove_if_emptied = [&](std::size_t header, bool adding) {
        if (header == npos || adding) return;
        bool had = false, has = false;
        for (std::size_t k = header + 1; k < st.size() && st[k].kind != Kind::header && st[k].kind != Kind::array_header; ++k)
            if (st[k].kind == Kind::keyval) { had = true; if (!drop[st[k].first]) has = true; }
        if (!had || has) return;
        const auto from = attached(st[header].first, 0), to = table_end(header);
        for (auto l = from; l < to; ++l) drop[l] = true;
        // One blank line between the neighbours, not two, and none left at the end.
        std::size_t prev = from, next = to;
        while (prev > 0 && drop[prev - 1]) --prev;
        while (next < n && drop[next]) ++next;
        if (prev > 0 && is_blank(prev - 1) && before[prev - 1].empty() && (next >= n || is_blank(next))) drop[prev - 1] = true;
    };
    remove_if_emptied(lay.menu, !want_menu.empty());
    remove_if_emptied(lay.features, !want_features.empty());

    std::vector<std::string> out;
    for (std::size_t i = 0; i <= n; ++i) {
        for (auto& l : before[i]) out.push_back(l);
        if (i == n) break;
        if (drop[i]) continue;
        out.push_back(replace[i] ? *replace[i] : d.lines[i]);
    }
    std::string text = d.bom;
    for (std::size_t i = 0; i < out.size(); ++i) {
        text += out[i];
        if (i + 1 < out.size() || d.final_nl || !before[n].empty() || d.lines.empty()) text += d.nl;
    }
    return text;
}

WorldMenu load_world_menu(const fs::path& world) {
    WorldMenu m;
    if (present(pending_file(world))) {
        m.pending = true;
        m.policy = read_pending(world, m.error);
        return m;
    }
    if (!present(gameplay_file(world))) {
        m.policy = MenuPolicy{};
        return m;
    }
    std::string text;
    if (read_file(gameplay_file(world), text, m.error)) m.policy = read_menu_policy(text, m.error);
    return m;
}

bool save_world_menu(const fs::path& world, const MenuPolicy& policy, std::string& error) {
    std::error_code ec;
    if (present(gameplay_file(world))) {
        if (!write_into_gameplay(world, policy, error)) return false;
        if (present(pending_file(world)) && !fs::remove(pending_file(world), ec)) return error = "Could not update menu-policy.json.", false;
        return true;
    }
    if (policy.is_default()) {
        if (present(pending_file(world)) && !fs::remove(pending_file(world), ec)) return error = "Could not update menu-policy.json.", false;
        return true;
    }
    return gfx::atomic_write(pending_file(world), msix::ui::json::serialize(menu_policy_to_json(policy)), error);
}

bool world_menu_pending(const fs::path& world) { return present(pending_file(world)); }

bool apply_pending_world_menu(const fs::path& world, std::string& error) {
    const auto policy = read_pending(world, error);
    if (!policy || !write_into_gameplay(world, *policy, error)) return false;
    std::error_code ec;
    if (!fs::remove(pending_file(world), ec)) return error = "Could not remove menu-policy.json.", false;
    return true;
}

} // namespace sixm_launcher
