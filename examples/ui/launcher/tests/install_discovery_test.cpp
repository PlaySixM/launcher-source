#include "../install_discovery.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

namespace d = sixm::launcher::discovery;
namespace fs = std::filesystem;
int main() {
    const std::string marker = "VODKA-BUILD-ID:da4549a76632-20261110222222;";
    for (size_t split=0; split<=marker.size(); ++split) {
        std::istringstream input(std::string(65536 - split, 'x') + marker + marker);
        if (d::build_id(input) != "da4549a76632") return 2;
    }
    std::istringstream conflict(marker + std::string(65536, 'x') + "VODKA-BUILD-ID:0123456789ab-20261110222222;");
    std::istringstream malformed("VODKA-BUILD-ID:da4549a76632-2026111022222x;");
    if (!d::build_id(conflict).empty() || !d::build_id(malformed).empty()) return 3;
    const auto base = fs::temp_directory_path() / (L"SixM-discovery-fixtures-" + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(base)) return 1;
    const auto touch = [&](const fs::path& path) {
        fs::create_directories((base/path).parent_path());
        std::ofstream(base/path) << "fixture";
    };
    touch("other/library/version 1/VODKA.EXE");
    touch("other/library/version 2/vodka.exe");
    touch("another/host/bin/larp.exe");
    touch("another/larp-v1.3.1-windows-FULL.zip");
    touch("unusual/place/title/Content/game_scarlett_master.exe");
    touch("long/path/to/my/unpacked/release/vodka.exe");
    touch("other/cache/bin/larp.exe");
    touch("other/copied/hosts/private/vodka.exe");
    touch("root/vodka-updater.exe");
    touch("another/Coroq/native/coroq-engine.exe");
    touch("another/tequila/runner/bin/larp.exe");
    touch("another/lmb/larp-launcher.exe");
    touch("another/lmb/release-manifest.json");
    touch("another/tool/release-manifest.json");
    // Ports with LarpCity's program name: one port each, never LarpCity too (2026-12-29).
    for (const char* file : {"golden/GoldenHour.exe", "golden/bin/larp.exe", "golden/bin/hustler_game.dll", "ryuki/RYUKI.exe", "ryuki/Larp/bin/larp.exe",
                             "arc/arc-cointosser/bin/larp.exe", "arc/arc-cointosser/bin/hustler_game.dll", "hyper/Hyperport.exe"})
        touch(fs::path("another")/file);
    const auto excluded=base/"other/copied/hosts";
    const auto a=d::scan({base,base,base/"other"},false,{excluded});
    const auto b=d::scan({base},true,{excluded});
    const bool success = !a.limited && !b.limited && a.vodka.size()==2 && b.vodka.size()==3 &&
        a.larp.size()==1 && a.larp.front()==base/"another/host" && a.ports.size()==7 && b.ports.size()==7 && a.games.size()==1 &&
        b.games.size()==1 && a.archives.size()==1 && !d::safe(L"relative") &&
        !d::safe(L"\\\\server\\share") && !d::safe(base/"other/../another") &&
        !d::regular(base/"another") && d::regular(base/"other/library/version 2/vodka.exe");
    std::cout << "automatic: " << a.vodka.size() << " VODKA, " << a.larp.size() << " LarpCity, "
              << a.games.size() << " game, " << a.ports.size() << " other ports. Deep: " << b.vodka.size() << " VODKA\n";
    if (base.parent_path()==fs::temp_directory_path() && d::safe(base)) fs::remove_all(base);
    return success ? 0 : 1;
}
