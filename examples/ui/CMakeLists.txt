# msix_ui examples: the demo host (standalone Win32 "game client" with six interfaces).
# Built from src/ui/CMakeLists.txt; the external consumer is built separately against the
# installed package by a CTest script.
add_executable(msix_ui_demo_host WIN32
    demo_host/main.cpp
    demo_host/synthetic_server.cpp demo_host/synthetic_gameplay.cpp)
# Console subsystem output is useful for --selftest; keep a console in all configurations.
set_target_properties(msix_ui_demo_host PROPERTIES WIN32_EXECUTABLE FALSE)
target_link_libraries(msix_ui_demo_host PRIVATE msix_ui::compiler_options msix::ui)
add_custom_command(TARGET msix_ui_demo_host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:msix_ui_demo_host>
    VERBATIM)
# The interface files are copied on every build (cheap), so page edits never go stale.
add_custom_target(msix_ui_demo_resources ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/resources $<TARGET_FILE_DIR:msix_ui_demo_host>/ui
    COMMENT "Copying demo interfaces" VERBATIM)
add_dependencies(msix_ui_demo_host msix_ui_demo_resources)

if(MSIX_UI_BUILD_TESTS)
    # Every interface runs its scripted flow against the synthetic backend and reports.
    add_test(NAME ui.demo.selftest COMMAND msix_ui_demo_host --selftest --offscreen)
    set_tests_properties(ui.demo.selftest PROPERTIES LABELS ui.demo TIMEOUT 180)

    # Every example resource ships its own copy of the UI kit (src/ui/sdk/kit); keep them identical.
    find_program(MSIX_UI_EXAMPLES_NODE node)
    if(MSIX_UI_EXAMPLES_NODE)
        add_test(NAME ui.examples.kit_in_sync COMMAND ${MSIX_UI_EXAMPLES_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/sync-kit.mjs --check)
        set_tests_properties(ui.examples.kit_in_sync PROPERTIES LABELS ui.demo TIMEOUT 30)
        # C016: the HUD's session, vitals and module logic (resources/hud/state.js) under node.
        add_test(NAME ui.examples.hud_state COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/hud-state.test.mjs)
        set_tests_properties(ui.examples.hud_state PROPERTIES LABELS ui.demo TIMEOUT 30)
        # SixM Online: rank, objective, race, combat and menu data (resources/hud/online-state.js) under node.
        add_test(NAME ui.examples.hud_online_state COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/online-state.test.mjs)
        # SixM Online player list (Z): ping bars, voice icons and row checks (resources/players/signal.js) under node.
        add_test(NAME ui.examples.players_signal COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/players-signal.test.mjs)
        set_tests_properties(ui.examples.hud_online_state PROPERTIES LABELS ui.demo TIMEOUT 30)
        set_tests_properties(ui.examples.players_signal PROPERTIES LABELS ui.demo TIMEOUT 30)
        # SixM lobby chat: history scrolling, following new lines, recall of sent messages (resources/chat/chat-model.js).
        add_test(NAME ui.examples.chat_model COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/chat-model.test.mjs)
        set_tests_properties(ui.examples.chat_model PROPERTIES LABELS ui.demo TIMEOUT 30)
        # Host a Server: the mod menu card's model (launcher/launcher_ui/menu-policy.js).
        add_test(NAME ui.launcher.menu_policy_model COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/menu-policy.test.mjs)
        set_tests_properties(ui.launcher.menu_policy_model PROPERTIES LABELS ui TIMEOUT 30)
        # Character page auto-save (0.2.43): debounce, flush on leaving, retry after a failure (launcher_ui/creator-autosave.js).
        add_test(NAME ui.launcher.creator_autosave COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/creator-autosave.test.mjs)
        # Server-sent game content: when the launcher asks the player again (launcher_ui/stream-consent.js).
        add_test(NAME ui.launcher.stream_consent COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/tests/stream-consent.test.mjs)
        set_tests_properties(ui.launcher.creator_autosave PROPERTIES LABELS ui TIMEOUT 30)
        add_test(NAME ui.launcher.character_page COMMAND ${MSIX_UI_EXAMPLES_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/character_page_test.cjs ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/official_home_test.cjs ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/first_run_test.cjs ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/join_path_test.cjs ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/language_test.cjs ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/update_page_test.cjs ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/service_places_test.cjs)
        set_tests_properties(ui.launcher.character_page PROPERTIES LABELS ui TIMEOUT 30)
    endif()

    # An independent application consumes the *installed* package (no source tree).
    add_test(NAME ui.consumer.install_build_run
        COMMAND ${CMAKE_COMMAND}
            -D UI_BUILD_DIR=${PROJECT_BINARY_DIR}
            -D CONFIG=$<CONFIG>
            -D SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/external_consumer
            -D WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/external_consumer_$<CONFIG>
            -D MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
            -D CXX_COMPILER=${CMAKE_CXX_COMPILER}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/external_consumer/run_consumer.cmake)
    set_tests_properties(ui.consumer.install_build_run PROPERTIES LABELS ui.consumer TIMEOUT 300)
endif()

# Off-screen demo: a standalone Direct3D 11 application compositing CEF frames, started
# through CEF's sandbox bootstrap (MSIX_UI_WITH_CEF=ON).
if(MSIX_UI_WITH_CEF)
    add_library(msix_ui_d3d11_demo SHARED
        d3d11_demo/main.cpp d3d11_demo/app.cpp d3d11_demo/renderer.cpp demo_host/synthetic_server.cpp demo_host/synthetic_gameplay.cpp)
    target_link_libraries(msix_ui_d3d11_demo PRIVATE msix_ui::compiler_options msix::ui d3d11 dxgi d3dcompiler shell32)
    add_dependencies(msix_ui_d3d11_demo msix_ui_cef msix_ui_demo_resources)
    add_custom_command(TARGET msix_ui_d3d11_demo POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:msix_ui_d3d11_demo>
        VERBATIM)
    msix_ui_cef_bootstrap(msix_ui_d3d11_demo)
    msix_ui_cef_copy_runtime(msix_ui_d3d11_demo)
    if(MSIX_UI_BUILD_TESTS)
        add_test(NAME ui.demo.cef.selftest
            COMMAND $<TARGET_FILE_DIR:msix_ui_d3d11_demo>/msix_ui_d3d11_demo.exe --selftest --offscreen)
        set_tests_properties(ui.demo.cef.selftest PROPERTIES LABELS ui.demo TIMEOUT 240)
    endif()
endif()

# Diagnostics: runs a program in an AppContainer or at Low integrity (UI-host isolation
# evaluation for the runtime; docs/ui/UI_HOST_ISOLATION.md).
add_executable(msix_ui_isolation_probe isolation_probe/main.cpp)
target_link_libraries(msix_ui_isolation_probe PRIVATE msix_ui::compiler_options userenv advapi32)
target_compile_definitions(msix_ui_isolation_probe PRIVATE UNICODE _UNICODE)

# Its services (accounts, list, updates, folder): launcher/service.json, read before anything that includes service.hpp.
include(launcher/service.cmake)
include_directories("${SIXM_LAUNCHER_GENERATED}")

# SixM Launcher (B003): a Windows desktop launcher for SixM built on msix_ui. It starts
# SixM's synthetic client and test server from a configured SixM folder (docs/ui/LAUNCHER.md).
add_executable(sixm_launcher WIN32 launcher/main.cpp launcher/backend.cpp launcher/hosting.cpp launcher/menu_policy.cpp launcher/graphics.cpp launcher/mods.cpp launcher/system_info.cpp launcher/host_catalog.cpp launcher/gpu_choice.cpp launcher/launcher.rc)
target_link_libraries(sixm_launcher PRIVATE msix_ui::compiler_options msix::ui dwmapi ws2_32 winhttp crypt32 bcrypt version shell32 ole32 user32 dxgi pdh wintrust
    hid setupapi)  # hid, setupapi: the DualSense mic button on the Controls page (launcher/ps_mic.hpp)
target_compile_definitions(sixm_launcher PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
set(SIXM_HOSTING_KIT "" CACHE PATH "Optional reviewed hosting directory containing SixM-World.ps1 and host-package.json")
if(SIXM_HOSTING_KIT)
    foreach(_file IN ITEMS SixM-World.ps1 host-package.json)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SIXM_HOSTING_KIT}/${_file}")
    endforeach()
    file(SHA256 "${SIXM_HOSTING_KIT}/SixM-World.ps1" _world_script)
    file(SHA256 "${SIXM_HOSTING_KIT}/host-package.json" _world_manifest)
    set_property(SOURCE launcher/hosting.cpp APPEND PROPERTY COMPILE_DEFINITIONS
        "SIXM_WORLD_SCRIPT_SHA256=\"${_world_script}\"" "SIXM_WORLD_MANIFEST_SHA256=\"${_world_manifest}\"")
endif()
set(SIXM_RUNTIME_CONTROLLER "" CACHE FILEPATH "Trusted private runtime controller shipped beside the launcher")
if(SIXM_RUNTIME_CONTROLLER)
    set(SIXM_RUNTIME_MANIFEST "" CACHE FILEPATH "Trusted manifest of the packaged runtime files")
    file(SHA256 "${SIXM_RUNTIME_MANIFEST}" _manifest_digest)
    target_compile_definitions(sixm_launcher PRIVATE "SIXM_MANIFEST_SHA256=\"${_manifest_digest}\"")
    file(READ "${SIXM_RUNTIME_MANIFEST}" _runtime_manifest)
    string(JSON _runtime_count LENGTH "${_runtime_manifest}")
    if(_runtime_count LESS 1 OR _runtime_count GREATER 256)
        message(FATAL_ERROR "Invalid runtime manifest size")
    endif()
    math(EXPR _runtime_last "${_runtime_count}-1")
    set(_native_records "")
    set(_has_client OFF)
    foreach(_i RANGE ${_runtime_last})
        string(JSON _file GET "${_runtime_manifest}" ${_i} file)
        string(JSON _digest GET "${_runtime_manifest}" ${_i} sha256)
        if(NOT _file MATCHES "^[A-Za-z0-9_-]+[.][A-Za-z0-9]+$" AND
           NOT _file MATCHES "^hosts/(SixMHosts[.]psm1|Invoke-HostTrial[.]ps1|host-profiles[.]json)$" AND
           NOT _file MATCHES "^hosts/host-files/[a-z0-9.-]+[.]json$" AND
           NOT _file STREQUAL "handset/vodka.exe" AND
           NOT _file MATCHES "^sixm-content/content[.]json$")
            message(FATAL_ERROR "Invalid runtime manifest filename")
        endif()
        string(LENGTH "${_digest}" _length)
        if(NOT _digest MATCHES "^[a-fA-F0-9]+$" OR NOT _length EQUAL 64)
            message(FATAL_ERROR "Invalid SHA-256 for ${_file}")
        endif()
        if(_file MATCHES "[.](dll|asi|exe|ps1|psm1|json)$")
            string(TOLOWER "${_digest}" _digest)
            string(APPEND _native_records "{L\"${_file}\", \"${_digest}\"},\n")
        endif()
        if(_file STREQUAL "sixm-client.exe")
            set(_has_client ON)
        endif()
    endforeach()
    if(NOT _has_client)
        message(FATAL_ERROR "Runtime manifest missing sixm-client.exe")
    endif()
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/runtime-pins.inc" CONTENT "${_native_records}")
    target_include_directories(sixm_launcher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SIXM_RUNTIME_MANIFEST}")
    file(SHA256 "${SIXM_RUNTIME_CONTROLLER}" _controller_digest)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SIXM_RUNTIME_CONTROLLER}")
    target_compile_definitions(sixm_launcher PRIVATE "SIXM_CONTROLLER_SHA256=\"${_controller_digest}\"")
endif()
# Private test packages can use an optimized Release binary with the staging accounts.
set(SIXM_ACCOUNT_CHANNEL "PRODUCTION" CACHE STRING "Launcher accounts: PRODUCTION or explicit STAGING")
set_property(CACHE SIXM_ACCOUNT_CHANNEL PROPERTY STRINGS AUTO PRODUCTION STAGING)
if(SIXM_ACCOUNT_CHANNEL STREQUAL "AUTO")
    set(_staging_accounts 0) # Older build caches used AUTO.
elseif(SIXM_ACCOUNT_CHANNEL STREQUAL "STAGING")
    set(_staging_accounts 1)
elseif(SIXM_ACCOUNT_CHANNEL STREQUAL "PRODUCTION")
    set(_staging_accounts 0)
else()
    message(FATAL_ERROR "Unknown SIXM_ACCOUNT_CHANNEL: ${SIXM_ACCOUNT_CHANNEL}")
endif()
target_compile_definitions(sixm_launcher PRIVATE "SIXM_STAGING_ACCOUNTS=${_staging_accounts}")
# The icon is a brand picture and not part of the public source; without it Windows shows its default one. The resource
# compiler's dependency on it is not tracked by default: rebuild on change.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/launcher/sixm_launcher.ico")
    set_source_files_properties(launcher/launcher.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/launcher/sixm_launcher.ico
        COMPILE_DEFINITIONS SIXM_LAUNCHER_ICON)
endif()
add_custom_command(TARGET sixm_launcher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_launcher>
    VERBATIM)
# The page files are copied on every build, so an edit to them alone reaches the output.
file(GLOB SIXM_LAUNCHER_UI_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/launcher/launcher_ui/*)
add_custom_target(sixm_launcher_ui
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/launcher/launcher_ui $<TARGET_FILE_DIR:sixm_launcher>/launcher_ui/launcher
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/launcher/fixtures $<TARGET_FILE_DIR:sixm_launcher>/launcher_fixtures
    SOURCES ${SIXM_LAUNCHER_UI_FILES}
    VERBATIM)
add_dependencies(sixm_launcher sixm_launcher_ui)
if(MSIX_UI_BUILD_TESTS)
    # End-to-end: search, filters, favourites, details, settings, a failing connection, and a
    # real connection to SixM's test server with sixm-client.exe (needs SixM built next to this
    # repository; skipped otherwise).
    add_test(NAME ui.launcher.selftest COMMAND sixm_launcher --selftest --offscreen)
    set_tests_properties(ui.launcher.selftest PROPERTIES LABELS ui.demo TIMEOUT 180)
    # B011: installations, graphics preferences and host adapters (a synthetic prepared Larp 1.3.0 host),
    # presets, safe writing and rollback, hardware and telemetry fallbacks, server requirements.
    add_test(NAME ui.launcher.b011 COMMAND sixm_launcher --selftest --offscreen --scenario b011)
    set_tests_properties(ui.launcher.b011 PROPERTIES LABELS ui.demo TIMEOUT 180)
    add_test(NAME ui.launcher.host_profiles COMMAND sixm_launcher --selftest --offscreen --scenario host-profiles)
    set_tests_properties(ui.launcher.host_profiles PROPERTIES LABELS ui.demo TIMEOUT 180)
    # B011: a profile from the previous launcher, a newer and a malformed graphics.json.
    add_test(NAME ui.launcher.b011_migration COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
             ${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/Test-B011Migration.ps1 -Launcher $<TARGET_FILE:sixm_launcher>)
    set_tests_properties(ui.launcher.b011_migration PROPERTIES LABELS ui.demo TIMEOUT 300)
    # C017: the mod library without a window: synthetic packages built in memory (traversal, expansion,
    # duplicates, programs, links, checksums), presets, server policies, session preparation and cleanup.
    add_executable(sixm_mods_test launcher/tests/mods_test.cpp launcher/mods.cpp launcher/graphics.cpp)
    target_link_libraries(sixm_mods_test PRIVATE msix_ui::compiler_options msix::ui bcrypt crypt32 wintrust)
    add_custom_command(TARGET sixm_mods_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_mods_test>
        VERBATIM)
    add_test(NAME ui.launcher.c017_library COMMAND sixm_mods_test)
    # 0.2.41: VODKA resolutions (16:10, ultrawide), Match monitor, no LARP_RESOLUTION unless picked or needed.
    add_executable(sixm_graphics_test launcher/tests/graphics_test.cpp launcher/graphics.cpp)
    target_link_libraries(sixm_graphics_test PRIVATE msix_ui::compiler_options msix::ui)
    target_compile_definitions(sixm_graphics_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_custom_command(TARGET sixm_graphics_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_graphics_test>
        VERBATIM)
    add_test(NAME ui.launcher.graphics COMMAND sixm_graphics_test)
    # 0.2.41 graphics card choice: fake adapter lists, the GPU preference value, paths, the game log (no registry).
    add_executable(sixm_gpu_choice_test launcher/tests/gpu_choice_test.cpp)
    target_link_libraries(sixm_gpu_choice_test PRIVATE msix_ui::compiler_options)
    target_compile_definitions(sixm_gpu_choice_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.gpu_choice COMMAND sixm_gpu_choice_test)
    set_tests_properties(ui.launcher.gpu_choice PROPERTIES LABELS ui TIMEOUT 60)
    # SixM Online: Play Online requests from the game's native pause menu (header only).
    add_executable(sixm_native_request_test launcher/tests/native_request_test.cpp)
    target_link_libraries(sixm_native_request_test PRIVATE msix_ui::compiler_options)
    add_test(NAME ui.launcher.native_request COMMAND sixm_native_request_test)
    add_executable(sixm_diagnostics_test launcher/tests/diagnostics_test.cpp)
    target_link_libraries(sixm_diagnostics_test PRIVATE msix_ui::compiler_options)
    add_test(NAME ui.launcher.diagnostics COMMAND sixm_diagnostics_test)
    add_test(NAME ui.launcher.native_owner COMMAND powershell -NoProfile -File
        "${CMAKE_CURRENT_SOURCE_DIR}/launcher/tests/Test-NativeOwner.ps1" $<TARGET_FILE:sixm_native_request_test>)
    if(SIXM_HOSTING_KIT)
        add_executable(sixm_hosting_test launcher/tests/hosting_test.cpp launcher/hosting.cpp)
        target_link_libraries(sixm_hosting_test PRIVATE msix_ui::compiler_options msix::ui bcrypt ole32 ws2_32)
        target_compile_definitions(sixm_hosting_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_test(NAME ui.launcher.hosting_component COMMAND sixm_hosting_test "${SIXM_HOSTING_KIT}")
        set_tests_properties(ui.launcher.hosting_component PROPERTIES TIMEOUT 120)
    endif()
    # Host a Server: the F8 mod menu policy in gameplay.toml [menu] (menu_policy.hpp): text and a temporary folder.
    add_executable(sixm_menu_policy_test launcher/tests/menu_policy_test.cpp launcher/menu_policy.cpp launcher/graphics.cpp)
    target_link_libraries(sixm_menu_policy_test PRIVATE msix_ui::compiler_options msix::ui ole32)
    target_compile_definitions(sixm_menu_policy_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_custom_command(TARGET sixm_menu_policy_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_menu_policy_test>
        VERBATIM)
    add_test(NAME ui.launcher.menu_policy COMMAND sixm_menu_policy_test)
    set_tests_properties(ui.launcher.menu_policy PROPERTIES LABELS ui TIMEOUT 60)
    # Which GTA VI port is in a folder (VODKA, LarpCity, Smoothlarp, larp-amd, MiniXS...): fixture folders only.
    add_executable(sixm_host_catalog_test launcher/tests/host_catalog_test.cpp launcher/host_catalog.cpp)
    target_link_libraries(sixm_host_catalog_test PRIVATE msix_ui::compiler_options)
    add_test(NAME ui.launcher.host_catalog COMMAND sixm_host_catalog_test)
    set_tests_properties(ui.launcher.host_catalog PROPERTIES LABELS ui TIMEOUT 60)
    # Closing SixM does not wait for a server that does not answer (closing.hpp).
    add_executable(sixm_closing_test launcher/tests/closing_test.cpp)
    target_link_libraries(sixm_closing_test PRIVATE msix_ui::compiler_options)
    add_test(NAME ui.launcher.closing COMMAND sixm_closing_test)
    set_tests_properties(ui.launcher.closing PROPERTIES LABELS ui TIMEOUT 60)
    # Why sign-in cannot reach the account service (connection_check.hpp): loopback and .invalid names only.
    add_executable(sixm_connection_check_test launcher/tests/connection_check_test.cpp)
    target_link_libraries(sixm_connection_check_test PRIVATE msix_ui::compiler_options)
    target_compile_definitions(sixm_connection_check_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.connection_check COMMAND sixm_connection_check_test)
    set_tests_properties(ui.launcher.connection_check PROPERTIES LABELS ui TIMEOUT 60)
    # The folder beside the right one (folder_hint.hpp), in a temporary folder.
    add_executable(sixm_folder_hint_test launcher/tests/folder_hint_test.cpp)
    target_link_libraries(sixm_folder_hint_test PRIVATE msix_ui::compiler_options)
    target_compile_definitions(sixm_folder_hint_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.folder_hint COMMAND sixm_folder_hint_test)
    set_tests_properties(ui.launcher.folder_hint PROPERTIES LABELS ui TIMEOUT 60)
    # The player's folders are looked at away from the UI thread (folder_checks.hpp): slow, dead and changed folders.
    add_executable(sixm_folder_checks_test launcher/tests/folder_checks_test.cpp)
    target_link_libraries(sixm_folder_checks_test PRIVATE msix_ui::compiler_options)
    target_compile_definitions(sixm_folder_checks_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.folder_checks COMMAND sixm_folder_checks_test)
    set_tests_properties(ui.launcher.folder_checks PROPERTIES LABELS ui TIMEOUT 60)
    add_executable(sixm_install_discovery_test launcher/tests/install_discovery_test.cpp)
    target_link_libraries(sixm_install_discovery_test PRIVATE msix_ui::compiler_options advapi32 user32)
    target_compile_definitions(sixm_install_discovery_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.discovery COMMAND sixm_install_discovery_test)
    set_tests_properties(ui.launcher.discovery PROPERTIES LABELS ui TIMEOUT 20)
    add_executable(sixm_storage_move_test launcher/tests/storage_move_test.cpp)
    target_link_libraries(sixm_storage_move_test PRIVATE msix_ui::compiler_options)
    target_compile_definitions(sixm_storage_move_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.storage_move COMMAND sixm_storage_move_test)
    set_tests_properties(ui.launcher.storage_move PROPERTIES LABELS ui TIMEOUT 30)
    # One launcher per profile (mutex names) and left-over WebView2 processes (command-line matching): no window.
    add_executable(sixm_startup_guard_test launcher/tests/startup_guard_test.cpp)
    target_link_libraries(sixm_startup_guard_test PRIVATE msix_ui::compiler_options shell32 ole32)
    target_compile_definitions(sixm_startup_guard_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME ui.launcher.startup_guard COMMAND sixm_startup_guard_test)
    set_tests_properties(ui.launcher.startup_guard PROPERTIES LABELS ui TIMEOUT 60)
    # Start with Windows: the Run entry and the saved setting (startup_entry.hpp), in a private test hive: no window.
    add_executable(sixm_startup_entry_test launcher/tests/startup_entry_test.cpp)
    target_link_libraries(sixm_startup_entry_test PRIVATE msix_ui::compiler_options msix::ui advapi32)
    target_compile_definitions(sixm_startup_entry_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_custom_command(TARGET sixm_startup_entry_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_startup_entry_test>
        VERBATIM)
    add_test(NAME ui.launcher.startup_entry COMMAND sixm_startup_entry_test)
    set_tests_properties(ui.launcher.startup_entry PROPERTIES LABELS ui TIMEOUT 60)
    # SixM's own models only for a server with hoverbikes or arenas (own_models.hpp): no window.
    add_executable(sixm_own_models_test launcher/tests/own_models_test.cpp)
    target_link_libraries(sixm_own_models_test PRIVATE msix_ui::compiler_options msix::ui)
    add_custom_command(TARGET sixm_own_models_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_own_models_test>
        VERBATIM)
    add_test(NAME ui.launcher.own_models COMMAND sixm_own_models_test ${CMAKE_CURRENT_SOURCE_DIR}/launcher/backend.cpp)
    set_tests_properties(ui.launcher.own_models PROPERTIES LABELS ui TIMEOUT 60)

    # Update ready: the update-ready.json version and the in-window banner text (update_notice.hpp): no window.
    add_executable(sixm_update_notice_test launcher/tests/update_notice_test.cpp)
    target_link_libraries(sixm_update_notice_test PRIVATE msix_ui::compiler_options msix::ui)
    add_custom_command(TARGET sixm_update_notice_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_update_notice_test>
        VERBATIM)
    add_test(NAME ui.launcher.update_notice COMMAND sixm_update_notice_test)
    set_tests_properties(ui.launcher.update_notice PROPERTIES LABELS ui TIMEOUT 60)
    # Controls page: key names, the files' lines, which keys each action may use, conflicts and swaps (controls.hpp).
    add_executable(sixm_controls_test launcher/tests/controls_test.cpp)
    target_link_libraries(sixm_controls_test PRIVATE msix_ui::compiler_options)
    add_test(NAME ui.launcher.controls COMMAND sixm_controls_test)
    set_tests_properties(ui.launcher.controls PROPERTIES LABELS ui TIMEOUT 60)
    # Starting save: which ZIP entries are taken, backup, install and restore in a temporary prepared copy.
    add_executable(sixm_starting_save_test launcher/tests/starting_save_test.cpp)
    target_link_libraries(sixm_starting_save_test PRIVATE msix_ui::compiler_options)
    add_test(NAME ui.launcher.starting_save COMMAND sixm_starting_save_test)
    set_tests_properties(ui.launcher.starting_save PROPERTIES LABELS ui TIMEOUT 60)
    add_executable(sixm_account_identity_test launcher/tests/account_identity_test.cpp)
    target_link_libraries(sixm_account_identity_test PRIVATE msix_ui::compiler_options msix::ui)
    add_test(NAME ui.launcher.account_identity COMMAND sixm_account_identity_test)
    # 0.2.41 saved accounts (Switch account): add, switch, remove, the cap and corrupt files. No window, fake data.
    add_executable(sixm_account_store_test launcher/tests/account_store_test.cpp)
    target_link_libraries(sixm_account_store_test PRIVATE msix_ui::compiler_options msix::ui)
    add_custom_command(TARGET sixm_account_store_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_account_store_test>
        VERBATIM)
    add_test(NAME ui.launcher.account_store COMMAND sixm_account_store_test)
    set_tests_properties(ui.launcher.account_store PROPERTIES LABELS ui TIMEOUT 60)
    # SixM Online body shape with the look (launcher.look, sixm-look.json): ranges and the shared JSON.
    add_executable(sixm_look_shape_test launcher/tests/look_shape_test.cpp)
    target_link_libraries(sixm_look_shape_test PRIVATE msix_ui::compiler_options msix::ui)
    add_custom_command(TARGET sixm_look_shape_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_look_shape_test>
        VERBATIM)
    add_test(NAME ui.launcher.look_shape COMMAND sixm_look_shape_test)
    # Choices asked once and kept in launcher.json: never download server content, the answer per server, the save note.
    add_executable(sixm_kept_choices_test launcher/tests/kept_choices_test.cpp)
    target_link_libraries(sixm_kept_choices_test PRIVATE msix_ui::compiler_options msix::ui)
    add_custom_command(TARGET sixm_kept_choices_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_kept_choices_test>
        VERBATIM)
    add_test(NAME ui.launcher.kept_choices COMMAND sixm_kept_choices_test)
    set_tests_properties(ui.launcher.kept_choices PROPERTIES LABELS ui TIMEOUT 60)
    set_tests_properties(ui.launcher.look_shape PROPERTIES LABELS ui TIMEOUT 60)
    # Play reports: stages, error codes, the payload and the local outbox (header only, no network).
    add_executable(sixm_play_report_test launcher/tests/play_report_test.cpp)
    target_link_libraries(sixm_play_report_test PRIVATE msix_ui::compiler_options msix::ui)
    add_custom_command(TARGET sixm_play_report_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:msix::ui> $<TARGET_FILE_DIR:sixm_play_report_test>
        VERBATIM)
    add_test(NAME ui.launcher.play_report COMMAND sixm_play_report_test)
    set_tests_properties(ui.launcher.play_report PROPERTIES LABELS ui TIMEOUT 60)
    set_tests_properties(ui.launcher.c017_library PROPERTIES LABELS ui TIMEOUT 120)
    # C017: the Mods page, Play strip, server rules and the Join choice, off-screen with synthetic packages.
    add_test(NAME ui.launcher.c017 COMMAND sixm_launcher --selftest --offscreen --scenario c017)
    set_tests_properties(ui.launcher.c017 PROPERTIES LABELS ui.demo TIMEOUT 180)
endif()
