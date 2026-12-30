// The SDK's machine-readable references (sdk/schemas/bridge-v1.json, the demo API
// description and the templates' manifests) are checked with msix_ui's own validator, so
// what coding agents and developers read cannot drift from what the host accepts.
#include "test_framework.hpp"

#include "msix/ui/bridge.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/manifest.hpp"
#include "msix/ui/permissions.hpp"
#include "msix/ui/schema.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace msix::ui;

namespace {

json::Value load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw msix::test::Failure(__FILE__, __LINE__, "cannot open " + file.string());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto v = json::parse(text);
    if (!v) throw msix::test::Failure(__FILE__, __LINE__, file.string() + ": " + v.error().message);
    return v.value();
}

SchemaPtr compile(const json::Value& doc, const std::string& where) {
    auto s = Schema::compile(doc);
    if (!s) throw msix::test::Failure(__FILE__, __LINE__, where + ": " + s.error().message);
    return s.value();
}

/// Every example must validate; every counterexample must not.
int check_examples(const SchemaPtr& s, const json::Value* list, bool expect_valid, const std::string& where) {
    if (!list) return 0;
    int n = 0;
    for (const auto& ex : list->as_array()) {
        SchemaViolation why;
        const bool ok = s->validate(ex, &why);
        if (ok != expect_valid)
            throw msix::test::Failure(__FILE__, __LINE__,
                                      where + (expect_valid ? ": example rejected at " + why.path + " (" + why.message + ")"
                                                            : ": counterexample accepted"));
        ++n;
    }
    return n;
}

/// Methods-like entries: {params|args, result, examples:[{params|args, result}]}.
int check_calls(const json::Value& table, const char* input_key, const std::string& where) {
    int n = 0;
    for (const auto& [name, entry] : table.as_object()) {
        const std::string at = where + "." + name;
        SchemaPtr result = entry.find("result") ? compile(*entry.find("result"), at + ".result") : nullptr;
        std::vector<SchemaPtr> args;
        SchemaPtr params;
        if (const json::Value* in = entry.find(input_key)) {
            if (std::string(input_key) == "args") {
                for (const auto& a : in->as_array()) args.push_back(compile(a, at + ".args"));
            } else {
                params = compile(*in, at + ".params");
            }
        }
        if (const json::Value* perm = entry.find("permission"); perm && perm->as_string().find('<') == std::string::npos &&
                                                                 perm->as_string().find(' ') == std::string::npos && perm->as_string() != "none")
            CHECK(parse_permission(perm->as_string()).ok());
        if (const json::Value* exs = entry.find("examples")) {
            for (const auto& ex : exs->as_array()) {
                if (params) CHECK(params->validate(*ex.find(input_key)));
                if (!args.empty()) {
                    const auto& given = ex.find("args")->as_array();
                    CHECK(given.size() <= args.size());
                    for (std::size_t i = 0; i < given.size(); ++i) CHECK(args[i]->validate(given[i]));
                }
                if (result && ex.find("result")) CHECK(result->validate(*ex.find("result")));
                ++n;
            }
        }
    }
    return n;
}

} // namespace

MSIX_TEST(sdk_bridge_reference_matches_the_validator) {
    const json::Value doc = load(std::filesystem::path(MSIX_UI_SDK_DIR) / "schemas" / "bridge-v1.json");
    CHECK_EQ(doc.get_int("protocol"), static_cast<std::int64_t>(MSIX_UI_BRIDGE_PROTOCOL_VERSION));
    int examples = 0;
    for (const auto& [name, msg] : doc.find("messages")->as_object()) {
        auto s = compile(*msg.find("schema"), "messages." + name);
        examples += check_examples(s, msg.find("examples"), true, "messages." + name);
        examples += check_examples(s, msg.find("counterexamples"), false, "messages." + name);
    }
    examples += check_calls(*doc.find("methods"), "params", "methods");
    // Every bridge error code the reference lists is one the host can produce or a valid code.
    for (const auto& [code, meaning] : doc.find("errors")->find("bridge")->as_object()) CHECK(is_valid_error_code(code));
    for (const auto& [perm, meaning] : doc.find("permissions")->as_object()) CHECK(!meaning.as_string().empty());
    // The manifest schema agrees with the manifest parser on its examples.
    const json::Value& m = *doc.find("manifest");
    auto ms = compile(*m.find("schema"), "manifest");
    examples += check_examples(ms, m.find("examples"), true, "manifest");
    examples += check_examples(ms, m.find("counterexamples"), false, "manifest");
    for (const auto& ex : m.find("examples")->as_array()) CHECK(parse_manifest(ex).ok());
    for (const auto& ex : m.find("counterexamples")->as_array()) CHECK(!parse_manifest(ex).ok());
    CHECK(examples >= 25);
}

MSIX_TEST(sdk_templates_have_valid_manifests) {
    const json::Value doc = load(std::filesystem::path(MSIX_UI_SDK_DIR) / "schemas" / "bridge-v1.json");
    auto ms = compile(*doc.find("manifest")->find("schema"), "manifest");
    for (const char* t : {"vanilla", "react", "vue"}) {
        const json::Value m = load(std::filesystem::path(MSIX_UI_SDK_DIR) / "templates" / t / "manifest.json");
        CHECK(ms->validate(m));
        auto parsed = parse_manifest(m);
        CHECK(parsed.ok());
        CHECK(is_valid_resource_id(parsed.value().id));
    }
}

MSIX_TEST(demo_api_reference_matches_the_validator) {
    const json::Value doc = load(std::filesystem::path(MSIX_UI_EXAMPLES_DIR) / "demo_api.json");
    int examples = check_calls(*doc.find("methods"), "params", "methods");
    examples += check_calls(*doc.find("script_functions"), "args", "script_functions");
    for (const char* table : {"events", "script_events"})
        for (const auto& [name, e] : doc.find(table)->as_object()) {
            auto s = compile(*e.find("schema"), std::string(table) + "." + name);
            examples += check_examples(s, e.find("examples"), true, std::string(table) + "." + name);
            CHECK(parse_permission(e.find("permission")->as_string()).ok());
        }
    CHECK(examples >= 20);
}
