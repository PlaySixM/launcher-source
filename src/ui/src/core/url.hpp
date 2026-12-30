// Minimal absolute-URL parsing for policy decisions. Input comes from the browser,
// which canonicalises URLs; this parser is still defensive (rejects userinfo, bad ports).
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace msix::ui::detail {

struct Url {
    std::string scheme; ///< lowercase, without ':'
    std::string host;   ///< lowercase; empty for about:/data: and similar
    int port = -1;      ///< -1: scheme default
    std::string path;   ///< starts with '/' for hierarchical URLs; raw (percent-encoded)
    std::string query;  ///< without '?'
    bool hierarchical = false;

    /// "scheme://host[:port]" for hierarchical URLs, else "".
    std::string origin() const;
};

std::optional<Url> parse_url(std::string_view text);

/// Canonical origin ("https://host[:port]") for net.connect scopes; https and wss only,
/// no path, no wildcard, no userinfo, no IP literal checks beyond syntax.
std::optional<std::string> parse_origin(std::string_view text);

/// Percent-decodes; nullopt on malformed escapes.
std::optional<std::string> percent_decode(std::string_view s);

} // namespace msix::ui::detail
