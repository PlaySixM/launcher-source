// 0.2.41 graphics card choice: fake adapter lists, the UserGpuPreferences value builder, path normalisation and the
// game-log reader. No window, no DXGI, and an in-memory store: the real registry is never touched.
#include "../gpu_choice.hpp"

#include <cstdio>
#include <string>

using namespace sixm_launcher::gpu;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
constexpr std::uint64_t GiB = 1ull << 30;
Gpu card(const char* name, std::uint32_t vendor, std::uint32_t device, std::uint64_t vram, std::uint64_t luid, int rank,
         std::uint32_t flags = 0) {
    Gpu g;
    g.name = name, g.vendor = vendor, g.device = device, g.subsys = 0x1234, g.vram = vram, g.luid = luid, g.high_rank = rank, g.flags = flags;
    return g;
}
const Gpu basic = card("Microsoft Basic Render Driver", 0x1414, 0x8c, 0, 9, 3, kSoftwareFlag);
} // namespace

int main() {
    std::puts("enumeration");
    {
        // A PC with two cards: RTX 5090 and RX 9070 XT, Windows ranks the Radeon first; plus WARP and a duplicate LUID.
        const auto gpus = usable({card("AMD Radeon RX 9070 XT", 0x1002, 0x7550, 16 * GiB, 2, 0),
                                  card("NVIDIA GeForce RTX 5090", 0x10de, 0x2b85, 32 * GiB, 1, 1), basic,
                                  card("NVIDIA GeForce RTX 5090", 0x10de, 0x2b85, 32 * GiB, 1, 1)});
        check(gpus.size() == 2, "software adapters and repeated LUIDs are dropped");
        check(gpus[0].name == "AMD Radeon RX 9070 XT" && gpus[1].name == "NVIDIA GeForce RTX 5090", "kept in Windows' high-performance order");
        check(gpus[1].id == "10de-2b85-00001234", "id is vendor-device-subsystem, stable across boots (" + gpus[1].id + ")");
        check(suggested(gpus) == gpus[1].id, "two dedicated cards: the one with the most memory is suggested");
        check(host_pick(gpus) == &gpus[0], "the host would take the first dedicated card Windows ranks");
        const Plan a = plan_for(gpus, kAutomatic);
        check(a.preference == 0 && a.exact && a.expected == "AMD Radeon RX 9070 XT", "Automatic writes nothing and names the expected card");
        const Plan n = plan_for(gpus, gpus[1].id);
        check(n.preference == 2 && !n.exact && n.note.find("default high-performance GPU") != std::string::npos,
              "the card Windows does not rank first: High performance plus how to make Windows rank it first");
        const Plan r = plan_for(gpus, gpus[0].id);
        check(r.preference == 2 && r.exact && r.note.empty(), "the card Windows ranks first: High performance, exact");
        const Plan gone = plan_for(gpus, "10de-2684-00000000");
        check(gone.missing && gone.preference == 0, "a card no longer in the PC falls back to Automatic");
    }
    {
        // Laptop: AMD APU first in display order, RTX 4060 ranked first for high performance.
        const auto gpus = usable({card("AMD Radeon(TM) Graphics", 0x1002, 0x164e, 512ull << 20, 5, 1),
                                  card("NVIDIA GeForce RTX 4060 Laptop GPU", 0x10de, 0x28a0, 8 * GiB, 6, 0)});
        check(gpus[0].vendor == 0x10de && !integrated(gpus[0]) && integrated(gpus[1]), "integrated card detected and ranked second");
        check(suggested(gpus).empty(), "one dedicated card: no suggestion");
        const Plan i = plan_for(gpus, gpus[1].id);
        check(i.preference == 1 && !i.exact && !i.note.empty(), "choosing the integrated card: Power saving, with a warning");
        check(plan_for(gpus, gpus[0].id).exact, "choosing the dedicated card: exact");
    }
    {
        const auto gpus = usable({card("NVIDIA GeForce RTX 3080", 0x10de, 0x2206, 10 * GiB, 1, -1),
                                  card("NVIDIA GeForce RTX 3080", 0x10de, 0x2206, 10 * GiB, 2, -1),
                                  card("Intel(R) Arc(TM) A770 Graphics", 0x8086, 0x56a0, 16 * GiB, 3, -1),
                                  card("Intel(R) UHD Graphics 770", 0x8086, 0x4680, 4 * GiB, 4, -1)});
        check(gpus[0].id != gpus[1].id && gpus[1].id.size() > 2 && gpus[1].id.substr(gpus[1].id.size() - 2) == "-2", "identical cards get distinct ids");
        check(!integrated(gpus[2]) && integrated(gpus[3]), "Intel Arc is dedicated, Intel UHD is integrated");
        check(suggested(gpus) == gpus[2].id, "most memory wins the suggestion");
        check(usable({basic}).empty() && host_pick({}) == nullptr && plan_for({}, kAutomatic).expected.empty(), "no hardware card: nothing to choose");
    }

    std::puts("registry value");
    check(with_preference("", 2) == "GpuPreference=2;", "new value");
    check(with_preference("AutoHDREnable=1;GpuPreference=1;SwapEffectUpgradeEnable=0;", 2) ==
              "GpuPreference=2;AutoHDREnable=1;SwapEffectUpgradeEnable=0;", "other fields kept in order");
    check(with_preference("GpuPreference=2;AutoHDREnable=1;", 0) == "AutoHDREnable=1;", "Automatic drops only GpuPreference");
    check(with_preference("GpuPreference=2;", 0).empty(), "nothing left: the value can be deleted");
    check(with_preference(" gpupreference = 1 ;;AppStatus=0", 2) == "GpuPreference=2;AppStatus=0;", "key matched case-insensitively, blank fields dropped");
    check(preference_in("AutoHDREnable=1;GpuPreference=2;") == 2 && preference_in("AppStatus=0;") == 0, "preference read back");

    std::puts("paths");
    check(exe_value_name(L"C:/Users/p/AppData/Local/SixM/Launcher/hosts/install-1/Larp/bin/vodka.exe") ==
              L"C:\\Users\\p\\AppData\\Local\\SixM\\Launcher\\hosts\\install-1\\Larp\\bin\\vodka.exe", "forward slashes");
    check(exe_value_name(L"\\\\?\\c:\\x\\Larp\\bin\\..\\bin\\.\\larp.exe") == L"C:\\x\\Larp\\bin\\larp.exe", "\\\\?\\ prefix, dots, drive letter");
    check(exe_value_name(L"bin\\vodka.exe").empty() && exe_value_name(L"C:\\x\\vodka.dll").empty() && exe_value_name(L"").empty(),
          "relative paths and non-programs are refused");

    std::puts("store");
    {
        MemoryPrefStore store;
        const std::wstring other = L"C:\\Games\\Grand Theft Auto VI\\game\\game_scarlett_master.exe";
        const std::wstring user_set = L"C:\\P\\hosts\\install-2\\Larp\\bin\\vodka.exe";
        store.values[other] = "GpuPreference=2;";
        store.values[user_set] = "GpuPreference=1;";
        const std::wstring a = L"C:\\P\\hosts\\install-1\\Larp\\bin\\vodka.exe";
        const std::wstring b = L"C:\\P\\hosts\\install-1\\Larp\\bin\\larp.exe";
        std::wstring last;
        std::string error;
        check(apply(store, a, 0, last, error) && store.writes == 0 && last.empty(), "Automatic with nothing set by SixM writes nothing");
        std::wstring untouched;
        check(apply(store, user_set, 0, untouched, error) && store.values[user_set] == "GpuPreference=1;",
              "a value the player set themselves is never removed");
        store.values[a] = "AutoHDREnable=1;";
        check(apply(store, a, 2, last, error) && store.values[a] == "GpuPreference=2;AutoHDREnable=1;" && last == a, "set for the copy's program");
        const int writes = store.writes;
        check(apply(store, a, 2, last, error) && store.writes == writes, "unchanged: nothing written (re-applied on Join)");
        check(apply(store, b, 2, last, error) && store.values[a] == "AutoHDREnable=1;" && store.values[b] == "GpuPreference=2;" && last == b,
              "the copy's program changed: the old path loses only SixM's field");
        check(apply(store, b, 0, last, error) && !store.values.count(b) && last.empty(), "back to Automatic: the value SixM made is removed");
        check(store.values[other] == "GpuPreference=2;" && store.values[user_set] == "GpuPreference=1;", "other programs' values are never touched");
        std::wstring lower_case = L"c:\\p\\HOSTS\\install-1\\larp\\bin\\VODKA.EXE";
        check(apply(store, a, 1, lower_case, error) && lower_case == a && store.values[a] == "GpuPreference=1;AutoHDREnable=1;",
              "paths compared case-insensitively, as Windows does");
    }

    std::puts("game log");
    {
        const std::string log =
            "2026-12-15T21:02:07.1Z  INFO larp: starting\n"
            "2026-12-15T21:02:07.448379Z  INFO larp_gpu::host: host device: selected hardware adapter name=\"AMD Radeon RX 9070 XT\" vendor=0x1002 device=0x7550 vram_mib=16304 rdna2=false\n"
            "2026-12-15T21:05:07.448379Z  INFO larp_gpu::host: host device: selected hardware adapter name=\"NVIDIA GeForce RTX 5090\" vendor=0x10de device=0x2b85 vram_mib=32607 rdna2=false\r\n"
            "2026-12-15T21:05:08Z  INFO later line\n";
        const auto u = used_from_log(log);
        check(u && u->name == "NVIDIA GeForce RTX 5090" && u->vendor == "0x10de" && u->vram_mib == 32607, "the last start's card is read");
        check(!used_from_log("INFO nothing here\n") && !used_from_log(""), "no adapter line: nothing");
        check(used_from_log("host device: selected hardware adapter name=\"A \\\"B\\\"\" vendor=0x10de")->name == "A \"B\"", "escaped quotes");
    }

    std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "passed", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
