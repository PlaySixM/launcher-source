#include "test_framework.hpp"

#include "msix/ui/manifest.hpp"
#include "msix/ui/permissions.hpp"

using namespace msix::ui;

MSIX_TEST(permission_parsing) {
    CHECK(parse_permission("app.call:bank.transfer").ok());
    CHECK(parse_permission("app.call:bank.*").ok());
    CHECK(parse_permission("app.call:*").ok());
    CHECK(parse_permission("ui.focus").ok());
    CHECK(parse_permission("content.eval").ok());
    CHECK(!parse_permission("ui.focus:x").ok());          // takes no scope
    CHECK(!parse_permission("app.call").ok());            // needs a scope
    CHECK(!parse_permission("app.call:").ok());
    CHECK(!parse_permission("app.call:a.*.b").ok());      // '*' only last
    CHECK(!parse_permission("app.call:a..b").ok());
    CHECK(!parse_permission("app.call:a b").ok());
    CHECK(!parse_permission("App.call:x").ok());
    CHECK(!parse_permission("fs.read:x").ok());           // unknown capability
    CHECK(parse_permission("fs.read:x", true).ok());      // tolerated only when asked
    CHECK(!parse_permission("").ok());
}

MSIX_TEST(permission_net_connect_requires_secure_origin) {
    auto p = parse_permission("net.connect:https://API.Example.com:443/");
    CHECK(p.ok());
    CHECK_EQ(p->scope, std::string("https://api.example.com"));
    CHECK(parse_permission("net.connect:wss://chat.example.com:8443").ok());
    CHECK(!parse_permission("net.connect:http://example.com").ok());
    CHECK(!parse_permission("net.connect:https://example.com/path").ok());
    CHECK(!parse_permission("net.connect:https://user@example.com").ok());
    CHECK(!parse_permission("net.connect:https://*.example.com").ok());
    CHECK(!parse_permission("net.connect:file:///c:/").ok());
}

MSIX_TEST(permission_scope_matching) {
    CHECK(scope_matches("bank.*", "bank.transfer"));
    CHECK(scope_matches("bank.*", "bank.account.list"));
    CHECK(!scope_matches("bank.*", "bank"));
    CHECK(!scope_matches("bank.*", "banking.x"));
    CHECK(scope_matches("*", "anything.at.all"));
    CHECK(scope_matches("bank.transfer", "bank.transfer"));
    CHECK(!scope_matches("bank.transfer", "bank.transfers"));
}

MSIX_TEST(permission_set_allows) {
    PermissionSet s;
    CHECK(s.grant("app.call:shop.*").ok());
    CHECK(s.grant("ui.focus").ok());
    CHECK(!s.grant("bogus").ok());
    CHECK(s.allows("app.call", "shop.buy"));
    CHECK(!s.allows("app.call", "bank.transfer"));
    CHECK(!s.allows("app.events", "shop.buy"));
    CHECK(s.allows("ui.focus"));
    CHECK(!s.allows("content.eval"));
}

MSIX_TEST(manifest_parsing) {
    auto m = parse_manifest_text(R"({"id":"dealership","version":"1.0.0","title":"Cars","entry":"app/index.html",
        "permissions":["app.call:dealership.*","app.events:wallet.changed"]})");
    CHECK(m.ok());
    CHECK_EQ(m->id, std::string("dealership"));
    CHECK_EQ(m->entry, std::string("app/index.html"));
    CHECK_EQ(m->permissions.size(), std::size_t(2));
    CHECK(!parse_manifest_text(R"({"id":"Bad_Id"})").ok());
    CHECK(!parse_manifest_text(R"({"id":"a--b"})").ok());
    CHECK(!parse_manifest_text(R"({"id":"-a"})").ok());
    CHECK(!parse_manifest_text(R"({"id":"ok","entry":"../x.html"})").ok());
    CHECK(!parse_manifest_text(R"({"id":"ok","permissions":["fs.write:*"]})").ok());
    CHECK(!parse_manifest_text(R"({"id":"ok","permissions":"app.call:*"})").ok());
    CHECK(parse_manifest_text(R"({"id":"ok"})").ok());
    CHECK(is_valid_resource_id("a"));
    CHECK(!is_valid_resource_id(std::string(41, 'a')));
}
