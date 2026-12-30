// JSON Schema subset compiler and validator (see schema.hpp for the keyword list).
#include "msix/ui/schema.hpp"

#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace msix::ui {

namespace {

enum TypeBit : unsigned {
    t_null = 1,
    t_boolean = 2,
    t_number = 4,
    t_integer = 8,
    t_string = 16,
    t_array = 32,
    t_object = 64,
};

std::size_t code_points(const std::string& s) {
    std::size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0u) != 0x80u) ++n;
    return n;
}

std::string escape_pointer(const std::string& token) {
    std::string out;
    for (char c : token) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out.push_back(c);
    }
    return out;
}

std::string format_number(double d) {
    std::string s = json::serialize(json::Value(d));
    return s;
}

struct Node {
    unsigned types = 0; // 0 = any
    std::optional<std::vector<json::Value>> enum_values;
    std::optional<json::Value> const_value;
    std::vector<std::pair<std::string, std::unique_ptr<Node>>> properties;
    std::vector<std::string> required;
    bool additional_allowed = true;
    std::unique_ptr<Node> additional_schema;
    std::unique_ptr<Node> items;
    std::optional<std::size_t> min_items, max_items, min_length, max_length;
    std::optional<double> minimum, maximum, exclusive_minimum, exclusive_maximum;

    bool validate(const json::Value& v, std::string& path, SchemaViolation* out) const {
        auto fail = [&](std::string msg) {
            if (out) {
                out->path = path;
                out->message = std::move(msg);
            }
            return false;
        };
        if (types != 0) {
            bool ok = false;
            switch (v.type()) {
            case json::Type::null: ok = types & t_null; break;
            case json::Type::boolean: ok = types & t_boolean; break;
            case json::Type::number: ok = (types & t_number) || ((types & t_integer) && v.is_integer()); break;
            case json::Type::string: ok = types & t_string; break;
            case json::Type::array: ok = types & t_array; break;
            case json::Type::object: ok = types & t_object; break;
            }
            if (!ok) {
                std::string expected;
                const char* names[] = {"null", "boolean", "number", "integer", "string", "array", "object"};
                for (unsigned b = 0; b < 7; ++b)
                    if (types & (1u << b)) {
                        if (!expected.empty()) expected += " or ";
                        expected += names[b];
                    }
                return fail("must be " + expected);
            }
        }
        if (const_value && !(v == *const_value)) return fail("must equal " + json::serialize(*const_value));
        if (enum_values) {
            bool found = false;
            for (const auto& e : *enum_values)
                if (e == v) {
                    found = true;
                    break;
                }
            if (!found) return fail("must be one of the allowed values");
        }
        if (v.is_number()) {
            const double d = v.as_number();
            if (minimum && d < *minimum) return fail("must be >= " + format_number(*minimum));
            if (maximum && d > *maximum) return fail("must be <= " + format_number(*maximum));
            if (exclusive_minimum && d <= *exclusive_minimum) return fail("must be > " + format_number(*exclusive_minimum));
            if (exclusive_maximum && d >= *exclusive_maximum) return fail("must be < " + format_number(*exclusive_maximum));
        }
        if (v.is_string()) {
            const std::size_t n = code_points(v.as_string());
            if (min_length && n < *min_length) return fail("must be at least " + std::to_string(*min_length) + " characters");
            if (max_length && n > *max_length) return fail("must be at most " + std::to_string(*max_length) + " characters");
        }
        if (v.is_array()) {
            const auto& a = v.as_array();
            if (min_items && a.size() < *min_items) return fail("must have at least " + std::to_string(*min_items) + " items");
            if (max_items && a.size() > *max_items) return fail("must have at most " + std::to_string(*max_items) + " items");
            if (items) {
                for (std::size_t i = 0; i < a.size(); ++i) {
                    const std::size_t len = path.size();
                    path += "/" + std::to_string(i);
                    if (!items->validate(a[i], path, out)) return false;
                    path.resize(len);
                }
            }
        }
        if (v.is_object()) {
            for (const auto& r : required)
                if (!v.find(r)) return fail("missing required property \"" + r + "\"");
            for (const auto& [key, member] : v.as_object()) {
                const Node* sub = nullptr;
                for (const auto& [pk, pn] : properties)
                    if (pk == key) {
                        sub = pn.get();
                        break;
                    }
                if (!sub) {
                    if (!additional_allowed) {
                        path += "/" + escape_pointer(key);
                        return fail("unexpected property");
                    }
                    sub = additional_schema.get();
                }
                if (sub) {
                    const std::size_t len = path.size();
                    path += "/" + escape_pointer(key);
                    if (!sub->validate(member, path, out)) return false;
                    path.resize(len);
                }
            }
        }
        return true;
    }
};

