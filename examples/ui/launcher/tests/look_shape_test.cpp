// SixM Online body shape in the launcher's look (look_shape.hpp): ranges, rounding, fallbacks and the JSON both the
// launcher and the game's F8 creator write into sixm-look.json.
#include "../look_shape.hpp"
#include <cstdio>
#include <map>
#include <string>
#include <vector>

int main() {
    using sixm::launcher::LookShape;
    namespace json = msix::ui::json;
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) { std::printf("FAIL %s\n", what); ++failed; }
    };
    auto shape = [](const char* text, LookShape fallback = {}) {
        auto v = json::parse(text);
        return v ? sixm::launcher::look_shape_of(&v.value(), fallback) : LookShape{-999, -999};
    };
    check(shape(R"({"fat":-35,"muscle":80})") == LookShape{-35, 80}, "a shape");
    check(shape(R"({"fat":250,"muscle":-90})") == LookShape{100, -40}, "clamped to fat -100..100 and muscle -40..100");
    check(shape(R"({"fat":12.6,"muscle":-0.4})") == LookShape{13, 0}, "rounded to whole numbers");
    check(shape(R"({})", {20, 30}) == LookShape{20, 30}, "absent: the fallback (the saved shape stays)");
    check(shape(R"({"fat":"lots","muscle":null})", {5, 6}) == LookShape{5, 6}, "not numbers: the fallback");
    check(shape(R"([1,2])") == LookShape{}, "not an object: the person's own body");
    check(sixm::launcher::look_shape_of(nullptr) == LookShape{}, "nothing: the person's own body");
    const std::string text = json::serialize(sixm::launcher::look_shape_json({-20, 45}));
    check(text == R"({"fat":-20,"muscle":45})", "written as the game reads it");
    // A whole sixm-look.json from the game (adapters/menu/sixm_menu.cpp writeLookModel).
    auto file = json::parse(R"({"schema":"sixm.look.v1","model":"ag_beu_player02_f_00","shape":{"fat":-20,"muscle":35},"serial":5,"source":"game"})");
    check(file && sixm::launcher::look_shape_of(file.value().find("shape")) == LookShape{-20, 35}, "the game's file");
    // 0.2.40: body type, parts and face, as the game's F8 creator and the server spell them.
    LookShape d = shape(R"({"fat":10,"muscle":0,"type":"athletic","parts":{"chest_muscle":45,"hip_width":-130,"wings":5,"legs_fat":0},)"
                        R"("face":{"jaw_width":-30.4,"chin_size":"x"}})");
    check(d.fat == 10 && d.type == "athletic" && d.parts.size() == 2 && d.parts["chest_muscle"] == 45 && d.parts["hip_width"] == -100 &&
              d.face.size() == 1 && d.face["jaw_width"] == -30,
          "type, parts and face: rounded, clamped, unknown keys, zeros and non-numbers left out");
    check(json::serialize(sixm::launcher::look_shape_json(d)) ==
              R"({"fat":10,"muscle":0,"type":"athletic","parts":{"chest_muscle":45,"hip_width":-100},"face":{"jaw_width":-30}})",
          "written sparse, in SixM's key order");
    check(shape(R"({"fat":5})", d).parts == d.parts && shape(R"({"fat":5})", d).type == "athletic",
          "a request without type, parts and face keeps the saved ones");
    check(shape(R"({"face":{"ear_size":20}})", d).parts.empty() && shape(R"({"face":{"ear_size":20}})", d).face.size() == 1,
          "any of them replaces the saved detail");
    check(shape(R"({"type":"mystery","parts":{"neck_fat":10}})").type == "custom" && shape(R"({"type":"own"})").type.empty() &&
              !shape(R"({"type":"own"})").has_detail(),
          "an unknown type is custom; own is no detail");
    auto f2 = json::parse(R"({"schema":"sixm.look.v1","model":"a","shape":{"fat":-20,"muscle":35,"type":"heavy","parts":{"belly_fat":100},"face":{"throat":5}},"serial":5})");
    check(f2 && sixm::launcher::look_shape_of(f2.value().find("shape")).parts.at("belly_fat") == 100, "the game's file with a detail");
    // The outfit (0.2.40): 8 hex digits, upper case; anything else is none.
    auto outfit = [](const char* text) {
        auto v = json::parse(text);
        return v ? sixm::launcher::look_outfit_of(&v.value()) : std::string("?");
    };
    check(outfit(R"("bf8c5f40")") == "BF8C5F40" && outfit(R"("660AB8C4")") == "660AB8C4", "an outfit, upper case");
    check(outfit(R"("660AB8C")").empty() && outfit(R"("660AB8CZ")").empty() && outfit(R"("00000000")").empty() &&
              outfit("42").empty() && sixm::launcher::look_outfit_of(nullptr).empty(),
          "not 8 hex digits, zero, not a string or nothing: none");
    auto dressed = json::parse(R"({"schema":"sixm.look.v1","model":"ag_beu_player02_f_00","shape":{"fat":0,"muscle":0},"outfit":"660AB8C4","serial":5,"source":"game"})");
    check(dressed && sixm::launcher::look_outfit_of(dressed.value().find("outfit")) == "660AB8C4", "the game's file with an outfit");
    // 0.2.41.7 (SixM look schema v3): pieces over the person and tattoos.
    auto pieces = [](const char* text) {
        auto v = json::parse(text);
        return v ? sixm::launcher::look_pieces_of(&v.value()) : std::map<std::string, std::string>{{"?", "?"}};
    };
    auto pc = pieces(R"({"tshirts":"1a2b3c4d","hats":"off","shoes":"9F00AA12","Bad":"11111111","x y":"11111111",)"
                     R"("socks":"short","gloves":"off2","belt":12,"armour":"00000000"})");
    check(pc.size() == 3 && pc["tshirts"] == "1A2B3C4D" && pc["hats"] == "off" && pc["shoes"] == "9F00AA12",
          "pieces: slot ids, items upper case, off; bad slots and items left out");
    check(pieces("[1]").empty() && sixm::launcher::look_pieces_of(nullptr).empty(), "pieces: not an object is none");
    check(json::serialize(sixm::launcher::look_pieces_json(pc)) == R"({"hats":"off","shoes":"9F00AA12","tshirts":"1A2B3C4D"})",
          "pieces written as the game and server read them");
    std::string many = "{";
    for (int i = 0; i < 80; ++i) many += (i ? ",\"s" : "\"s") + std::string(1, char('a' + i / 26)) + std::string(1, char('a' + i % 26)) + "\":\"off\"";
    many += "}";
    check(pieces(many.c_str()).size() == sixm::launcher::look_pieces_max, "pieces: at most 64 slots");
    auto ink = [](const char* text) {
        auto v = json::parse(text);
        return v ? sixm::launcher::look_ink_of(&v.value()) : std::vector<std::string>{"?"};
    };
    check(ink(R"(["0c0ffee1","77AA0102","0C0FFEE1","nope",5])") == std::vector<std::string>{"0C0FFEE1", "77AA0102"},
          "ink: ids upper case, in order, each once; others left out");
    check(ink(R"(["10000001","10000002","10000003","10000004","10000005","10000006","10000007","10000008","10000009",)"
              R"("1000000A","1000000B","1000000C","1000000D","1000000E","1000000F","10000010","10000011"])").size() == 16,
          "ink: at most 16");
    check(json::serialize(sixm::launcher::look_ink_json({"0C0FFEE1"})) == R"(["0C0FFEE1"])", "ink written as a list");
    auto v3 = json::parse(R"({"schema":"sixm.look.v1","model":"a","outfit":"F55B4ADD","pieces":{"tshirts":"1A2B3C4D","hats":"off"},)"
                          R"("ink":["0C0FFEE1"],"serial":5,"source":"game"})");
    check(v3 && sixm::launcher::look_pieces_of(v3.value().find("pieces")).size() == 2 &&
              sixm::launcher::look_ink_of(v3.value().find("ink")).size() == 1,
          "the game's v3 file");
    std::printf(failed ? "look_shape: %d failed\n" : "look_shape: passed\n", failed);
    return failed ? 1 : 0;
}
