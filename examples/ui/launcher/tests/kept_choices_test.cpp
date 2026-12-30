// Choices asked once and kept in launcher.json (kept_choices.hpp): through a real file, old files and damaged values.
#include "../kept_choices.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

using sixm::launcher::KeptChoices;
namespace json = msix::ui::json;
namespace fs = std::filesystem;
static int failed = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (!ok) ++failed;
}
static KeptChoices read(const std::string& text) {
    KeptChoices c;
    c.stream_never = c.save_notice_seen = true; // whatever was there before does not stay
    c.remember("dir-old", std::string(64, 'c') + ".1.0.1.0.0", "all");
    const auto v = json::parse(text);
    c.read(v ? v.value() : json::Value());
    return c;
}

int main() {
    const std::string a = std::string(64, 'a') + ".1000.0.1.2.0", b = std::string(64, 'b') + ".5000.10.0.2.1";
    const fs::path file = fs::temp_directory_path() / ("sixm-kept-choices-" + std::to_string(reinterpret_cast<std::uintptr_t>(&failed)) + ".json");
    {
        KeptChoices c;
        c.stream_never = c.save_notice_seen = true;
        check(c.remember("dir-abc", a, "none") && c.remember("custom-1", b, "required") && c.remember("dir-abc", a, "all"), "answers are taken");
        json::Value settings = json::Value::object({{"refresh_seconds", 60}});
        c.write_settings(settings);
        std::ofstream(file, std::ios::binary) << json::serialize(json::Value::object({{"schema", 1}, {"settings", settings}, {"stream_answers", c.answers_json()}}));
    }
    {
        std::stringstream text;
        text << std::ifstream(file, std::ios::binary).rdbuf();
        const auto c = read(text.str());
        check(c.stream_never, "\"never download\" is still set after a restart");
        check(c.save_notice_seen, "the dismissed save note stays dismissed");
        check(c.stream_answers.size() == 2 && c.answer_for("dir-abc") && c.answer_for("dir-abc")->answer == "all" && c.answer_for("dir-abc")->approval == a &&
                  c.answer_for("custom-1")->answer == "required", "each server's last answer is kept with what it was asked about");
        check(!c.answer_for("dir-other"), "another server is asked");
    }
    std::error_code ec;
    fs::remove(file, ec);

    const auto asks = [](const KeptChoices& c) { return !c.stream_never && !c.save_notice_seen && c.stream_answers.empty(); };
    check(asks(read(R"({"schema":1,"settings":{"refresh_seconds":60},"favourites":["custom-3"]})")), "a launcher.json from before: everything is asked");
    check(asks(read("{}")) && asks(read("not json")) && asks(read(R"({"settings":[],"stream_answers":"all"})")), "damaged files: asked");
    check(asks(read(R"({"settings":{"stream_never":"true","save_notice_seen":1},"stream_answers":{"dir-a":"all"}})")), "values of another kind: asked");
    const auto with = [&](const std::string& id, const std::string& approval, const std::string& answer) {
        return read(json::serialize(json::Value::object({{"stream_answers", json::Value::object({{id, json::Value::object({{"approval", approval}, {"answer", answer}})}})}})));
    };
    check(!asks(with("dir-a", a, "all")), "a good answer is read");
    check(asks(with("dir-a", a, "yes")) && asks(with("dir-a", a, "")), "an unknown answer: asked, never a yes");
    check(asks(with("dir-a", "", "all")) && asks(with("dir-a", a.substr(1), "all")) && asks(with("dir-a", a + ".7", "all")) && asks(with("dir-a", a + "x", "all")) &&
              asks(with("dir-a", std::string(64, 'a') + ".1000..1.2.0", "all")), "an answer without the content it was about: asked");
    check(asks(with("dir a", a, "all")) && asks(with(std::string(41, 'a'), a, "all")), "an answer without a server: asked");

    KeptChoices c;
    for (int i = 0; i < 250; ++i) c.remember("dir-" + std::to_string(i), a, "none");
    check(c.stream_answers.size() == KeptChoices::max_answers && !c.answer_for("dir-49") && c.answer_for("dir-50") && c.answer_for("dir-249"), "the oldest answers go first");
    c.forget("dir-249");
    check(!c.answer_for("dir-249") && c.stream_answers.size() == KeptChoices::max_answers - 1, "a removed server is asked again");
    std::printf("%s\n", failed ? "kept choices: FAILED" : "kept choices: ok");
    return failed;
}
