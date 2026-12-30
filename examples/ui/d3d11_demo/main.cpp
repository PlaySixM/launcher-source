// Process entry of the off-screen demo. Built as msix_ui_d3d11_demo.dll and started by CEF's
// bootstrap launcher renamed to msix_ui_d3d11_demo.exe, which passes the sandbox info: the
// supported way to run CEF with sandboxed renderers on Windows (CEF M138+).
#include "app.hpp"

#include "msix/ui/host.hpp"

#include <windows.h>

#include <shellapi.h>

extern "C" __declspec(dllexport) int RunWinMain(HINSTANCE, LPWSTR, int, void* sandbox_info,
                                                void* /*cef_version_info_t*/) {
    // CEF's renderer, GPU and utility processes run this same executable.
    const int code = msix::ui::run_engine_subprocess(sandbox_info);
    if (code >= 0) return code;
    // The demo prints self-test and frame statistics. Output redirected to a file or pipe
    // (CTest, scripts) is used as is; otherwise attach to the parent console, if any.
    const DWORD out_type = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    const bool redirected = out_type == FILE_TYPE_DISK || out_type == FILE_TYPE_PIPE;
    if (redirected) {
        setvbuf(stdout, nullptr, _IONBF, 0);
    } else if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    LocalFree(argv);
    const int result = demo::run_demo(args);
    msix::ui::shutdown_engine_process();
    return result;
}
