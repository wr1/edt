cmake_minimum_required(VERSION 3.20)
project(edt LANGUAGES CXX)

set(CPPTUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cpptui" CACHE PATH "cpptui source directory")
set(TREEPARSEPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/treeparsepp" CACHE PATH "treeparsepp source directory")

foreach(header "${CPPTUI_DIR}/include/cpptui/cpptui.hpp"
               "${CPPTUI_DIR}/apps/treedit/io.hpp"
               "${TREEPARSEPP_DIR}/include/treeparsepp/treeparsepp.hpp")
    if(NOT EXISTS "${header}")
        message(FATAL_ERROR "Missing dependency header: ${header}")
    endif()
endforeach()

add_executable(edt
    src/main.cpp
    src/annotations.cpp
    src/terminal.cpp
    src/app.cpp
    src/document.cpp
    src/input.cpp
    src/render.cpp)
target_compile_features(edt PRIVATE cxx_std_20)
target_include_directories(edt SYSTEM PRIVATE
    "${CPPTUI_DIR}/include"
    "${CPPTUI_DIR}/apps"
    "${TREEPARSEPP_DIR}/include")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(edt PRIVATE -Wall -Wextra -Wpedantic)
endif()

install(TARGETS edt RUNTIME DESTINATION bin)
