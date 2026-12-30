# msix_ui_bench: startup, memory, latency and throughput measurements (docs/ui/ASSIGNMENT_B001.md).
add_executable(msix_ui_bench main_webview2.cpp msix_ui_bench.cpp)
target_link_libraries(msix_ui_bench PRIVATE msix_ui::compiler_options msix::ui_static d3d11)

# The same measurements on the CEF backend, started through CEF's console bootstrap
# (MSIX_UI_WITH_CEF=ON; docs/ui/ASSIGNMENT_B002.md).
if(MSIX_UI_WITH_CEF)
    add_library(msix_ui_bench_cef SHARED main_cef.cpp msix_ui_bench.cpp)
    target_link_libraries(msix_ui_bench_cef PRIVATE msix_ui::compiler_options msix::ui_static d3d11)
    add_dependencies(msix_ui_bench_cef msix_ui_cef)
    msix_ui_cef_bootstrap(msix_ui_bench_cef CONSOLE)
    msix_ui_cef_copy_runtime(msix_ui_bench_cef)
endif()
