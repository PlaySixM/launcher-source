// msix_ui_bench_cef: the same measurements on the CEF backend. A DLL started by CEF's
// console bootstrap (msix_ui_bench_cef.exe), so renderers run in the sandbox as shipped.
#include "msix/ui/host.hpp"

#include <windows.h>

int bench_main(int argc, char** argv);
void bench_use_cef(bool on);

extern "C" __declspec(dllexport) int RunConsoleMain(int argc, char* argv[], void* sandbox_info, void*) {
    const int code = msix::ui::run_engine_subprocess(sandbox_info);
    if (code >= 0) return code;
    bench_use_cef(true);
    const int result = bench_main(argc, argv);
    msix::ui::shutdown_engine_process();
    return result;
}
