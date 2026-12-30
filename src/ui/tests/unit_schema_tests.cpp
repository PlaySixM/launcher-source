#include "test_framework.hpp"

#include "msix/ui/schema.hpp"

using namespace msix::ui;

namespace {
SchemaPtr compile(const char* text) {
    auto s = Schema::compile_text(text);
    if (!s) throw msix::test::Failure(__FILE__, __LINE__, "compile failed: " + s.error().message);
    return s.value();
}
bool ok(const SchemaPtr& s, const char* doc, SchemaViolation* v = nullptr) {
    return s->validate(json::parse(doc).value(), v);
}
} // namespace

MSIX_TEST(schema_validates_objects) {
    auto s = compile(R"({"type":"object","required":["model","price"],"additionalProperties":false,
        "properties":{"model":{"type":"string","minLength":1,"maxLength":4},
                      "price":{"type":"integer","minimum":0,"maximum":1000000},
                      "tags":{"type":"array","items":{"enum":["a","b"]},"maxItems":2}}})");
    CHECK(ok(s, R"({"model":"ZR","price":5})"));
    CHECK(ok(s, R"({"model":"ZR","price":5,"tags":["a","b"]})"));
    SchemaViolation v;
    CHECK(!ok(s, R"({"model":"ZR"})", &v));
    CHECK(v.message.find("price") != std::string::npos);
    CHECK(!ok(s, R"({"model":"ZR","price":5.5})", &v));
    CHECK_EQ(v.path, std::string("/price"));
    CHECK(!ok(s, R"({"model":"ZR","price":-1})", &v));
    CHECK(!ok(s, R"({"model":"","price":1})", &v));
    CHECK(!ok(s, R"({"model":"ZRXYZ","price":1})", &v));
    CHECK(!ok(s, R"({"model":"ZR","price":1,"admin":true})", &v));
    CHECK_EQ(v.path, std::string("/admin"));
    CHECK(!ok(s, R"({"model":"ZR","price":1,"tags":["c"]})", &v));
    CHECK_EQ(v.path, std::string("/tags/0"));
    CHECK(!ok(s, R"({"model":"ZR","price":1,"tags":["a","a","a"]})", &v));
    CHECK(!ok(s, R"([1])", &v));
}

MSIX_TEST(schema_counts_code_points_not_bytes) {
    auto s = compile(R"({"type":"string","maxLength":2})");
    CHECK(ok(s, "\"\xc3\xa9\xc3\xa9\""));
    CHECK(!ok(s, "\"\xc3\xa9\xc3\xa9\xc3\xa9\""));
}

MSIX_TEST(schema_type_lists_const_and_exclusive_bounds) {
    auto s = compile(R"({"type":["string","null"]})");
    CHECK(ok(s, "null"));
    CHECK(ok(s, "\"x\""));
    CHECK(!ok(s, "1"));
    auto c = compile(R"({"const":"yes"})");
    CHECK(ok(c, "\"yes\""));
    CHECK(!ok(c, "\"no\""));
    auto b = compile(R"({"type":"number","exclusiveMinimum":0,"exclusiveMaximum":1})");
    CHECK(ok(b, "0.5"));
    CHECK(!ok(b, "0"));
    CHECK(!ok(b, "1"));
    auto f = compile("false");
    CHECK(!ok(f, "1"));
    auto t = compile("true");
    CHECK(ok(t, "{}"));
}

MSIX_TEST(schema_rejects_unknown_keywords) {
    CHECK(!Schema::compile_text(R"({"type":"string","pattern":"^a+$"})").ok());
    CHECK(!Schema::compile_text(R"({"type":"strin"})").ok());
    CHECK(!Schema::compile_text(R"({"properties":{"a":{"minimum":"x"}}})").ok());
    CHECK(!Schema::compile_text(R"({"requird":["a"]})").ok());
    CHECK(!Schema::compile_text("not json").ok());
    CHECK(Schema::compile_text(R"({"description":"d","title":"t","type":"object"})").ok());
}
