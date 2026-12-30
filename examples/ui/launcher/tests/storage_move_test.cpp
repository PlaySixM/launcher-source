#include "../storage_move.hpp"
#include <fstream>
#include <cstdio>

namespace fs = std::filesystem;
namespace storage = sixm::launcher::storage;

int main() {
    const auto root = fs::temp_directory_path() / ("sixm-storage-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    if (!fs::create_directory(root)) return 1;
    auto check = [](bool ok) { if (!ok) throw std::runtime_error("storage move regression"); };
    int rc = 0;
    try {
        for (bool same : {true, false}) {
            const auto base = root / (same ? "rename" : "copy");
            const auto from = base / "original", to = base / L"Caf\u00e9 folder";
            fs::create_directories(from / "host");
            std::ofstream(from / "host" / "save") << "keep";
            fs::create_directories(to);
            std::ofstream(to / "desktop.ini") << "shell";
            check(storage::blocker(to).empty());
            std::ofstream(to / "mine.zip") << "private";
            check(storage::blocker(to) == "mine.zip");
            bool failed = false;
            try { storage::move(from, to, same, L"blocked"); } catch (...) { failed = true; }
            check(failed && fs::file_size(to / "mine.zip") == 7 && fs::file_size(from / "host" / "save") == 4);
            fs::remove(to / "mine.zip");
            failed = false;
            try { storage::publish(base / "missing", to, base / "aside"); } catch (...) { failed = true; }
            check(failed && fs::file_size(to / "desktop.ini") == 5 && !fs::exists(base / "aside"));
            check(storage::move(from, to, same, L"success"));
            check(!fs::exists(from) && fs::file_size(to / "host" / "save") == 4 && fs::file_size(to / "desktop.ini") == 5);
        }
        check(storage::move(root / "absent", root / "fresh", false, L"fresh"));
        check(fs::is_directory(root / "fresh"));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        rc = 1;
    }
    fs::remove_all(root);
    return rc;
}
