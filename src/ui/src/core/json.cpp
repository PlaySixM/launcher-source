// Strict RFC 8259 JSON parser and serializer with explicit limits (see json.hpp).
#include "msix/ui/json.hpp"

#include <charconv>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <unordered_set>

namespace msix::ui::json {

namespace {

// Decodes one UTF-8 sequence at s[i]; returns its length or 0 if malformed.
std::size_t utf8_sequence(std::string_view s, std::size_t i, char32_t* out = nullptr) noexcept {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
        if (out) *out = b0;
        return 1;
    }
    std::size_t len;
    char32_t cp;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        len = 2;
        cp = b0 & 0x1Fu;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        len = 3;
        cp = b0 & 0x0Fu;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        len = 4;
        cp = b0 & 0x07u;
    } else {
        return 0;
    }
    if (i + len > s.size()) return 0;
    for (std::size_t k = 1; k < len; ++k) {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b & 0xC0u) != 0x80u) return 0;
        cp = (cp << 6) | (b & 0x3Fu);
    }
    if ((len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF))) return 0; // overlong / range
    if (cp >= 0xD800 && cp <= 0xDFFF) return 0;                                              // surrogates
    if (out) *out = cp;
    return len;
}

void append_utf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class Parser {
public:
    Parser(std::string_view text, const ParseLimits& limits) : s_(text), lim_(limits) {}

    Result<Value> run() {
        skip_ws();
        Value v;
        if (!value(v, 0)) return fail();
        skip_ws();
        if (pos_ != s_.size()) {
            set_error("unexpected trailing characters");
            return fail();
        }
        return v;
    }

private:
    std::string_view s_;
    const ParseLimits& lim_;
    std::size_t pos_ = 0;
    std::string error_;

    Error fail() const {
        return make_error(Errc::parse_error, "offset " + std::to_string(pos_) + ": " + error_);
    }
    bool set_error(const char* msg) {
        if (error_.empty()) error_ = msg;
        return false;
    }
    void skip_ws() noexcept {
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
            ++pos_;
        }
    }
    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) return set_error("invalid literal");
        pos_ += word.size();
        return true;
    }

    bool value(Value& out, std::size_t depth) {
        if (pos_ >= s_.size()) return set_error("unexpected end of input");
        switch (s_[pos_]) {
        case 'n':
            out = nullptr;
            return literal("null");
        case 't':
            out = true;
            return literal("true");
        case 'f':
            out = false;
            return literal("false");
        case '"': {
            std::string str;
            if (!string(str)) return false;
            out = std::move(str);
            return true;
        }
        case '[': return array(out, depth + 1);
        case '{': return object(out, depth + 1);
        default: return number(out);
        }
    }

    bool number(Value& out) {
        const std::size_t start = pos_;
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return set_error("invalid number");
        if (s_[pos_] == '0') {
            ++pos_;
        } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        } else {
            return set_error("unexpected character");
        }
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return set_error("invalid fraction");
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return set_error("invalid exponent");
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        if (pos_ - start > 64) return set_error("number too long");
        double d = 0;
        const auto r = std::from_chars(s_.data() + start, s_.data() + pos_, d);
        if (r.ec != std::errc() || r.ptr != s_.data() + pos_ || !std::isfinite(d))
            return set_error("number out of range");
        out = d;
        return true;
    }

    bool hex4(unsigned& v) {
        if (pos_ + 4 > s_.size()) return set_error("truncated \\u escape");
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s_[pos_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return set_error("invalid \\u escape");
        }
        return true;
    }

    bool string(std::string& out) {
        ++pos_; // opening quote
        for (;;) {
            if (pos_ >= s_.size()) return set_error("unterminated string");
            if (out.size() > lim_.max_string_bytes) return set_error("string too long");
            const auto c = static_cast<unsigned char>(s_[pos_]);
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (c < 0x20) return set_error("control character in string");
            if (c == '\\') {
                ++pos_;
                if (pos_ >= s_.size()) return set_error("unterminated escape");
                const char e = s_[pos_++];
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    unsigned u = 0;
                    if (!hex4(u)) return false;
                    char32_t cp = u;
                    if (u >= 0xD800 && u <= 0xDBFF) {
                        if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u')
                            return set_error("unpaired surrogate");
                        pos_ += 2;
                        unsigned lo = 0;
                        if (!hex4(lo)) return false;
                        if (lo < 0xDC00 || lo > 0xDFFF) return set_error("unpaired surrogate");
                        cp = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (u >= 0xDC00 && u <= 0xDFFF) {
                        return set_error("unpaired surrogate");
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: return set_error("invalid escape");
                }
                continue;
            }
            const std::size_t n = utf8_sequence(s_, pos_);
            if (n == 0) return set_error("invalid UTF-8");
            out.append(s_.data() + pos_, n);
            pos_ += n;
        }
    }

    bool array(Value& out, std::size_t depth) {
        if (depth > lim_.max_depth) return set_error("nesting too deep");
        ++pos_;
        Array items;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            out = std::move(items);
            return true;
        }
        for (;;) {
            if (items.size() >= lim_.max_members) return set_error("too many array items");
            skip_ws();
            Value v;
            if (!value(v, depth)) return false;
            items.push_back(std::move(v));
            skip_ws();
            if (pos_ >= s_.size()) return set_error("unterminated array");
            if (s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (s_[pos_] == ']') {
                ++pos_;
                out = std::move(items);
                return true;
            }
            return set_error("expected ',' or ']'");
        }
    }

    bool object(Value& out, std::size_t depth) {
        if (depth > lim_.max_depth) return set_error("nesting too deep");
        ++pos_;
        Object members;
        std::unordered_set<std::string> keys;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            out = std::move(members);
            return true;
        }
        for (;;) {
            if (members.size() >= lim_.max_members) return set_error("too many object members");
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '"') return set_error("expected member name");
            std::string key;
            if (!string(key)) return false;
            // Duplicate keys: linear scan for small objects, hash set beyond (audit R-H3).
            if (members.size() < 16) {
                for (const auto& m : members)
                    if (m.first == key) return set_error("duplicate member name");
            } else {
                if (keys.empty())
                    for (const auto& m : members) keys.insert(m.first);
                if (!keys.insert(key).second) return set_error("duplicate member name");
            }
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') return set_error("expected ':'");
            ++pos_;
            skip_ws();
            Value v;
            if (!value(v, depth)) return false;
            members.emplace_back(std::move(key), std::move(v));
            skip_ws();
            if (pos_ >= s_.size()) return set_error("unterminated object");
            if (s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (s_[pos_] == '}') {
                ++pos_;
                out = std::move(members);
                return true;
            }
            return set_error("expected ',' or '}'");
        }
    }
};

