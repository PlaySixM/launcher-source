#pragma once
#include <msix/ui/json.hpp>
#include <string>

namespace sixm::launcher {

struct AccountIdentity {
    std::string displayName;
    bool needsUsername;
};

inline AccountIdentity account_identity(const msix::ui::json::Value& profile) {
    const auto name = profile.get_string("public_username");
    if (!name.empty()) return {name, false};
    // Older issuers omit this member. The current issuer explicitly returns
    // null until a migrated account has claimed its public username.
    return {profile.get_string("display_name"), profile.find("public_username") != nullptr};
}

/// The browser sign-in link. `r` holds the whole request in one value and comes first: a link cut at "&" (chat programs, some
/// default browsers; player report 2026-12-25) still has it. A site that reads only the older names finds them after it.
inline std::string sign_in_link(const std::string& page, int port, const std::string& state, const std::string& challenge) {
    const std::string number = std::to_string(port);
    return page + (page.find('?') == std::string::npos ? "?" : "&") + "r=" + number + "." + state + "." + challenge +
           "&port=" + number + "&state=" + state + "&code_challenge=" + challenge;
}

}  // namespace sixm::launcher
