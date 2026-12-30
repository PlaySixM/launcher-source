// Loads the optional CEF backend (msix_ui_cef.dll) on demand. msix_ui.dll has no link-time
// dependency on CEF: applications that only use WebView2 never load or ship it.
#include "engine/engine.hpp"

#include <windows.h>

#include <mutex>

namespace msix::ui::detail {

namespace {

std::filesystem::path own_directory() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&own_directory), &self);
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self, path, MAX_PATH);
    return std::filesystem::path(path).parent_path();
}

} // namespace

Result<std::unique_ptr<Engine>> create_cef_engine(const EngineConfig& config, EngineEvents& events) {
    static std::mutex m;
    static HMODULE plugin = nullptr;
    std::lock_guard lock(m);
    if (!plugin) {
        // Full path + DLL-directory search: libcef.dll and friends resolve from the plugin's
        // own folder, never from the current directory or PATH.
        const auto path = own_directory() / L"msix_ui_cef.dll";
        plugin = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!plugin)
            return make_error(Errc::engine_unavailable,
                              "offscreen_frames needs the CEF backend: msix_ui_cef.dll and the CEF runtime files next "
                              "to msix_ui.dll (build with MSIX_UI_WITH_CEF=ON)");
    }
    auto abi = reinterpret_cast<EnginePluginAbiFn>(GetProcAddress(plugin, "msix_ui_cef_plugin_abi"));
    auto create = reinterpret_cast<EnginePluginCreateFn>(GetProcAddress(plugin, "msix_ui_cef_create_engine"));
    if (!abi || !create || abi() != engine_plugin_abi)
        return make_error(Errc::engine_unavailable, "msix_ui_cef.dll does not match this msix_ui.dll");
    char error[512]{};
    Engine* engine = create(&config, &events, error, sizeof error);
    if (!engine) return make_error(Errc::engine_unavailable, error[0] ? error : "CEF backend failed to start");
    return std::unique_ptr<Engine>(engine);
}

} // namespace msix::ui::detail

namespace msix::ui {

namespace {

HMODULE load_plugin_if_present() {
    static HMODULE plugin = [] {
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&load_plugin_if_present), &self);
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(self, path, MAX_PATH);
        const auto dll = std::filesystem::path(path).parent_path() / L"msix_ui_cef.dll";
        if (!std::filesystem::exists(dll)) return static_cast<HMODULE>(nullptr);
        return LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return plugin;
}

} // namespace

int run_engine_subprocess(void* sandbox_info) noexcept {
    HMODULE plugin = load_plugin_if_present();
    if (!plugin) return -1;
    using Fn = int (*)(void*);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(plugin, "msix_ui_cef_execute_process"));
    return fn ? fn(sandbox_info) : -1;
}

void shutdown_engine_process() noexcept {
    HMODULE plugin = load_plugin_if_present();
    if (!plugin) return;
    using Fn = void (*)();
    if (auto fn = reinterpret_cast<Fn>(GetProcAddress(plugin, "msix_ui_cef_shutdown_process"))) fn();
}

} // namespace msix::ui
