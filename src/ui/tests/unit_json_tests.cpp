#include "test_framework.hpp"

#include "msix/ui/json.hpp"

#include <chrono>
#include <cstdio>

using namespace msix::ui;

MSIX_TEST(json_parses_all_types) {
    auto v = json::parse(R"( {"a":1,"b":[true,false,null],"c":"x\u00e9\ud83d\ude00","d":-2.5e3,"e":{}} )");
    CHECK(v.ok());
    CHECK_EQ(v->get_int("a"), 1);
    CHECK(v->find("b")->as_array()[0].as_bool());
    CHECK(v->find("b")->as_array()[2].is_null());
    CHECK_EQ(v->get_string("c"), std::string("x\xc3\xa9\xf0\x9f\x98\x80"));
    CHECK_EQ(v->get_number("d"), -2500.0);
    CHECK(v->find("e")->is_object());
}

MSIX_TEST(json_round_trips_and_escapes_html) {
    json::Value v = json::Value::object({{"s", "<script>&\"\n"}, {"n", 3}, {"f", 0.5}, {"a", json::Value::array({1, "x"})}});
    const std::string text = json::serialize(v);
    CHECK(text.find('<') == std::string::npos);
    CHECK(text.find('>') == std::string::npos);
    CHECK(text.find('&') == std::string::npos);
    auto back = json::parse(text);
    CHECK(back.ok());
    CHECK(back.value() == v);
}

MSIX_TEST(json_escapes_line_separators) {
    const std::string text = json::serialize(json::Value("a\xe2\x80\xa8" "b\xe2\x80\xa9"));
    CHECK_EQ(text, std::string("\"a\\u2028b\\u2029\""));
}

MSIX_TEST(json_rejects_malformed_input) {
    const char* bad[] = {
        "",                 "{",              "{\"a\":1,}",    "[1,]",        "{a:1}",          "'x'",
        "[1 2]",            "01",             "1.",            ".5",          "1e",             "NaN",
        "Infinity",         "-",              "\"\\x\"",       "\"a\nb\"",    "\"\\ud800\"",    "\"\\udc00x\"",
        "{\"a\":1}x",       "/*c*/1",         "tru",           "nul",         "\"\xff\"",       "\"\xc0\xaf\"",
        "\"\xed\xa0\x80\"", "{\"a\":1,\"a\":2}", "1e999",
    };
    for (const char* b : bad) {
        auto r = json::parse(b);
        if (r.ok()) throw msix::test::Failure(__FILE__, __LINE__, std::string("accepted: ") + b);
        CHECK(r.error().code == Errc::parse_error);
    }
}

MSIX_TEST(json_enforces_depth_and_size_limits) {
    std::string deep(40, '[');
    deep += std::string(40, ']');
    CHECK(!json::parse(deep).ok());
    json::ParseLimits lim;
    lim.max_depth = 64;
    CHECK(json::parse(deep, lim).ok());
    lim.max_members = 3;
    CHECK(!json::parse("[1,2,3,4]", lim).ok());
    CHECK(json::parse("[1,2,3]", lim).ok());
    lim.max_string_bytes = 4;
    CHECK(!json::parse("\"123456\"", lim).ok());
}

MSIX_TEST(json_integers_are_exact_up_to_2_53) {
    auto v = json::parse("[9007199254740991, 9007199254740992, 1.5, -3]");
    CHECK(v.ok());
    const auto& a = v->as_array();
    CHECK(a[0].is_integer());
    CHECK(!a[1].is_integer());
    CHECK(!a[2].is_integer());
    CHECK(a[3].is_integer());
    CHECK_EQ(json::serialize(a[0]), std::string("9007199254740991"));
}

MSIX_TEST(json_utf8_validation) {
    CHECK(json::is_valid_utf8("plain"));
    CHECK(json::is_valid_utf8("\xe2\x82\xac"));
    CHECK(!json::is_valid_utf8("\xe2\x82"));
    CHECK(!json::is_valid_utf8("\xf5\x80\x80\x80"));
}

MSIX_TEST(json_large_objects_parse_in_linear_time_and_reject_late_duplicates) {
    std::string text = "{";
    for (int i = 0; i < 4000; ++i) text += (i ? ",\"" : "\"") + std::string("key_") + std::to_string(i) + "\":1";
    text += "}";
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(json::parse(text).ok());
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("4000-member object parsed in %.2f ms\n", ms);
    CHECK(ms < 50.0);
    CHECK(!json::parse(text.substr(0, text.size() - 1) + ",\"key_3999\":2}").ok());
    CHECK(!json::parse(text.substr(0, text.size() - 1) + ",\"key_5\":2}").ok());
}
