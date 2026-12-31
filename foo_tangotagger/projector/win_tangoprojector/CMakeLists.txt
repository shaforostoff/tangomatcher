# The projector app. No runtime to install: Direct2D, DirectWrite and WIC are
# part of Windows 7 and later.
add_executable(TangoProjector WIN32
    client.cpp client.h main.cpp view.cpp view.h resource.h app.rc app.manifest)
target_link_libraries(TangoProjector PRIVATE projector_server d2d1 dwrite windowscodecs ole32)
target_compile_definitions(TangoProjector PRIVATE NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0601)
target_compile_options(TangoProjector PRIVATE /W4)
target_link_options(TangoProjector PRIVATE "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>")
set_property(TARGET TangoProjector PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
