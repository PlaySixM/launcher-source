// C017: the mod library without a window. Every package here is synthetic: built in memory by this test,
// holding text only. Nothing is run, and nothing outside a temporary folder is touched.
#include "../mods.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "mods_test_data.inc"

namespace fs = std::filesystem;
namespace mods = sixm_launcher::mods;
namespace json = msix::ui::json;
using json::Value;

namespace {
int g_failed = 0, g_checks = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        ++g_checks;                                                                       \
        if (!(cond)) {                                                                    \
            ++g_failed;                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                                 \
    } while (0)

std::uint32_t crc32(const std::string& s) {
    std::uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : s) {
        c ^= b;
        for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return c ^ 0xFFFFFFFFu;
}

// A minimal ZIP writer, so each malformed case is exactly what it claims to be.
struct Entry {
    std::string name, data;   // data as stored (compressed when method 8)
    std::uint16_t method = 0, flags = 0x0800, made_by = 20;
    std::uint32_t crc = 0, usize = 0, external = 0;
    bool fix = true;          // compute crc/usize from data (method 0)
};
Entry stored(std::string name, std::string data) {
    Entry e;
    e.name = std::move(name);
    e.data = std::move(data);
    return e;
}
Entry deflated(std::string name, const unsigned char* d, std::size_t n, const std::string& plain) {
    Entry e;
    e.name = std::move(name);
    e.data.assign(reinterpret_cast<const char*>(d), n);
    e.method = 8;
    e.crc = crc32(plain);
    e.usize = static_cast<std::uint32_t>(plain.size());
    e.fix = false;
    return e;
}
void put16(std::string& s, unsigned v) { s += static_cast<char>(v & 0xFF), s += static_cast<char>((v >> 8) & 0xFF); }
void put32(std::string& s, std::uint32_t v) { put16(s, v & 0xFFFF), put16(s, v >> 16); }
std::string zip(std::vector<Entry> entries, bool overlap = false) {
    std::string out, dir;
    std::vector<std::uint32_t> offsets;
    for (auto& e : entries) {
        if (e.fix) e.crc = crc32(e.data), e.usize = static_cast<std::uint32_t>(e.data.size());
        offsets.push_back(static_cast<std::uint32_t>(out.size()));
        put32(out, 0x04034b50u), put16(out, 20), put16(out, e.flags), put16(out, e.method), put16(out, 0), put16(out, 0);
        put32(out, e.crc), put32(out, static_cast<std::uint32_t>(e.data.size())), put32(out, e.usize);
        put16(out, static_cast<unsigned>(e.name.size())), put16(out, 0);
        out += e.name;
        out += e.data;
    }
    if (overlap && offsets.size() > 1) offsets[1] = offsets[0];
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        put32(dir, 0x02014b50u), put16(dir, e.made_by), put16(dir, 20), put16(dir, e.flags), put16(dir, e.method), put16(dir, 0), put16(dir, 0);
        put32(dir, e.crc), put32(dir, static_cast<std::uint32_t>(e.data.size())), put32(dir, e.usize);
        put16(dir, static_cast<unsigned>(e.name.size())), put16(dir, 0), put16(dir, 0), put16(dir, 0), put16(dir, 0);
        put32(dir, e.external), put32(dir, offsets[i]);
        dir += e.name;
    }
    const auto cd = static_cast<std::uint32_t>(out.size());
    out += dir;
    put32(out, 0x06054b50u), put16(out, 0), put16(out, 0), put16(out, static_cast<unsigned>(entries.size())), put16(out, static_cast<unsigned>(entries.size()));
    put32(out, static_cast<std::uint32_t>(dir.size())), put32(out, cd), put16(out, 0);
    return out;
}
void write(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(data.data(), static_cast<std::streamsize>(data.size()));
}
std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
bool has(const mods::Inspection& in, const char* code) {
    for (const auto& f : in.findings)
        if (f.code == code) return true;
    return false;
}
std::string manifest(const std::string& id, const std::string& version, const std::string& extra = "") {
    return R"({"schema":"sixm.mod.v1","id":")" + id + R"(","name":"Synthetic )" + id + R"(","version":")" + version +
           R"(","author":"SixM tests","category":"camera","licence":"MIT","source":"https://example.invalid/)" + id +
           R"(","hosts":[{"host":"larp","versions":["1.3.0"]}],"game_builds":["1.0.2.1"],"multiplayer":true)" + extra + "}";
}
const char* kPlugin = "synthetic plugin bytes: text, not a program";
} // namespace

