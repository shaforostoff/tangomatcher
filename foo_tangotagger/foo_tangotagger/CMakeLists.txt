# The component itself.
#
# Windows: foo_tangotagger.dll, the name foo_tangotagger.cpp asserts with
# VALIDATE_COMPONENT_FILENAME.
#
# macOS: a loadable bundle, foo_tangotagger.component. The two platforms'
# payloads share one .fb2k-component archive and are told apart by where they
# sit in it:
#
#     foo_tangotagger.dll            32 bit Windows
#     x64/foo_tangotagger.dll        64 bit Windows
#     mac/foo_tangotagger.component  macOS

# The SDK release is pinned in scripts\get_sdk.ps1; the about box reads it
# from there.
set(_get_sdk "${CMAKE_SOURCE_DIR}/scripts/get_sdk.ps1")
file(READ "${_get_sdk}" _get_sdk_text)
if(_get_sdk_text MATCHES "Version[ \t]*=[ \t]*'([0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9])'")
    set(FOO_TANGOTAGGER_SDK_VERSION "${CMAKE_MATCH_1}")
else()
    message(WARNING "Could not read the SDK release out of ${_get_sdk}.")
    set(FOO_TANGOTAGGER_SDK_VERSION "unknown")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_get_sdk}")

configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/version.h" @ONLY)

# --- sources ---------------------------------------------------------------
set(FOO_TANGOTAGGER_SOURCES
    contextmenu.cpp
    disco_rows.cpp
    disco_sound.cpp
    file_info_filter_fields.cpp
    foo_tangotagger.cpp
    lyrics_panel_content.cpp
    lyrics_rows.cpp

    disco_rows.h
    file_info_filter_fields.h
    grouped_list.h
    guid.h
    lyrics_field.h
    lyrics_panel_content.h
    lyrics_rows.h
    stdafx.h
    tangotagger_ui.h
    version.h.in

    "${CMAKE_CURRENT_BINARY_DIR}/version.h")

if(WIN32)
    list(APPEND FOO_TANGOTAGGER_SOURCES
        disco_dialog.cpp
        disco_dialog.h
        lyrics_dialog.cpp
        lyrics_dialog.h
        lyrics_panel.cpp
        foo_tangotagger.rc
        resource.h)
else()
    list(APPEND FOO_TANGOTAGGER_SOURCES
        mac/disco_window_mac.mm
        mac/lyrics_panel_mac.mm
        mac/lyrics_window_mac.mm
        mac/foobar2000-mac-class-suffix.h

        # foobar2000_get_interface lives here; see cmake/fb2k_sdk.cmake for why
        # it is compiled into the component rather than linked out of the SDK.
        "${FB2K_COMPONENT_CLIENT_SOURCE}")
endif()

# Opens a results window on start-up from an environment variable; for
# checking the windows in a test install, never for a release.
option(FOO_TANGOTAGGER_TEST_HOOKS "Build the start-up test hooks into the component" OFF)
if(FOO_TANGOTAGGER_TEST_HOOKS)
    list(APPEND FOO_TANGOTAGGER_SOURCES test_hooks.cpp)
endif()

add_library(foo_tangotagger MODULE ${FOO_TANGOTAGGER_SOURCES})

if(WIN32)
    set_target_properties(foo_tangotagger PROPERTIES
        OUTPUT_NAME "foo_tangotagger"
        PREFIX ""
        SUFFIX ".dll")
