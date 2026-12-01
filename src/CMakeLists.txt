# Mixbar itself. Planned modules that do not exist yet (see docs/architecture.md):
#   overlay/  the full-screen layer and its panels
#   widgets/  always-on-top display widgets
#   rules/    background rules (volume caps, per-program memory, ...)

add_library(mixbar_core STATIC core/log.cpp)
target_include_directories(mixbar_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_BINARY_DIR}/include)
target_link_libraries(mixbar_core PUBLIC shell32 ole32)

# Everything that talks to the Windows audio stack.
add_library(mixbar_audio STATIC audio/master_volume.cpp)
target_link_libraries(mixbar_audio PUBLIC mixbar_core PRIVATE ole32)

add_executable(mixbar WIN32
    app/main.cpp
    app/actions.cpp
    app/tray.cpp
    ${PROJECT_SOURCE_DIR}/res/mixbar.rc
    ${PROJECT_SOURCE_DIR}/res/mixbar.manifest)
target_link_libraries(mixbar PRIVATE wheel mixbar_core mixbar_audio d2d1 dwrite shell32 user32 gdi32)