void write_string(std::string& out, const std::string& s) {
    out.push_back('"');
    static constexpr char hex[] = "0123456789abcdef";
    auto u_escape = [&](unsigned v) {
        out += "\\u";
        out.push_back(hex[(v >> 12) & 0xF]);
        out.push_back(hex[(v >> 8) & 0xF]);
        out.push_back(hex[(v >> 4) & 0xF]);
        out.push_back(hex[v & 0xF]);
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '<':
        case '>':
        case '&': u_escape(c); break;
        default:
            if (c < 0x20) {
                u_escape(c);
            } else if (c == 0xE2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80 &&
                       (static_cast<unsigned char>(s[i + 2]) == 0xA8 || static_cast<unsigned char>(s[i + 2]) == 0xA9)) {
                u_escape(static_cast<unsigned char>(s[i + 2]) == 0xA8 ? 0x2028u : 0x2029u);
                i += 2;
            } else if (c >= 0x80) {
                // Invalid UTF-8 in a native-supplied string is replaced, never passed through.
                const std::size_t n = utf8_sequence(s, i);
                if (n == 0) {
                    out += "\\ufffd";
                } else {
                    out.append(s, i, n);
                    i += n - 1;
                }
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
}

void write_number(std::string& out, double d) {
    if (!std::isfinite(d)) {
        out += "null";
        return;
    }
    if (std::floor(d) == d && std::fabs(d) <= static_cast<double>(max_safe_integer)) {
        out += std::to_string(static_cast<long long>(d));
        return;
    }
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, d);
    out.append(buf, r.ptr);
}

void write(std::string& out, const Value& v) {
    switch (v.type()) {
    case Type::null: out += "null"; break;
    case Type::boolean: out += v.as_bool() ? "true" : "false"; break;
    case Type::number: write_number(out, v.as_number()); break;
    case Type::string: write_string(out, v.as_string()); break;
    case Type::array: {
        out.push_back('[');
        bool first = true;
        for (const auto& item : v.as_array()) {
            if (!first) out.push_back(',');
            first = false;
            write(out, item);
        }
        out.push_back(']');
        break;
    }
    case Type::object: {
        out.push_back('{');
        bool first = true;
        for (const auto& [k, item] : v.as_object()) {
            if (!first) out.push_back(',');
            first = false;
            write_string(out, k);
            out.push_back(':');
            write(out, item);
        }
        out.push_back('}');
        break;
    }
    }
}

} // namespace

Result<Value> parse(std::string_view text, const ParseLimits& limits) { return Parser(text, limits).run(); }

std::string serialize(const Value& value) {
    std::string out;
    write(out, value);
    return out;
}

bool is_valid_utf8(std::string_view s) noexcept {
    for (std::size_t i = 0; i < s.size();) {
        const std::size_t n = utf8_sequence(s, i);
        if (n == 0) return false;
        i += n;
    }
    return true;
}

} // namespace msix::ui::json