else()
    set_target_properties(foo_tangotagger PROPERTIES
        OUTPUT_NAME "foo_tangotagger"
        BUNDLE TRUE
        BUNDLE_EXTENSION "component"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/mac/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "Tango Tagger"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.foobar2000.component.foo-tangotagger"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "(c) 2026 Nick Shaforostov")
    # The SDK's macOS helpers #error without a class suffix.
    target_include_directories(foo_tangotagger PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/mac")
endif()

target_link_libraries(foo_tangotagger PRIVATE fb2k::sdk tangotagger_core bpmcore)
target_include_directories(foo_tangotagger PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# --- the projector ---------------------------------------------------------
if(FOO_TANGOTAGGER_PROJECTOR)
    target_sources(foo_tangotagger PRIVATE
        projector_engine.cpp projector_engine.h
        projector_lyrics.cpp projector_lyrics.h
        projector_menu.cpp
        projector_pictures.cpp projector_pictures.h)
    target_link_libraries(foo_tangotagger PRIVATE projector_server)
    target_compile_definitions(foo_tangotagger PRIVATE FOO_TANGOTAGGER_PROJECTOR=1)

    file(GLOB _pictures CONFIGURE_DEPENDS
         "${TANGOPROJECTOR_PICTURES_DIR}/*.jpg" "${TANGOPROJECTOR_PICTURES_DIR}/*.jpeg" "${TANGOPROJECTOR_PICTURES_DIR}/*.png"
         "${TANGOPROJECTOR_PICTURES_DIR}/*.webp")
    set(_mode "${TANGOPROJECTOR_PICTURES}")
    if(_mode STREQUAL "AUTO")
        # Nobody has checked who owns the pictures, so not in a build to publish.
        if(WIN32 AND _pictures AND NOT FOO_TANGOTAGGER_PUBLIC_DOMAIN_ONLY)
            set(_mode EMBEDDED)
        else()
            set(_mode FOLDER)
        endif()
    endif()
    message(STATUS "Projector pictures: ${_mode}")

    if(_mode STREQUAL "EMBEDDED")
        if(NOT WIN32)
            message(FATAL_ERROR "The pictures can only be embedded on Windows; use -DTANGOPROJECTOR_PICTURES=FOLDER.")
        endif()
        if(NOT _pictures)
            message(FATAL_ERROR "No pictures in ${TANGOPROJECTOR_PICTURES_DIR}. "
                "Put <orchestra>.jpg files there, or configure with -DTANGOPROJECTOR_PICTURES=FOLDER.")
        endif()
        set(_id 1000)
        set(_rc "#pragma code_page(65001)\n")
        set(_names "")
        foreach(_p IN LISTS _pictures)
            cmake_path(GET _p STEM LAST_ONLY _name)
            string(APPEND _rc "${_id} RCDATA \"${_p}\"\n")
            string(APPEND _names "\t\tR\"n(${_name})n\",\n")
            math(EXPR _id "${_id} + 1")
        endforeach()
        set(_generated "${CMAKE_CURRENT_BINARY_DIR}/projector")
        file(CONFIGURE OUTPUT "${_generated}/embedded_pictures.rc" CONTENT "${_rc}" @ONLY)
        file(CONFIGURE OUTPUT "${_generated}/embedded_pictures.h" CONTENT
"#pragma once
// Generated. The names of resources 1000 and up.
inline std::vector<std::string> embedded_picture_names()
{
	return {
${_names}	};
}
" @ONLY)
        set_source_files_properties("${_generated}/embedded_pictures.rc" PROPERTIES OBJECT_DEPENDS "${_pictures}")
        target_sources(foo_tangotagger PRIVATE "${_generated}/embedded_pictures.rc" "${_generated}/embedded_pictures.h")
        target_include_directories(foo_tangotagger PRIVATE "${_generated}")
        target_compile_definitions(foo_tangotagger PRIVATE TANGOPROJECTOR_EMBED_PICTURES=1)
    else()
        target_compile_definitions(foo_tangotagger PRIVATE TANGOPROJECTOR_EMBED_PICTURES=0)
    endif()
endif()

if(WIN32)
    target_compile_definitions(foo_tangotagger PRIVATE NOMINMAX)
endif()

# The about box says which data this build carries.
if(FOO_TANGOTAGGER_PUBLIC_DOMAIN_ONLY)
    target_compile_definitions(foo_tangotagger PRIVATE FOO_TANGOTAGGER_PUBLIC_DOMAIN_ONLY=1)
else()
    target_compile_definitions(foo_tangotagger PRIVATE FOO_TANGOTAGGER_PUBLIC_DOMAIN_ONLY=0)
endif()

if(APPLE AND FOO_TANGOTAGGER_LTO)
    # Keep LTO temporaries so dsymutil can find the debug info; see the same
    # block in foo_bpm/foo_rubato/CMakeLists.txt.
    set(_lto_objects "${CMAKE_CURRENT_BINARY_DIR}/lto")
    file(MAKE_DIRECTORY "${_lto_objects}")
    target_link_options(foo_tangotagger PRIVATE
        "$<$<NOT:$<CONFIG:Debug>>:LINKER:-object_path_lto,${_lto_objects}>")
endif()

target_precompile_headers(foo_tangotagger PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h>")

if(MSVC)
    target_compile_options(foo_tangotagger PRIVATE /W4 /wd4100)
else()
    target_compile_options(foo_tangotagger PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

set_target_properties(foo_tangotagger PROPERTIES FOLDER "foo_tangotagger" SMALL ON)
