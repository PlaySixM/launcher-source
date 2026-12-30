# msix_ui_embed_files(<out.inc> <symbol> <file> [<symbol> <file>]...)
# Generates an include file with one `constexpr unsigned char <symbol>[]` per input, so
# the SDK and the bootstrap script ship inside msix_ui.dll (no loose files to tamper with).
function(msix_ui_embed_files out)
    set(args ${ARGN})
    set(inputs "")
    set(pairs "")
    list(LENGTH args n)
    math(EXPR last "${n} - 1")
    foreach(i RANGE 0 ${last} 2)
        math(EXPR j "${i} + 1")
        list(GET args ${i} sym)
        list(GET args ${j} file)
        list(APPEND inputs ${file})
        list(APPEND pairs "${sym}=${file}")
    endforeach()
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} "-DOUT=${out}" "-DPAIRS=${pairs}" -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/embed_run.cmake
        DEPENDS ${inputs} ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/embed_run.cmake
        COMMENT "Embedding msix_ui SDK and bootstrap scripts" VERBATIM)
endfunction()
