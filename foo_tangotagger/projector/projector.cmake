# The projector's libraries, for foo_tangotagger - whose component is the server -
# and for this folder's own app and tests.
#
#   projector_core     what a screen needs
#   projector_server   what the component needs besides; needs title_match from
#                      foo_tangotagger's core

set(_projector "${CMAKE_CURRENT_LIST_DIR}")

file(READ "${_projector}/web/index.html" _page)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/projector/page.h" CONTENT
[[#pragma once
// Generated from web/index.html.
static const char web_page[] = R"page(@_page@)page";
]] @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_projector}/web/index.html")

add_library(projector_core STATIC
    "${_projector}/core/protocol.h" "${_projector}/core/state.cpp" "${_projector}/core/state.h"
    "${_projector}/server/addresses.cpp" "${_projector}/server/sockets.h")
target_include_directories(projector_core PUBLIC
    "${_projector}/core" "${_projector}/server" "${CMAKE_CURRENT_BINARY_DIR}/projector")
if(WIN32)
    target_link_libraries(projector_core PUBLIC ws2_32 iphlpapi)
endif()

add_library(projector_server STATIC
    "${_projector}/core/lyrics.cpp" "${_projector}/core/lyrics.h"
    "${_projector}/core/tandas.cpp" "${_projector}/core/tandas.h"
    "${_projector}/core/track.cpp" "${_projector}/core/track.h"
    "${_projector}/server/server.cpp" "${_projector}/server/server.h")
target_link_libraries(projector_server PUBLIC projector_core)
if(TARGET tangotagger_core)
    target_link_libraries(projector_server PUBLIC tangotagger_core)
else()
    target_sources(projector_server PRIVATE "${_projector}/../core/title_match.cpp")
    target_include_directories(projector_server PUBLIC "${_projector}/../core")
endif()

foreach(_t projector_core projector_server)
    set_target_properties(${_t} PROPERTIES FOLDER "projector" SMALL ON)
    if(MSVC)
        target_compile_options(${_t} PRIVATE /W4)
        target_compile_definitions(${_t} PRIVATE NOMINMAX _WIN32_WINNT=0x0601 _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${_t} PRIVATE -Wall -Wextra)
    endif()
endforeach()
