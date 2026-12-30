// Entry point of the CEF variant of the integration tests. The test runner is a DLL started
// by CEF's console bootstrap (msix_ui_integration_tests_cef.exe = renamed bootstrapc.exe),
// so the suite runs with the real renderer sandbox, exactly like a shipped application.
#include "test_framework.hpp"

#include "msix/ui/host.hpp"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

/// Searches a file for a marker in UTF-8 and UTF-16LE (how Chromium stores localStorage).
bool contains_marker(const std::filesystem::path& file, const std::string& marker) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string wide;
    for (char c : marker) {
        wide.push_back(c);
        wide.push_back('\0');
    }
    return data.find(marker) != std::string::npos || data.find(wide) != std::string::npos;
}

} // namespace

extern "C" __declspec(dllexport) int RunConsoleMain(int argc, char* argv[], void* sandbox_info,
                                                    void* /*cef_version_info_t*/) {
    // CEF sub-processes (renderer, GPU, utility) start here too and must not run tests.
    // Diagnostics only (UI-host isolation evaluation): run without the renderer sandbox.
    const bool no_sandbox = GetEnvironmentVariableA("MSIX_UI_TEST_NO_SANDBOX", nullptr, 0) > 0;
    const int code = msix::ui::run_engine_subprocess(no_sandbox ? nullptr : sandbox_info);
    if (code >= 0) return code;
    SetEnvironmentVariableA("MSIX_UI_TEST_ENGINE", "cef");
    int result = msix::test::main(argc, argv);
    msix::ui::shutdown_engine_process();

    // The CEF half of host_shutdown_releases_user_data_folder. The Host's default in-private
    // folder is CEF's storage root for the process and is removed at shutdown_engine_process,
    // except files Chromium's own (unused) global profile keeps open until the process exits;
    // the next start-up sweeps those. Page data must never be among them: views use in-memory
    // contexts, so the value storage_is_isolated_between_resources_and_partitions stores must
    // not be on disk.
    wchar_t local[MAX_PATH]{}, exe[MAX_PATH]{};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto mine = std::filesystem::path(local) / L"MSix" / L"ui" / std::filesystem::path(exe).stem() /
                      (L"i-" + std::to_wstring(GetCurrentProcessId()) + L"-cef");
    std::error_code ec;
    int left = 0;
    for (std::filesystem::recursive_directory_iterator it(mine, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2)) continue;
        ++left;
        if (contains_marker(it->path(), "msixmark7c1f")) {
            std::printf("[ FAIL ] page data on disk after shutdown: %ls\n", it->path().c_str());
            result = 1;
        }
    }
    if (left) std::printf("         (%d Chromium-internal files held until process exit; swept at next start)\n", left);
    return result;
}
