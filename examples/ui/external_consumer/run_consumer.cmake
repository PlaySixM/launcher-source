# Installs msix_ui to a temporary prefix, then configures, builds and runs the
# stand-alone consumer against that installation only.
# Inputs: UI_BUILD_DIR, CONFIG, SOURCE_DIR, WORK_DIR, MAKE_PROGRAM, CXX_COMPILER
set(prefix "${WORK_DIR}/prefix")
set(build "${WORK_DIR}/build")
file(REMOVE_RECURSE "${WORK_DIR}")
function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
    message("${out}")
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "command failed (${rc}): ${ARGN}\n${err}")
    endif()
endfunction()
run(${CMAKE_COMMAND} --install "${UI_BUILD_DIR}" --config ${CONFIG} --prefix "${prefix}")
run(${CMAKE_COMMAND} -S "${SOURCE_DIR}" -B "${build}" -G Ninja
    -DCMAKE_BUILD_TYPE=${CONFIG} "-DCMAKE_PREFIX_PATH=${prefix}"
    "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}")
run(${CMAKE_COMMAND} --build "${build}")
run("${build}/msix_ui_consumer.exe")
