// Provisional UI resource manifest (manifest.hpp).
#include "msix/ui/manifest.hpp"

#include "msix/ui/content.hpp"

namespace msix::ui {

bool is_valid_resource_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > 40) return false;
    if (id.front() == '-' || id.back() == '-') return false;
    if (id.find("--") != std::string_view::npos) return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

Result<ResourceManifest> parse_manifest(const json::Value& doc) {
    if (!doc.is_object()) return make_error(Errc::invalid_argument, "manifest: must be a JSON object");
    ResourceManifest m;
    const json::Value* id = doc.find("id");
    if (!id || !id->is_string() || !is_valid_resource_id(id->as_string()))
        return make_error(Errc::invalid_argument, "manifest: \"id\" must be 1-40 chars of [a-z0-9-]");
    m.id = id->as_string();
    if (const auto* v = doc.find("version")) {
        if (!v->is_string() || v->as_string().size() > 32) return make_error(Errc::invalid_argument, "manifest: bad \"version\"");
        m.version = v->as_string();
    }
    if (const auto* t = doc.find("title")) {
        if (!t->is_string() || t->as_string().size() > 128) return make_error(Errc::invalid_argument, "manifest: bad \"title\"");
        m.title = t->as_string();
    }
    if (const auto* e = doc.find("entry")) {
        if (!e->is_string()) return make_error(Errc::invalid_argument, "manifest: \"entry\" must be a string");
        auto p = normalise_resource_path(e->as_string());
        if (!p) return make_error(Errc::invalid_argument, "manifest: bad \"entry\": " + p.error().message);
        m.entry = p.value();
    }
    if (const auto* perms = doc.find("permissions")) {
        if (!perms->is_array() || perms->as_array().size() > 128)
            return make_error(Errc::invalid_argument, "manifest: \"permissions\" must be an array (max 128)");
        for (const auto& p : perms->as_array()) {
            if (!p.is_string()) return make_error(Errc::invalid_argument, "manifest: permissions must be strings");
            auto parsed = parse_permission(p.as_string());
            if (!parsed) return make_error(Errc::invalid_argument, "manifest: " + parsed.error().message);
            m.permissions.push_back(std::move(parsed).value());
        }
    }
    return m;
}

Result<ResourceManifest> parse_manifest_text(std::string_view json_text) {
    auto doc = json::parse(json_text);
    if (!doc) return make_error(Errc::parse_error, "manifest: " + doc.error().message);
    return parse_manifest(doc.value());
}

} // namespace msix::ui
