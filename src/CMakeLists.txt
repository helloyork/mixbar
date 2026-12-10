# Mixbar itself. Each directory lists its own sources, so that work in one does not touch another.
add_subdirectory(core)
add_subdirectory(audio)
add_subdirectory(media)
add_subdirectory(ui)
add_subdirectory(overlay)
add_subdirectory(features)
add_subdirectory(widgets)

add_executable(mixbar WIN32
    app/main.cpp
    app/actions.cpp
    app/hotkeys.cpp
    app/tray.cpp
    app/words.cpp
    ${PROJECT_SOURCE_DIR}/res/mixbar.rc
    ${PROJECT_SOURCE_DIR}/res/mixbar.manifest)
target_link_libraries(mixbar PRIVATE wheel mixbar_core mixbar_audio mixbar_ui mixbar_overlay mixbar_features mixbar_widgets
    d2d1 dwrite imm32 shell32 user32 gdi32)
target_include_directories(mixbar PRIVATE ${PROJECT_SOURCE_DIR}/res)  # for the icon

# The installer, which carries the mixbar.exe above.
add_subdirectory(setup)