int wmain(int argc, wchar_t** argv) {
    // Read-only report for one package: what the launcher's inspection says. Nothing is extracted or run.
    if (argc == 3 && std::wstring(argv[1]) == L"--inspect") {
        const auto in = mods::inspect(argv[2]);
        Value v = mods::inspection_json(in);
        v.set("files", static_cast<int>(in.files.size()));
        Value plugins = Value::array();
        for (const auto& f : in.files)
            if (f.role == "plugin" || f.role == "program" || f.role == "script")
                plugins.push(Value::object({{"path", f.path}, {"role", f.role}, {"size", static_cast<double>(f.size)}, {"sha256", f.sha256}}));
        v.set("code_files", plugins);
        std::printf("%s\n", json::serialize(v).c_str());
        return 0;
    }
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const fs::path root = fs::path(tmp) / (L"sixm-c017-test-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(root);
    const fs::path in = root / L"downloads", store = root / L"profile" / L"mods" / L"store", libfile = root / L"profile" / L"mods" / L"library.json";
    fs::create_directories(in);
    fs::create_directories(store);
    std::string why;

    // ---- paths ------------------------------------------------------------------------------
    for (const char* bad : {"../evil.dll", "a/../../b", "/abs.dll", "C:/x.dll", "a\\b.dll", "CON.txt", "lpt1", "a/./b", "dot.", "space ", "a//b", "x:ads", "q?.txt"})
        CHECK(!mods::safe_relative_path(bad, why));
    for (const char* good : {"plugin.asi", "data/config.ini", "LICENSE", "deep/a/b/c.txt", "named.v2.json"}) CHECK(mods::safe_relative_path(good, why));
    CHECK(!mods::safe_relative_path(std::string(13 * 2, 'a').insert(0, "a/b/c/d/e/f/g/h/i/j/k/l/m/"), why)); // depth
    CHECK(mods::role_of("x/Plugin.ASI") == "plugin");
    CHECK(mods::role_of("setup.exe") == "program");
    CHECK(mods::role_of("install.ps1") == "script");
    CHECK(mods::role_of("open.lnk") == "script");
    CHECK(mods::role_of("inner.zip") == "archive");

    // ---- a valid package: deflate (dynamic, fixed, stored blocks) and stored entries ----------
    const std::string good = zip({stored("sixm-mod.json", manifest("example.camera", "1.0.0")), stored("example-camera.asi", kPlugin),
                                  deflated("README.md", kReadmeDeflate, sizeof(kReadmeDeflate), kReadmeText),
                                  deflated("notes/fixed.txt", kFixedDeflate, sizeof(kFixedDeflate), kFixedText),
                                  deflated("notes/stored.txt", kStoredDeflate, sizeof(kStoredDeflate), kStoredText)});
    write(in / L"example-camera.sixmod", good);
    {
        const auto r = mods::inspect(in / L"example-camera.sixmod");
        CHECK(r.kind == "zip");
        CHECK(!r.blocked());
        CHECK(r.files.size() == 5);
        CHECK(r.manifest && r.manifest->id == "example.camera");
        CHECK(r.payload == "host-plugin");
        CHECK(r.unpacked == std::strlen(kReadmeText) + std::strlen(kFixedText) + std::strlen(kStoredText) + std::strlen(kPlugin) + manifest("example.camera", "1.0.0").size());
        CHECK(has(r, "native_code"));
    }

    // ---- refused archives ----------------------------------------------------------------------
    struct Case {
        const char* name;
        std::string data;
        const char* code;
    };
    Entry bomb = deflated("zeros.bin", kBombDeflate, sizeof(kBombDeflate), "");
    bomb.usize = kBombSize;
    bomb.crc = 0; // never reached: refused on its ratio before unpacking
    Entry enc = stored("secret.txt", "x");
    enc.flags |= 1;
    Entry method = stored("lzma.txt", "x");
    method.method = 14;
    Entry link = stored("link", "../../Windows/System32");
    link.made_by = (3 << 8) | 20;
    link.external = 0120777u << 16;
    Entry badcrc = stored("bad.txt", "payload");
    badcrc.fix = false;
    badcrc.crc = 0x1234;
    badcrc.usize = 7;
    Entry lying = deflated("lie.txt", kFixedDeflate, sizeof(kFixedDeflate), kFixedText);
    lying.usize = 5; // says 5 bytes, unpacks to more
    Entry nonutf = stored("caf\xe9.txt", "x");
    nonutf.flags = 0;
    std::vector<Case> cases = {
        {"traversal", zip({stored("../evil.asi", kPlugin)}), "path"},
        {"absolute", zip({stored("/evil.asi", kPlugin)}), "path"},
        {"drive", zip({stored("C:/evil.asi", kPlugin)}), "path"},
        {"backslash", zip({stored("..\\evil.asi", kPlugin)}), "path"},
        {"device", zip({stored("aux.asi", kPlugin)}), "path"},
        {"duplicate", zip({stored("A.txt", "1"), stored("a.txt", "2")}), "duplicate"},
        {"program", zip({stored("Z-ROX.exe", "MZ synthetic"), stored("readme.txt", "x")}), "program"},
        {"script", zip({stored("install.ps1", "Write-Host synthetic"), stored("x.asi", kPlugin)}), "script"},
        {"shortcut", zip({stored("run.lnk", "x")}), "script"},
        {"protected", zip({stored("ViceHook.dll", kPlugin)}), "protected"},
        {"protected-nested", zip({stored("mods/sixm-larp-callback.asi", kPlugin)}), "protected"},
        {"bomb", zip({bomb}), "ratio"},
        {"encrypted", zip({enc}), "encrypted"},
        {"method", zip({method}), "method"},
        {"symlink", zip({link}), "link"},
        {"checksum", zip({badcrc}), "archive"},
        {"larger-than-declared", zip({lying}), "archive"},
        {"charset", zip({nonutf}), "path"},
        {"overlap", zip({stored("a.txt", "aaaa"), stored("b.txt", "bbbb")}, true), "archive"},
        {"truncated", good.substr(0, good.size() / 2), "archive"},
        {"empty", zip({}), "empty"},
    };
    for (const auto& c : cases) {
        const fs::path p = in / (std::wstring(L"case-") + std::wstring(c.name, c.name + std::strlen(c.name)) + L".zip");
        write(p, c.data);
        const auto r = mods::inspect(p);
        const bool ok = r.blocked() && has(r, c.code);
        if (!ok) std::fprintf(stderr, "  case %s: blocked=%d, expected %s\n", c.name, r.blocked(), c.code);
        CHECK(ok);
    }
    {   // the entry limit
        std::vector<Entry> many;
        for (int i = 0; i < 12; ++i) many.push_back(stored("f" + std::to_string(i) + ".txt", "x"));
        write(in / L"many.zip", zip(many));
        mods::Limits small;
        small.max_entries = 10;
        CHECK(mods::inspect(in / L"many.zip", small).blocked());
        CHECK(!mods::inspect(in / L"many.zip").blocked());
    }

    // ---- manifests ----------------------------------------------------------------------------
    CHECK(!mods::parse_manifest(R"({"schema":"sixm.mod.v1","id":"x","name":"X","version":"1","command":"calc.exe"})", why));
    CHECK(!mods::parse_manifest(R"({"schema":"sixm.mod.v2","id":"x","name":"X","version":"1"})", why));
    CHECK(!mods::parse_manifest(R"({"schema":"sixm.mod.v1","id":"../x","name":"X","version":"1"})", why));
    CHECK(!mods::parse_manifest(R"({"schema":"sixm.mod.v1","id":"x","name":"X","version":"1","source":"http://plain.example"})", why));
    CHECK(mods::parse_manifest(manifest("ok.mod", "2.0.0"), why).has_value());
    // A source link is handed to the browser: quotes, spaces and other escapes are refused.
    // (JSON text: \" is a quote and \\ a backslash once parsed; each case must fail on its source, not its JSON.)
    for (const char* src : {R"(https://example.invalid/a\" --flag)", "https://example.invalid/a b", R"(https://example.invalid\\x)", "https://@evil/x", "https:///x"}) {
        why.clear();
        CHECK(!mods::parse_manifest(std::string(R"({"schema":"sixm.mod.v1","id":"x","name":"X","version":"1","source":")") + src + R"("})", why));
        CHECK(why.find("source") != std::string::npos);
    }

    // ---- import, duplicates, originals untouched ------------------------------------------------
    mods::Library lib;
    mods::load(lib, libfile);
    CHECK(lib.presets.size() == 4 && lib.presets[0].id == "clean" && lib.presets[0].locked);
    const std::string original_before = read(in / L"example-camera.sixmod");
    mods::Record cam;
    bool dup = false;
    CHECK(mods::import_package(lib, in / L"example-camera.sixmod", store, 1000, cam, dup, why));
    CHECK(!dup && cam.stored && cam.security == "no_problem_found");
    CHECK(fs::exists(store / cam.lid / L"example-camera.asi"));
    CHECK(read(store / cam.lid / L"README.md") == kReadmeText);
    CHECK(read(in / L"example-camera.sixmod") == original_before);
    mods::Record again;
    CHECK(mods::import_package(lib, in / L"example-camera.sixmod", store, 2000, again, dup, why) && dup && again.lid == cam.lid);
    CHECK(lib.records.size() == 1);
    // A blocked package is recorded, quarantined, and nothing of it is kept.
    mods::Record zrox;
    CHECK(mods::import_package(lib, in / L"case-program.zip", store, 3000, zrox, dup, why));
    CHECK(zrox.security == "blocked" && !zrox.stored && zrox.stage == "quarantined" && !fs::exists(store / zrox.lid));
    // Importing from inside the library is refused.
    CHECK(!mods::import_package(lib, store / cam.lid, store, 3500, again, dup, why));
    // A folder package, with the same id/version as another package but different bytes.
    write(in / L"folder-mod" / L"sixm-mod.json", manifest("example.camera", "1.0.0"));
    write(in / L"folder-mod" / L"example-camera.asi", "different synthetic bytes");
    mods::Record folder;
    CHECK(mods::import_package(lib, in / L"folder-mod", store, 4000, folder, dup, why));
    CHECK(folder.inspection.kind == "folder" && folder.security == "review_required");
    bool same_version = false;
    for (const auto& f : folder.inspection.findings) same_version |= f.code == "same_version_other_bytes";
    CHECK(same_version);
    // A plain plugin with no manifest needs review.
    write(in / L"loose.asi", kPlugin);
    mods::Record loose;
    CHECK(mods::import_package(lib, in / L"loose.asi", store, 5000, loose, dup, why));
    CHECK(loose.security == "review_required" && loose.inspection.kind == "file");

    // ---- compatibility --------------------------------------------------------------------------
    mods::Target larp{"install-1", "larp", "1.3.0", "1.0.2.1"}, larp_old{"install-1", "larp", "1.2.0", ""}, vodka{"install-2", "vodka", "", ""},
        whiplash{"install-3", "whiplash", "", ""}, other_build{"install-1", "larp", "1.3.0", "1.0.3.0"};
    CHECK(mods::assess(*mods::find(lib, cam.lid), larp, lib).state == "experimental"); // declared, never "compatible" without SixM evidence
    CHECK(mods::assess(*mods::find(lib, cam.lid), larp, lib).evidence == "declared");
    CHECK(mods::assess(*mods::find(lib, cam.lid), larp_old, lib).state == "unsupported_host");
    CHECK(mods::assess(*mods::find(lib, cam.lid), vodka, lib).state == "unsupported_host");
    CHECK(mods::assess(*mods::find(lib, cam.lid), whiplash, lib).state == "unsupported_host");
    CHECK(mods::assess(*mods::find(lib, cam.lid), other_build, lib).state == "unsupported_build");
    CHECK(mods::assess(*mods::find(lib, zrox.lid), larp, lib).state == "quarantined");
    CHECK(mods::assess(*mods::find(lib, loose.lid), larp, lib).state == "review_required");
    // Dependencies: missing until the package it needs is imported.
    write(in / L"dep.sixmod", zip({stored("sixm-mod.json", manifest("example.addon", "1.0.0", R"(,"dependencies":[{"id":"example.base","version":"1.0.0"}],"conflicts":["example.camera"])")),
                                   stored("addon.asi", kPlugin)}));
    mods::Record addon;
    CHECK(mods::import_package(lib, in / L"dep.sixmod", store, 6000, addon, dup, why));
    CHECK(mods::assess(*mods::find(lib, addon.lid), larp, lib).state == "missing_dependency");
    write(in / L"base.sixmod", zip({stored("sixm-mod.json", manifest("example.base", "1.0.0")), stored("base.asi", kPlugin)}));
    mods::Record base;
    CHECK(mods::import_package(lib, in / L"base.sixmod", store, 7000, base, dup, why));
    CHECK(mods::assess(*mods::find(lib, addon.lid), larp, lib).state == "experimental");

    // ---- presets: conflicts, dependencies in the same preset, approval --------------------------
    auto* fr = mods::find_preset(lib, "freeroam");
    CHECK(fr && !fr->locked);
    const auto item = [&](const mods::Record& r) { return mods::Preset::Item{r.lid, r.inspection.manifest->id, r.inspection.manifest->version, r.inspection.sha256}; };
    for (auto* r : {mods::find(lib, cam.lid), mods::find(lib, addon.lid), mods::find(lib, base.lid)}) r->approval = mods::Approval{true, {"presets"}, 1};
    fr->items = {item(cam), item(addon)};
    {
        const Value chk = mods::preset_check(lib, *fr, larp);
        const auto& items = chk.find("items")->as_array();
        CHECK(items[1].get_string("state") == "conflicting"); // addon conflicts with example.camera in the same preset
        CHECK(chk.get_int("problems") == 1);
    }
    fr->items = {item(addon)};
    CHECK(mods::preset_check(lib, *fr, larp).find("items")->as_array()[0].get_string("state") == "missing_dependency");
    fr->items = {item(base), item(addon)};
    CHECK(mods::preset_check(lib, *fr, larp).get_int("problems") == 0);
    const std::string approvedRows = R"([{"id":"example.base","versions":["1.0.0"],"sha256":[")" + base.inspection.sha256 +
        R"("]},{"id":"example.addon","versions":["1.0.0"],"sha256":[")" + addon.inspection.sha256 + R"("]}])";
    // Export holds identities only; import refuses anything else.
    const std::string exported = mods::export_preset(*fr);
    CHECK(exported.find("downloads") == std::string::npos && exported.find(":\\") == std::string::npos && exported.find("lid") == std::string::npos);
    auto back = mods::parse_preset_file(exported, why);
    CHECK(back && back->items.size() == 2 && back->items[1].lid == addon.lid);
    CHECK(!mods::parse_preset_file(R"({"schema":"sixm.mod-preset.v1","name":"x","mods":[],"command":"x"})", why));
    CHECK(!mods::parse_preset_file(R"({"schema":"sixm.mod-preset.v1","name":"x","mods":[{"id":"a","sha256":"nothex","path":"C:/x"}]})", why));
    CHECK(!mods::parse_preset_file(R"({"schema":"sixm.mod-preset.v1","name":"x","mods":[{"id":"a","sha256":"zz"}]})", why));

    // ---- persistence ------------------------------------------------------------------------------
    lib.assignments["install-1"] = "freeroam";
    CHECK(mods::save(lib, libfile));
    {
        mods::Library again2;
        mods::load(again2, libfile);
        CHECK(again2.records.size() == lib.records.size());
        CHECK(mods::preset_for(again2, "install-1") == "freeroam");
        CHECK(mods::preset_for(again2, "install-9") == "clean");
        CHECK(mods::find_preset(again2, "freeroam")->items.size() == 2);
        CHECK(mods::find(again2, zrox.lid)->security == "blocked" && !mods::find(again2, zrox.lid)->approval.approved);
        CHECK(mods::find(again2, cam.lid)->approval.approved);
    }
    {   // a tampered library: identities and paths that would leave the library are dropped or block the package
        const fs::path tampered = root / L"tampered.json";
        write(tampered, R"({"schema":"sixm.mods.v1","records":[
            {"lid":"m-..\\..\\..\\Windows","name":"x"},
            {"lid":"m-0123456789abcdef","name":"y","source":"https://x.invalid/\" --x","inspection":{"files":[{"path":"../../outside.dll","sha256":")" + std::string(64, 'a') + R"("}]}}],
            "presets":[{"id":"mine","name":"Mine","items":[{"lid":"m-../../x","sha256":"zz"}]}]})");
        mods::Library t;
        mods::load(t, tampered);
        if (t.read_only) std::fprintf(stderr, "  tampered: %s\n", t.load_error.c_str());
        CHECK(t.records.size() == 1 && t.records[0].lid == "m-0123456789abcdef");
        if (t.records.size() != 1) return 1;
        CHECK(t.records[0].source.empty() && t.records[0].security == "blocked" && t.records[0].inspection.files.empty());
        CHECK(mods::find_preset(t, "mine") && mods::find_preset(t, "mine")->items.empty());
    }
    {   // a newer or malformed library is read-only and never overwritten
        const fs::path newer = root / L"newer.json", broken = root / L"broken.json";
        write(newer, R"({"schema":"sixm.mods.v9","records":[]})");
        write(broken, "{not json");
        mods::Library l1, l2;
        mods::load(l1, newer);
        mods::load(l2, broken);
        CHECK(l1.read_only && l2.read_only && !mods::save(l1, newer));
        CHECK(read(newer).find("v9") != std::string::npos);
    }

    // ---- server policies ------------------------------------------------------------------------
    {
        const auto policy = [](const char* text) {
            const auto v = json::parse(text);
            return mods::parse_policy(&v.value());
        };
        const mods::Policy none = mods::parse_policy(nullptr);
        CHECK(!none.advertised && none.mode == "vanilla" && !none.extensions);
        CHECK(mods::policy_check(lib, *mods::find_preset(lib, "clean"), none).get_string("state") == "ok");
        CHECK(mods::policy_check(lib, *fr, none).get_string("state") == "prohibited");
        const mods::Policy vanilla = policy(R"({"schema":"sixm.mod-policy.v1","mode":"vanilla","extensions":true})");
        CHECK(!vanilla.extensions); // vanilla never permits extensions, whatever else it says
        const std::string allow = R"({"mode":"approved","extensions":true,"allowed":)" + approvedRows + "}";
        CHECK(mods::policy_check(lib, *fr, policy(allow.c_str())).get_string("state") == "ok");
        const std::string wrong_hash = R"({"mode":"approved","extensions":true,"allowed":[{"id":"example.base","sha256":[")" + std::string(64, 'a') + R"("]},{"id":"example.addon"}]})";
        CHECK(mods::policy_check(lib, *fr, policy(wrong_hash.c_str())).get_string("state") == "prohibited");
        const auto categories = policy(R"({"mode":"freeroam","extensions":true,"categories":["camera"]})");
        CHECK(mods::policy_check(lib, *fr, categories).get_string("state") == "prohibited");
        mods::Library assets;
        std::string localManifest = manifest("example.settings", "1.0.0");
        localManifest.replace(localManifest.find("true"), 4, "false");
        write(in / L"local.sixmod", zip({stored("sixm-mod.json", localManifest), stored("lens.ini", "zoom=1")}));
        mods::Record settings;
        CHECK(mods::import_package(assets, in / L"local.sixmod", store, 5010, settings, dup, why));
        mods::Preset preset;
        preset.items = {item(settings)};
        CHECK(mods::policy_check(assets, preset, categories).get_string("state") == "ok");
        const auto localRule = R"({"mode":"freeroam","extensions":true,"categories":["camera"],"allowed":[{"id":"example.settings","versions":["9"],"sha256":[")" + settings.inspection.sha256 + R"("]}]})";
        CHECK(mods::policy_check(assets, preset, policy(localRule.c_str())).get_string("state") == "prohibited");
        const auto emptyVersions = R"({"mode":"freeroam","extensions":true,"allowed":[{"id":"example.settings","versions":[],"sha256":[")" + settings.inspection.sha256 + R"("]}]})";
        CHECK(!policy(emptyVersions.c_str()).extensions);
        CHECK(!policy(R"({"schema":"sixm.mod-policy.v9","mode":"freeroam","extensions":true})").extensions);
        write(in / L"asset.sixmod", zip({stored("sixm-mod.json", localManifest), stored("car.ydr", "asset")}));
        mods::Record model;
        CHECK(mods::import_package(assets, in / L"asset.sixmod", store, 5011, model, dup, why));
        preset.items = {item(model)};
        CHECK(mods::policy_check(assets, preset, categories).get_string("state") == "prohibited");
        for (const auto& bad : {std::string("[]"), std::string(R"(["bad"])"), std::string(R"(["bad",")") + base.inspection.sha256 + R"("])"}) {
            const auto invalid = R"({"mode":"freeroam","extensions":true,"categories":["camera"],"allowed":[{"id":"example.base","versions":["1.0.0"],"sha256":)" + bad + "}]}";
            CHECK(!policy(invalid.c_str()).extensions);
            CHECK(mods::policy_check(lib, *fr, policy(invalid.c_str())).get_string("state") == "prohibited");
        }
        std::string mismatch = allow;
        mismatch.replace(mismatch.find(base.inspection.sha256), 64, 64, '0');
        CHECK(mods::policy_check(lib, *fr, policy(mismatch.c_str())).get_string("state") == "prohibited");
        CHECK(mods::policy_check(lib, *fr, policy(R"({"mode":"approved","extensions":true,"categories":["camera"]})")).get_string("state") == "prohibited");
        const mods::Policy junk = policy(R"({"mode":"anything-goes","extensions":true,"allowed":[{"id":"../x"}],"gameplay":["invincibility","x y"]})");
        CHECK(junk.mode == "vanilla" && !junk.extensions && junk.allowed.empty());
        CHECK(mods::policy_json(policy(R"({"mode":"freeroam","extensions":true})")).get_bool("modded"));
    }

    // ---- session preparation and cleanup in a SixM-owned profile --------------------------------
    {
        const fs::path host = root / L"profile" / L"hosts" / L"install-1" / L"Larp", modsdir = host / L"mods";
        write(modsdir / L"ViceHook.dll", "sixm component (synthetic)");
        write(modsdir / L"sixm-larp-callback.asi", "sixm component (synthetic)");
        mods::SessionTarget st{modsdir, root / L"profile" / L"mods" / L"session-install-1.json", {"vicehook.dll", "sixm-larp-callback.asi"}};
        const auto status = json::parse(R"({"mode":"freeroam","extensions":true,"allowed":)" + approvedRows + "}");
        const mods::Policy freeroam = mods::parse_policy(&status.value());
        // Native staging is off by default: nothing is copied.
        CHECK(!mods::native_staging_enabled());
        Value prep = mods::prepare(lib, *fr, larp, freeroam, st, store, why);
        CHECK(prep.find("staged")->as_array().empty() && prep.find("skipped")->as_array().size() == 2);
        // With staging enabled (self-test only), approved permitted packages are copied, never over anything.
        mods::enable_native_staging_for_selftest(true);
        write(modsdir / L"addon.asi", "a file the user put here");
        prep = mods::prepare(lib, *fr, larp, freeroam, st, store, why);
        CHECK(prep.find("staged")->as_array().size() == 1); // base.asi; addon.asi already exists and is left alone
        CHECK(read(modsdir / L"addon.asi") == "a file the user put here");
        CHECK(read(modsdir / L"base.asi") == kPlugin);
        CHECK(read(modsdir / L"ViceHook.dll") == "sixm component (synthetic)");
        CHECK(fs::exists(st.record));
        // A changed staged file is left in place; unknown files are reported; SixM's components are not.
        Value clean = mods::cleanup(st, why);
        CHECK(clean.find("removed")->as_array().size() == 1 && !fs::exists(modsdir / L"base.asi"));
        CHECK(fs::exists(modsdir / L"addon.asi") && fs::exists(modsdir / L"ViceHook.dll"));
        CHECK(clean.find("unknown")->as_array().size() == 1 && clean.find("unknown")->as_array()[0].as_string() == "addon.asi");
        CHECK(!fs::exists(st.record));
        CHECK(clean.get_bool("unexpected_native"));
        write(modsdir / L"winmm.dll", kPlugin);
        write(st.record, R"({"schema":"sixm.mod-session.v1","staged":[{"path":"winmm.dll","sha256":")" +
                         mods::inspect(modsdir / L"winmm.dll").sha256 + R"("}]})");
        clean = mods::cleanup(st, why);
        CHECK(fs::exists(modsdir / L"winmm.dll") && clean.get_bool("unexpected_native"));
        fs::remove(modsdir / L"winmm.dll");
        prep = mods::prepare(lib, *fr, larp, freeroam, st, store, why);
        write(modsdir / L"base.asi", "edited after staging");
        clean = mods::cleanup(st, why);
        CHECK(clean.find("kept")->as_array().size() == 1 && fs::exists(modsdir / L"base.asi"));
        // A package the server does not permit, or one not approved, is never prepared.
        fs::remove(modsdir / L"base.asi");
        fs::remove(modsdir / L"addon.asi");
        mods::find(lib, base.lid)->approval = {};
        prep = mods::prepare(lib, *fr, larp, freeroam, st, store, why);
        CHECK(prep.find("staged")->as_array().size() == 1); // only addon (its dependency's approval is the user's call)
        mods::cleanup(st, why);
        prep = mods::prepare(lib, *fr, larp, mods::parse_policy(nullptr), st, store, why);
        CHECK(prep.find("staged")->as_array().empty());
        // A staged file in use is not forgotten: it stays in the record and goes next time.
        mods::cleanup(st, why);
        mods::find(lib, base.lid)->approval = mods::Approval{true, {"presets"}, 1};
        prep = mods::prepare(lib, *fr, larp, freeroam, st, store, why);
        CHECK(prep.find("staged")->as_array().size() == 2);
        {
            HANDLE busy = CreateFileW((modsdir / L"base.asi").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            clean = mods::cleanup(st, why);
            CHECK(clean.find("kept")->as_array().size() == 1 && clean.find("removed")->as_array().size() == 1 && fs::exists(st.record));
            CloseHandle(busy);
        }
        clean = mods::cleanup(st, why);
        CHECK(clean.find("removed")->as_array().size() == 1 && !fs::exists(st.record) && !fs::exists(modsdir / L"base.asi"));
        mods::enable_native_staging_for_selftest(false);
    }

    // ---- revalidation and removal --------------------------------------------------------------
    write(store / cam.lid / L"example-camera.asi", "tampered");
    CHECK(!mods::revalidate(*mods::find(lib, cam.lid), store, why));
    CHECK(mods::find(lib, cam.lid)->security == "blocked" && !mods::find(lib, cam.lid)->approval.approved);
    CHECK(mods::revalidate(*mods::find(lib, base.lid), store, why) && mods::find(lib, base.lid)->security == "no_problem_found");
    CHECK(mods::remove(lib, cam.lid, store, why));
    CHECK(!fs::exists(store / cam.lid) && !mods::find(lib, cam.lid));
    CHECK(read(in / L"example-camera.sixmod") == original_before); // the original was never touched
    for (const auto& p : lib.presets)
        for (const auto& i : p.items) CHECK(i.lid != cam.lid);

    // ---- JSON for the page -----------------------------------------------------------------------
    {
        const Value v = mods::record_json(*mods::find(lib, base.lid), larp, lib);
        CHECK(v.get_string("original").find("%USERPROFILE%") == 0 || v.get_string("original").find("sixm-c017-test") != std::string::npos);
        CHECK(v.find("lifecycle")->as_array().size() == 8);
        CHECK(v.find("matrix")->as_array().size() == 3);
        const Value found = mods::scan_folder(in);
        CHECK(found.as_array().size() >= 4); // archives, the folder package and the loose plugin
    }

    fs::remove_all(root);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
