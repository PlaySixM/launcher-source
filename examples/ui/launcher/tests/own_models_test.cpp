// When the game is started with SixM's own models (own_models.hpp): only for a server that says it has hoverbikes
// or arenas. No window.
#include "../own_models.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

int main(int argc, char** argv) {
    using namespace sixm::launcher;
    using msix::ui::json::Value;
    const auto status = [](const char* text) { return msix::ui::json::parse(text).value(); };
    // The status lines sixm-client --query prints.
    const OwnModels bike = wants_own_models(status(R"({"event":"status","players":3,"capacity":32,"gameplay":true,"hoverbike":true,"release":"0.2.48"})"));
    const OwnModels none = wants_own_models(status(R"({"event":"status","players":3,"capacity":32,"gameplay":true,"release":"0.2.48"})"));
    const OwnModels old = wants_own_models(status(R"({"event":"status","players":3,"capacity":32,"gameplay":true,"release":"0.2.47"})"));
    const OwnModels arena = wants_own_models(status(R"({"event":"status","players":3,"capacity":32,"gameplay":true,"arena":true,"release":"0.2.48"})"));
    const OwnModels both = wants_own_models(status(R"({"event":"status","players":3,"capacity":32,"gameplay":true,"hoverbike":true,"arena":true,"release":"0.2.48"})"));
    check(bike.hoverbike && !bike.arena, "a server with hoverbikes");
    check(arena.arena && !arena.hoverbike, "a server with arenas");
    check(both.hoverbike && both.arena, "a server with both");
    check(!none, "a server without hoverbikes");
    check(!old, "an older server that says nothing");
    check(!wants_own_models(status(R"({"hoverbike":false})")), "said to be off");
    for (const char* odd : {R"({"hoverbike":"true"})", R"({"hoverbike":1})", R"({"hoverbike":{}})", R"({"hoverbike":null})", R"({"arena":"true"})", R"({"arena":1})", R"({"arena":{}})", R"({"arena":false})", "{}"})
        check(!wants_own_models(status(odd)), odd);

    const char* knows = "param([string]$IsolatedHost,[switch]$OwnModels,[switch]$ArenaModels)";
    const char* before = "param([string]$IsolatedHost,[switch]$OwnModels)";  // 0.2.48 before arenas
    check(own_models_arg(bike, knows) == L" -OwnModels", "the game is started with them");
    check(own_models_arg(none, knows).empty() && own_models_arg(old, knows).empty(), "without them: not one argument more than before");
    check(own_models_arg({}, knows).empty(), "offline: nothing");
    check(own_models_arg(arena, knows) == L" -ArenaModels", "arenas: only their pieces");
    check(own_models_arg(both, knows) == L" -OwnModels -ArenaModels", "both: both");
    check(own_models_arg(arena, before).empty() && own_models_arg(both, before) == L" -OwnModels", "a script that knows only the bike gets only that");
    check(own_models_arg(both, "param([string]$IsolatedHost)").empty(), "a start script that does not know the switch is not given it");

    // The launcher itself (backend.cpp as text; its joins need a game, an account and a server): playing offline and a new join
    // forget the last server, the answer is taken after the checked status reply, and only the game's start is given the switch.
    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        const std::string code((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const auto count = [&](std::string_view what) {
            int n = 0;
            for (auto at = code.find(what); at != std::string::npos; at = code.find(what, at + what.size())) ++n;
            return n;
        };
        check(count("join_own_models_ = {};") == 2, "a new join and playing offline begin without");
        check(count("join_own_models_ = target->own_models;") == 1, "one place takes the server's answer");
        check(count("own_models_arg(join_own_models_") == 1, "one place passes it on");
    }
    if (!failures) std::printf("own models: ok\n");
    return failures ? 1 : 0;
}
