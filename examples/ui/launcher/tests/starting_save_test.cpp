// Starting save (starting_save.hpp): which ZIP entries are accepted and where they go, and backing up, installing and
// restoring in a temporary prepared copy. No download (the ZIP's files are built here).
#include "../starting_save.hpp"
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

namespace fs = std::filesystem;
using namespace sixm::launcher::starting_save;

static std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
static void put(const fs::path& p, const std::string& body) { (void)write_file(p, body); }

int main() {
    const std::string slot(kSlot);
    // ---- entries -----------------------------------------------------------------------------------------------------
    check(classify(slot + "Player~333dc56ddffd8ea0/v84/0") == Entry::save, "a Player container file");
    check(classify(slot + "SARC0015~1234567890abcdef/v490/manifest") == Entry::save, "a SARC manifest");
    check(classify("storage/GA411_1") == Entry::photo, "a storage photo");
    check(classify("storage/settings/settings.xml") == Entry::skip, "the console graphics settings are not taken");
    check(classify("storage/cloudcache/") == Entry::skip && classify("saves/") == Entry::skip, "folder entries skipped");
    check(classify(slot + "Player~333dc56ddffd8ea0/v84/evil.exe") == Entry::refuse, "an unexpected file is refused");
    check(classify(slot + "../../../x/v1/0") == Entry::refuse && classify("saves\\x") == Entry::refuse, "traversal refused");
    check(classify("saves/0009000000000002/00000000-0000-0000-0000-00007952987a/Player~333dc56ddffd8ea0/v1/0") == Entry::refuse,
          "another user slot is refused");
    check(classify(slot + "Player~XYZ/v1/0") == Entry::refuse && classify(slot + "SARC15~1234567890abcdef/v1/0") == Entry::refuse,
          "container names are checked");
    check(classify("storage/notes.txt") == Entry::refuse, "storage takes photos only");
    check(replaced_container("SARC0003~1234567890abcdef.new") && replaced_container("Player~1") &&
              !replaced_container("SettingsProfileSettings~0b4e25fca06268d0"),
          "the player's in-game settings container is kept");
    check(storage_photo("GA811_12") && !storage_photo("GA_1") && !storage_photo("settings"), "photo names");
    check(backup_name(0) == "19700101-000000" && backup_name(1797504000) == "20261217-104000", "backup names sort by time");
    {
        Files ok = {{slot + "Player~333dc56ddffd8ea0/v1/0", "p"}, {slot + "SARC0000~1234567890abcdef/v1/0", "s"}};
        std::string why;
        check(check(ok, why), "a complete save passes");
        Files half = {{slot + "Player~333dc56ddffd8ea0/v1/0", "p"}};
        check(!check(half, why), "a save without SARC containers is refused");
        ok.push_back({"run.bat", "x"});
        check(!check(ok, why), "one unexpected file refuses the ZIP");
    }
    for (const auto& s : saves())  // service.json starting_saves: none in a neutral build
        check(find(s.id) == &s && std::string(s.sha256).size() == 64 && std::string(s.url).rfind("https://", 0) == 0, "a starting save is pinned");
    check(!find("chapter-9"), "an unknown starting save");

    // ---- is there a story save (names only) -----------------------------------------------------------------------
    {
        std::error_code e;
        const fs::path base = fs::temp_directory_path() / ("sixm_story_test_" + std::to_string(std::time(nullptr)));
        const fs::path in = data_dir(base) / fs::path(slot);
        check(story(base) == Story::unknown, "no saves folder: unknown, never a warning");
        fs::create_directories(in, e);
        check(story(base) == Story::unknown, "an empty saves folder: unknown");
        put(in / "SomethingNew~0123456789abcdef" / "v1" / "manifest", "m");
        check(story(base) == Story::unknown, "a layout SixM does not know: unknown");
        put(in / "SettingsProfileSettings~0123456789abcdef" / "v3" / "manifest", "m");
        check(story(base) == Story::no, "only the in-game settings: no story save");
        put(in / "Player~333dc56ddffd8ea0" / "v1" / "manifest", "m");
        put(in / "SARC0000~1234567890abcdef" / "v1" / "manifest", "");
        check(story(base) == Story::no, "an empty story container is not a save");
        int asked = 0;
        check(story(base, [&] { return ++asked > 3; }) == Story::unknown && asked == 4, "out of time: unknown, and the check ends there");
        put(in / "SARC0000~1234567890abcdef" / "v2" / "manifest", "m");
        check(story(base) == Story::yes, "a story save");
        fs::remove_all(base, e);
    }

    // ---- back up, install, restore in a temporary prepared copy ---------------------------------------------------
    std::error_code ec;
    const fs::path top = fs::temp_directory_path() / ("sixm_starting_save_test_" + std::to_string(std::time(nullptr)));
    const fs::path root = top / "hosts" / "install-1";
    fs::remove_all(top, ec);
    check(backups_dir(root) == top / "save-backups" / "install-1", "backups sit beside the prepared copies, not in one");
    const fs::path data = data_dir(root), mine = data / fs::path(slot);
    put(mine / "Player~333dc56ddffd8ea0/v900/0", "my player");
    put(mine / "SARC0014~aaaaaaaaaaaaaaaa/v12/0", "my sarc 14");
    put(mine / "SARC0015~bbbbbbbbbbbbbbbb/v1151/0", "my sarc 15");
    put(mine / "SettingsProfileSettings~0b4e25fca06268d0/v3/0", "my settings");
    put(data / "storage/GA1_1", "my photo");
    put(data / "storage/settings/settings.xml", "my graphics");

    std::string why;
    const fs::path backup = back_up(root, 1797504000, why);
    check(!backup.empty() && read(backup / fs::path(slot) / "SARC0015~bbbbbbbbbbbbbbbb/v1151/0") == "my sarc 15",
          "the backup holds the player's save");
    check(read(backup / "storage/settings/settings.xml") == "my graphics", "and storage");

    const Files chapter = {{slot + "Player~333dc56ddffd8ea0/v84/0", "chapter player"},
                           {slot + "SARC0015~bbbbbbbbbbbbbbbb/v490/0", "chapter sarc 15"},
                           {"storage/GA411_1", "chapter photo"},
                           {"storage/settings/settings.xml", "console graphics"}};
    check(install(root, chapter, why), "the chapter save installs");
    check(read(mine / "Player~333dc56ddffd8ea0/v84/0") == "chapter player" && !fs::exists(mine / "Player~333dc56ddffd8ea0/v900"),
          "the player's container is replaced, not merged (no newer version left)");
    check(!fs::exists(mine / "SARC0014~aaaaaaaaaaaaaaaa"), "a container the chapter lacks is removed");
    check(read(mine / "SettingsProfileSettings~0b4e25fca06268d0/v3/0") == "my settings", "in-game settings kept");
    check(read(data / "storage/GA411_1") == "chapter photo" && !fs::exists(data / "storage/GA1_1"), "photos replaced");
    check(read(data / "storage/settings/settings.xml") == "my graphics", "the player's graphics kept");

    check(backups(root).size() == 1 && backups(root).front() == backup, "one backup listed");
    check(restore(root, backup, why), "restore");
    check(read(mine / "SARC0015~bbbbbbbbbbbbbbbb/v1151/0") == "my sarc 15" && read(mine / "SARC0014~aaaaaaaaaaaaaaaa/v12/0") == "my sarc 14" &&
              !fs::exists(mine / "Player~333dc56ddffd8ea0/v84"),
          "restore brings the player's save back exactly");
    check(read(data / "storage/GA1_1") == "my photo" && !fs::exists(data / "storage/GA411_1"), "and the photos");

    for (int i = 0; i < 7; ++i) (void)back_up(root, 1797504000 + 100 * (i + 1), why, 5);
    check(backups(root).size() == 5, "only the newest five backups are kept");
    check(!restore(root, backups_dir(root) / "missing", why), "a missing backup is refused");

    fs::remove_all(top, ec);
    if (failures) return 1;
    std::printf("starting save: all checks passed\n");
    return 0;
}
