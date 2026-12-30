#include "core/url.hpp"

#include <cctype>

namespace msix::ui::detail {

namespace {

char lower(char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

int default_port(const std::string& scheme) {
    if (scheme == "https" || scheme == "wss") return 443;
    if (scheme == "http" || scheme == "ws") return 80;
    return -1;
}

bool valid_host(std::string_view h) {
    if (h.empty() || h.size() > 253) return false;
    if (h.front() == '[') { // IPv6 literal
        if (h.back() != ']') return false;
        for (char c : h.substr(1, h.size() - 2))
            if (!(std::isxdigit(static_cast<unsigned char>(c)) || c == ':' || c == '.')) return false;
        return true;
    }
    for (char c : h)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) return false;
    return h.front() != '.' && h.back() != '.' && h.find("..") == std::string_view::npos;
}

} // namespace

std::string Url::origin() const {
    if (!hierarchical) return {};
    std::string o = scheme + "://" + host;
    if (port != -1 && port != default_port(scheme)) o += ":" + std::to_string(port);
    return o;
}

std::optional<Url> parse_url(std::string_view text) {
    Url u;
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos || colon == 0) return std::nullopt;
    for (std::size_t i = 0; i < colon; ++i) {
        const char c = lower(text[i]);
        if (!((c >= 'a' && c <= 'z') || (i > 0 && ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'))))
            return std::nullopt;
        u.scheme.push_back(c);
    }
    std::string_view rest = text.substr(colon + 1);
    if (rest.substr(0, 2) != "//") {
        u.path = std::string(rest); // about:blank, data:..., javascript:...
        return u;
    }
    rest.remove_prefix(2);
    const std::size_t auth_end = rest.find_first_of("/?#");
    std::string_view authority = rest.substr(0, auth_end);
    rest = auth_end == std::string_view::npos ? std::string_view{} : rest.substr(auth_end);
    if (authority.find('@') != std::string_view::npos) return std::nullopt; // no userinfo
    std::string_view host = authority;
    const std::size_t pcolon = authority.rfind(':');
    if (pcolon != std::string_view::npos && (authority.front() != '[' || authority.find(']') < pcolon)) {
        host = authority.substr(0, pcolon);
        const std::string_view port = authority.substr(pcolon + 1);
        if (port.empty() || port.size() > 5) return std::nullopt;
        int p = 0;
        for (char c : port) {
            if (c < '0' || c > '9') return std::nullopt;
            p = p * 10 + (c - '0');
        }
        if (p <= 0 || p > 65535) return std::nullopt;
        u.port = p == default_port(u.scheme) ? -1 : p;
    }
    for (char c : host) u.host.push_back(lower(c));
    if (!valid_host(u.host)) return std::nullopt;
    u.hierarchical = true;
    const std::size_t hash = rest.find('#');
    if (hash != std::string_view::npos) rest = rest.substr(0, hash);
    const std::size_t q = rest.find('?');
    u.path = std::string(rest.substr(0, q));
    if (q != std::string_view::npos) u.query = std::string(rest.substr(q + 1));
    if (u.path.empty()) u.path = "/";
    return u;
}

std::optional<std::string> parse_origin(std::string_view text) {
    auto u = parse_url(text);
    if (!u || !u->hierarchical) return std::nullopt;
    if (u->scheme != "https" && u->scheme != "wss") return std::nullopt;
    if (u->path != "/" || !u->query.empty()) return std::nullopt;
    // Reject a trailing path explicitly given (e.g. "https://a.com/x"); "/" is tolerated.
    return u->origin();
}

std::optional<std::string> percent_decode(std::string_view s) {
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out.push_back(s[i]);
            continue;
        }
        if (i + 2 >= s.size()) return std::nullopt;
        const int h = hex(s[i + 1]), l = hex(s[i + 2]);
        if (h < 0 || l < 0) return std::nullopt;
        out.push_back(static_cast<char>(h * 16 + l));
        i += 2;
    }
    return out;
}

} // namespace msix::ui::detail
