# Stand-alone application built only against an installed msix_ui package.
cmake_minimum_required(VERSION 3.25)
project(msix_ui_consumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(msix_ui 0.1 CONFIG REQUIRED)
add_executable(msix_ui_consumer main.cpp)
target_link_libraries(msix_ui_consumer PRIVATE msix::ui)
msix_ui_copy_runtime_dlls(msix_ui_consumer)
