# Warning and code-generation settings for msix_ui targets. Inside the MSix tree the
# shared msix::compiler_options target is reused unchanged; standalone builds get an
# identical local copy, so the root cmake/ directory is never modified.
add_library(msix_ui_compiler_options INTERFACE)
add_library(msix_ui::compiler_options ALIAS msix_ui_compiler_options)

if(TARGET msix::compiler_options)
    target_link_libraries(msix_ui_compiler_options INTERFACE msix::compiler_options)
else()
    target_compile_options(msix_ui_compiler_options INTERFACE
        /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor /EHsc
        /wd4324
        $<$<CONFIG:Release>:/O2 /Oi /Gy>)
    target_compile_definitions(msix_ui_compiler_options INTERFACE
        WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_options(msix_ui_compiler_options INTERFACE $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>)
    option(MSIX_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
    if(MSIX_WARNINGS_AS_ERRORS)
        target_compile_options(msix_ui_compiler_options INTERFACE /WX)
    endif()
endif()
