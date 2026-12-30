// The folder beside the right one (folder_hint.hpp), on empty files in a temporary folder.
#include "../folder_hint.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")

namespace f = sixm::launcher::folders;
namespace fs = std::filesystem;
static int failed = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (!ok) ++failed;
}

int main() {
    const auto top = fs::temp_directory_path() / (L"SixM-folder-hint-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    if (!fs::create_directory(top, ec)) return 1;
    const auto touch = [&](const char* name) {
        fs::create_directories((top / name).parent_path());
        std::ofstream(top / name) << "x";
    };
    touch("LarpCity/bin/larp.exe");
    touch("LarpCity/bin/mods/readme.txt");
    touch("larp-v1.4-amd-rc.4-windows-amd-FULL/Larp/bin/larp.exe");
    touch("dl/vodka-win64/vodka.exe");
    touch("dl/vodka-win64/data/x");
    touch("Kelvaroq/Kelvaroq/native/kelvaroq-engine.exe");
    touch("two/a/vodka.exe");
    touch("two/b/vodka.exe");
    touch("Xbox/GTA VI/Content/game_scarlett_master.exe");
    touch("zip/larp-v1.3.1-windows-FULL.zip");
    touch("empty/readme.txt");
    const f::Stop never = [] { return false; };
    const auto offers = [&](const char* kind, const char* chosen, const char* right) {
        const auto h = f::search(kind, top / chosen, never);
        return !h.text.empty() && h.path == (top / right).make_preferred();
    };
    const auto says = [&](const char* kind, const char* chosen, const char* words) {
        const auto h = f::search(kind, top / chosen, never);
        return h.path.empty() && h.text.find(words) != std::string::npos;
    };
    check(f::search("larp", top / "LarpCity", never).text.empty() && f::search("vodka", top / "dl/vodka-win64", never).text.empty() &&
              f::search("game", top / "Xbox/GTA VI/Content", never).text.empty(), "the right folders need no hint");
    check(offers("larp", "LarpCity/bin", "LarpCity"), "LarpCity's bin: its parent");
    check(offers("larp", "LarpCity/bin/mods", "LarpCity"), "a folder inside bin");
    check(offers("larp", "larp-v1.4-amd-rc.4-windows-amd-FULL", "larp-v1.4-amd-rc.4-windows-amd-FULL/Larp"), "the folder Windows made around LarpCity's ZIP");
    check(offers("larp-amd", "LarpCity/bin", "LarpCity"), "larp-amd has the same layout");
    check(offers("vodka", "dl", "dl/vodka-win64"), "the folder around VODKA");
    check(offers("vodka", "dl/vodka-win64/data", "dl/vodka-win64"), "a folder inside VODKA");
    check(offers("game", "Xbox", "Xbox/GTA VI/Content") && offers("game", "Xbox/GTA VI", "Xbox/GTA VI/Content"), "the folders around the game");
    check(offers("other-port", "Kelvaroq", "Kelvaroq/Kelvaroq") && offers("other-port", "Kelvaroq/Kelvaroq/native", "Kelvaroq/Kelvaroq"), "the folder around another port, and one inside it");
    check(says("other-port", "empty", "the folder of your port"), "no port here: what to look for");
    check(says("vodka", "two", "more than one"), "two copies: nothing is guessed");
    check(says("game", "LarpCity", "host folder") && says("game", "LarpCity/bin", "host folder") && says("game", "dl/vodka-win64", "host folder"), "host chosen as game");
    check(says("vodka", "Xbox/GTA VI/Content", "game folder") && says("larp", "Xbox/GTA VI/Content", "game folder"), "game chosen as host");
    check(says("larp", "zip", "Extract"), "only the ZIP");
    fs::create_directories(top / "sixm" / "launcher" / "Hosts" / "install-2" / "Larp" / "bin");
    check(says("larp", "sixm/launcher/Hosts/install-2/Larp", "own copy") && says("larp", "sixm/launcher/Hosts/install-2", "own copy"), "SixM's own copy without its program");
    check(!f::own_copy(L"D:\\SixM\\hosts\\Launcher") && !f::own_copy(L"D:\\games\\Launcher\\hosts"), "folders with similar names are not SixM's copy");
    touch("source/Cargo.toml");
    check(says("larp", "source", "source code") && says("vodka", "source", "source code"), "a port's source download");
    check(says("vodka", "empty", "vodka.exe") && says("larp", "empty", "bin\\larp.exe") && says("game", "empty", "game_scarlett_master.exe"), "nothing here: what to look for");
    check(f::search("custom", top / "empty", never).text.empty() && f::search("vodka", top / "missing", never).text.empty() && f::search("vodka", {}, never).text.empty(), "no hint without a known layout or a folder");

    // A big disk folder: 200 folders of 4 each, the right one last. In time it is found; out of time only the plain text.
    for (int i = 0; i < 200; ++i)
        for (int j = 0; j < 4; ++j) fs::create_directories(top / "big" / (L"d" + std::to_wstring(1000 + i)) / std::to_wstring(j));
    touch("big/d1199/3/vodka.exe");
    const auto t1 = std::chrono::steady_clock::now();
    const auto full = f::search("vodka", top / "big", never);
    std::printf("  1000 folders searched in %lld ms\n", static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t1).count()));
    check(full.path == top / "big" / "d1199" / "3", "a large tree: found");
    check(f::search("larp", top / "LarpCity/bin", [] { return true; }).path.empty(), "no time left: the plain text");
    int asked = 0;
    const auto cut = f::search("vodka", top / "big", [&] { return ++asked > 300; });
    check(cut.path.empty() && cut.text == f::plain("vodka").text && asked < 320, "out of time: the plain text, and the search ends there");
    asked = 0;
    touch("big/d1000/0/vodka.exe");
    const auto half = f::search("vodka", top / "big", [&] { return ++asked > 300; });
    check(half.path.empty() && half.text == f::plain("vodka").text, "one match but not everything looked at: nothing is offered");
    const auto t0 = std::chrono::steady_clock::now();
    f::search("vodka", top / "big", [&] { return std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(20); });
    check(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(1), "a time limit ends a search");

    // One search for each choice, off this thread; an answer for an older choice is dropped.
    {
        f::Hints hints;
        std::vector<std::uint64_t> started;
        const auto start = [&](std::uint64_t t) { started.push_back(t); };
        const auto a = top / "dl", b = top / "two";
        const f::Hint found{"further in", a / "vodka-win64"}, other{"more than one", {}};
        check(hints.get("1 host", "vodka", a, false, start).text == f::plain("vodka").text && started.size() == 1, "a new choice: the plain text at once, one search");
        for (int i = 0; i < 50; ++i) hints.get("1 host", "vodka", a, false, start);
        check(started.size() == 1, "shown fifty times: still one search");
        hints.get("1 host", "vodka", b, false, start);
        check(started.size() == 2 && !hints.finish("1 host", started[0], found) && hints.get("1 host", "vodka", b, false, start).path.empty(),
              "the late answer for the older choice is dropped");
        check(hints.finish("1 host", started[1], other) && hints.get("1 host", "vodka", b, false, start).text == "more than one" && started.size() == 2,
              "the answer for this choice is kept");
        check(!hints.finish("1 host", started[1], other), "the same answer again is not news");
        hints.get("1 host", "larp", b, false, start);
        check(started.size() == 3, "another host: a new search");
        hints.forget("1 host");
        check(!hints.finish("1 host", started[2], found), "an answer after Browse is dropped");
        hints.get("1 host", "larp", b, false, start);
        check(started.size() == 4, "Browse again: a new search, also for the same folder");
        check(hints.get("1 host", "vodka", top / "dl/vodka-win64", f::matches("vodka", top / "dl/vodka-win64"), start).text.empty() && started.size() == 4, "the right folder: nothing to say or search");
        check(hints.get("1 game", "game", L"\\\\server\\share\\games", false, start).text == f::plain("game").text && started.size() == 4, "a network share: the plain text, no search");
    }
    check(!f::searchable(L"Z:\\games", [](LPCWSTR) -> UINT { return DRIVE_REMOTE; }) && f::searchable(L"D:\\games", [](LPCWSTR) -> UINT { return DRIVE_FIXED; }),
          "a mapped network drive is not searched, a disk is");
    fs::remove_all(top, ec);
    std::printf(failed ? "%d failed\n" : "folder hints passed\n", failed);
    return failed ? 1 : 0;
}
