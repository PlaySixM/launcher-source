#include "test_framework.hpp"

#include "core/policy.hpp"

using namespace msix::ui;
using namespace msix::ui::detail;

MSIX_TEST(policy_resource_origins) {
    CHECK_EQ(resource_origin("bank"), std::string("https://bank.invalid"));
    CHECK_EQ(resource_from_host("bank.invalid").value(), std::string("bank"));
    CHECK(!resource_from_host("invalid").has_value());
    CHECK(!resource_from_host("a.b.invalid").has_value());
    CHECK(!resource_from_host("bank.example").has_value());
    CHECK(!resource_from_host("Bad_.invalid").has_value());
}

MSIX_TEST(policy_classifies_requests) {
    PermissionSet none;
    PermissionSet net;
    CHECK(net.grant("net.connect:https://api.example.com").ok());
    auto act = [](std::string_view url, const PermissionSet& p) { return classify_request(url, "shop", p).action; };
    CHECK(act("https://shop.invalid/index.html", none) == RequestAction::serve_resource);
    CHECK(act("https://shop.invalid/_msix/msix-ui.js", none) == RequestAction::serve_reserved);
    CHECK(act("https://bank.invalid/secret.json", none) == RequestAction::block_cross_resource);
    CHECK(act("https://shop.invalid:8443/x", none) == RequestAction::block_cross_resource);
    CHECK(act("https://api.example.com/v1", none) == RequestAction::block_network);
    CHECK(act("https://api.example.com/v1", net) == RequestAction::allow_network);
    CHECK(act("https://api.example.com:444/v1", net) == RequestAction::block_network);
    CHECK(act("https://evil.example.com/", net) == RequestAction::block_network);
    CHECK(act("http://api.example.com/", net) == RequestAction::block_network);
    CHECK(act("file:///c:/windows/win.ini", none) == RequestAction::block_scheme);
    CHECK(act("ftp://x/", none) == RequestAction::block_scheme);
    CHECK(act("data:text/plain,hi", none) == RequestAction::ignore);
    CHECK(act("blob:https://shop.invalid/123", none) == RequestAction::ignore);
    CHECK(act("https://user@shop.invalid/", none) == RequestAction::block_scheme);
}

MSIX_TEST(policy_navigation) {
    CHECK(navigation_allowed("https://shop.invalid/page2.html", "shop", false));
    CHECK(!navigation_allowed("https://bank.invalid/", "shop", false));
    CHECK(!navigation_allowed("https://www.example.com/", "shop", false));
    CHECK(!navigation_allowed("about:blank", "shop", false));
    CHECK(navigation_allowed("about:blank", "shop", true));
    CHECK(!navigation_allowed("javascript:alert(1)", "shop", true));
    CHECK(!navigation_allowed("data:text/html,<p>x</p>", "shop", false));
    CHECK(!navigation_allowed("file:///c:/", "shop", false));
    CHECK(!navigation_allowed("http://shop.invalid/", "shop", false));
}

MSIX_TEST(policy_csp_follows_permissions) {
    PermissionSet p;
    std::string csp = content_security_policy(p);
    CHECK(csp.find("script-src 'self';") != std::string::npos);
    CHECK(csp.find("connect-src 'self';") != std::string::npos);
    CHECK(csp.find("object-src 'none'") != std::string::npos);
    CHECK(csp.find("unsafe-eval") == std::string::npos);
    CHECK(p.grant("content.eval").ok());
    CHECK(p.grant("net.connect:wss://chat.example.com").ok());
    csp = content_security_policy(p);
    CHECK(csp.find("'unsafe-eval'") != std::string::npos);
    CHECK(csp.find("connect-src 'self' wss://chat.example.com;") != std::string::npos);
    CHECK(response_headers("text/html", p).find("X-Content-Type-Options: nosniff") != std::string::npos);
}
