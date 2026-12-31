# The Tango Projector app for Windows, and the tests of what it shares with the
# foobar2000 component, which is foo_tangotagger's.
#
#   cmake -S . -B build/x86 -A Win32
#   cmake --build build/x86 --config Release
#
# or scripts\build_release.ps1. Needs no foobar2000 SDK.

cmake_minimum_required(VERSION 3.21)
project(tangoprojector VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /MP)
    # Small rather than fast; and the plain loops of <algorithm>, not the SIMD
    # ones, 10 KB for lists of a few lines.
    string(REPLACE "/O2" "/O1" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
    add_compile_definitions(_USE_STD_VECTOR_ALGORITHMS=0)
endif()

include(projector.cmake)

enable_testing()
add_executable(core_test core_test/main.cpp)
target_link_libraries(core_test PRIVATE projector_server)
add_test(NAME core_test COMMAND core_test)
add_executable(demo_server core_test/demo_server.cpp)
target_link_libraries(demo_server PRIVATE projector_server)
foreach(_t core_test demo_server)
    if(MSVC)
        target_compile_options(${_t} PRIVATE /W4)
        target_compile_definitions(${_t} PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
    endif()
endforeach()

# The macOS app has a Makefile of its own.
if(WIN32)
    add_subdirectory(win_tangoprojector)
endif()