class Compiler {
public:
    Result<std::unique_ptr<Node>> compile(const json::Value& doc, const std::string& where, int depth) {
        if (depth > 32) return make_error(Errc::invalid_argument, "schema nested too deeply");
        if (doc.is_bool()) {
            auto n = std::make_unique<Node>();
            if (!doc.as_bool()) n->enum_values = std::vector<json::Value>{}; // false: nothing validates
            return n;
        }
        if (!doc.is_object()) return bad(where, "schema must be an object or boolean");
        auto n = std::make_unique<Node>();
        for (const auto& [key, val] : doc.as_object()) {
            const std::string at = where + "/" + key;
            if (key == "type") {
                auto add = [&](const json::Value& t) -> bool {
                    if (!t.is_string()) return false;
                    const auto& s = t.as_string();
                    if (s == "null") n->types |= t_null;
                    else if (s == "boolean") n->types |= t_boolean;
                    else if (s == "number") n->types |= t_number;
                    else if (s == "integer") n->types |= t_integer;
                    else if (s == "string") n->types |= t_string;
                    else if (s == "array") n->types |= t_array;
                    else if (s == "object") n->types |= t_object;
                    else return false;
                    return true;
                };
                if (val.is_array()) {
                    if (val.as_array().empty()) return bad(at, "empty type list");
                    for (const auto& t : val.as_array())
                        if (!add(t)) return bad(at, "unknown type");
                } else if (!add(val)) {
                    return bad(at, "unknown type");
                }
            } else if (key == "enum") {
                if (!val.is_array() || val.as_array().empty()) return bad(at, "must be a non-empty array");
                n->enum_values = val.as_array();
            } else if (key == "const") {
                n->const_value = val;
            } else if (key == "properties") {
                if (!val.is_object()) return bad(at, "must be an object");
                for (const auto& [pk, pv] : val.as_object()) {
                    auto sub = compile(pv, at + "/" + pk, depth + 1);
                    if (!sub) return sub.error();
                    n->properties.emplace_back(pk, std::move(sub).value());
                }
            } else if (key == "required") {
                if (!val.is_array()) return bad(at, "must be an array");
                for (const auto& r : val.as_array()) {
                    if (!r.is_string()) return bad(at, "must contain strings");
                    n->required.push_back(r.as_string());
                }
            } else if (key == "additionalProperties") {
                if (val.is_bool()) {
                    n->additional_allowed = val.as_bool();
                } else {
                    auto sub = compile(val, at, depth + 1);
                    if (!sub) return sub.error();
                    n->additional_schema = std::move(sub).value();
                }
            } else if (key == "items") {
                auto sub = compile(val, at, depth + 1);
                if (!sub) return sub.error();
                n->items = std::move(sub).value();
            } else if (key == "minItems" || key == "maxItems" || key == "minLength" || key == "maxLength") {
                if (!val.is_integer() || val.as_int() < 0) return bad(at, "must be a non-negative integer");
                const auto u = static_cast<std::size_t>(val.as_int());
                if (key == "minItems") n->min_items = u;
                else if (key == "maxItems") n->max_items = u;
                else if (key == "minLength") n->min_length = u;
                else n->max_length = u;
            } else if (key == "minimum" || key == "maximum" || key == "exclusiveMinimum" || key == "exclusiveMaximum") {
                if (!val.is_number()) return bad(at, "must be a number");
                const double d = val.as_number();
                if (key == "minimum") n->minimum = d;
                else if (key == "maximum") n->maximum = d;
                else if (key == "exclusiveMinimum") n->exclusive_minimum = d;
                else n->exclusive_maximum = d;
            } else if (key == "description" || key == "title" || key == "$schema" || key == "$comment" ||
                       key == "examples" || key == "default") {
                // annotations: ignored
            } else {
                return bad(at, "unsupported keyword");
            }
        }
        return n;
    }

private:
    static Error bad(const std::string& where, const char* what) {
        return make_error(Errc::invalid_argument, "schema " + (where.empty() ? std::string("/") : where) + ": " + what);
    }
};

class CompiledSchema final : public Schema {
public:
    CompiledSchema(json::Value doc, std::unique_ptr<Node> root) : doc_(std::move(doc)), root_(std::move(root)) {}
    bool validate(const json::Value& value, SchemaViolation* violation) const override {
        std::string path;
        return root_->validate(value, path, violation);
    }
    const json::Value& document() const noexcept override { return doc_; }

private:
    json::Value doc_;
    std::unique_ptr<Node> root_;
};

} // namespace

Result<std::shared_ptr<const Schema>> Schema::compile(const json::Value& document) {
    Compiler c;
    auto root = c.compile(document, "", 0);
    if (!root) return root.error();
    return std::shared_ptr<const Schema>(std::make_shared<CompiledSchema>(document, std::move(root).value()));
}

Result<std::shared_ptr<const Schema>> Schema::compile_text(std::string_view json_text) {
    auto doc = json::parse(json_text);
    if (!doc) return make_error(Errc::invalid_argument, "schema is not valid JSON: " + doc.error().message);
    return compile(doc.value());
}

} // namespace msix::ui
