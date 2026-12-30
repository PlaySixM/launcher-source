#include "hosting.hpp"
#include "verified_files.hpp"
#include <objbase.h>
#include <fstream>
#include <iterator>

namespace sixm_launcher {
namespace fs = std::filesystem;
namespace ui = msix::ui;
using ui::json::Value;
Value hosting_request(const fs::path& kit, const fs::path& profile, const Value& request) {
    const auto fail = [](const std::string& error) { return Value::object({{"ok", false}, {"error", error}}); };
#if defined(SIXM_WORLD_SCRIPT_SHA256) && defined(SIXM_WORLD_MANIFEST_SHA256)
    constexpr RuntimePin pins[] = {{L"SixM-World.ps1", SIXM_WORLD_SCRIPT_SHA256}, {L"host-package.json", SIXM_WORLD_MANIFEST_SHA256}};
    struct FileLocks {
        std::vector<HANDLE> handles;
        ~FileLocks() { for (auto file : handles) CloseHandle(file); }
    } locks;
    if (!lock_pins(kit, pins, locks.handles))
        return fail("The local hosting kit is missing or damaged. Repair the matching hosting component.");
    // All paths are supplied by native code. Browser fields travel exclusively in the JSON file.
    GUID guid{};
    wchar_t nonce[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, nonce, 40))
        return fail("Could not create a unique local request.");
    const fs::path ipc = profile / L"world-requests";
    std::error_code ec;
    fs::create_directories(ipc, ec);
    const auto attr = GetFileAttributesW(ipc.c_str());
    if (ec || attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return fail("Could not open the local request directory.");
    const auto folder = ipc / nonce;
    if (!fs::create_directory(folder, ec)) return fail("Could not reserve the local request directory.");
    struct RequestFiles {
        fs::path folder;
        ~RequestFiles() {
            std::error_code ignored;
            fs::remove(folder / L"request.json", ignored);
            fs::remove(folder / L"response.json", ignored);
            fs::remove(folder, ignored);
        }
    } files{folder};
    const auto input = folder / L"request.json", output = folder / L"response.json";
    const auto data = ui::json::serialize(request);
    if (data.size() > 8192) return fail("The world settings exceed the local request limit.");
    {
        std::ofstream out(input, std::ios::binary);
        out << data;
        out.close();
        if (!out) return fail("Could not write the local request.");
    }
    wchar_t system[MAX_PATH]{};
    const auto n = GetSystemDirectoryW(system, MAX_PATH);
    if (!n || n >= MAX_PATH) return fail("Windows PowerShell could not be located.");
    const auto exe = fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe";
    auto cmd = path_arg(exe) + L" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + path_arg(kit / L"SixM-World.ps1") +
        L" -ProfileRoot " + path_arg(profile) + L" -RequestFile " + path_arg(input) + L" -ResponseFile " + path_arg(output);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, kit.c_str(), &si, &pi))
        return fail("Windows could not start the reviewed hosting component.");
    CloseHandle(pi.hThread);
    const auto wait = WaitForSingleObject(pi.hProcess, 120000);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
    }
    CloseHandle(pi.hProcess);
    if (wait != WAIT_OBJECT_0) return fail("The local request timed out. Refresh My Servers to see the current state.");
    const auto size = fs::file_size(output, ec);
    if (ec || size > 1024 * 1024) return fail("The hosting component returned no usable result.");
    std::ifstream file(output, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), {});
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    auto parsed = ui::json::parse(text);
    if (!parsed || !parsed.value().is_object()) return fail("The hosting component returned no usable result. Check the world diagnostics.");
    return std::move(parsed.value());
#else
    (void)kit; (void)profile; (void)request;
    return fail("This launcher build does not include the approved local hosting component.");
#endif
}
}
