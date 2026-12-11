# Draws docs/banner.png, the picture at the top of the README, with the real panels, wheel, notices and widgets and
# made-up data. Run by hand (banner.exe docs\banner.png --cover <photo>); the picture is checked in.
add_executable(banner banner.cpp pieces.cpp sheet.cpp
    ${PROJECT_SOURCE_DIR}/src/app/actions.cpp)  # the wheel's sectors, as Mixbar describes them
target_include_directories(banner PRIVATE
    ${PROJECT_SOURCE_DIR}/tests  # the made-up audio system, players and replay buffer
    ${CMAKE_CURRENT_SOURCE_DIR}/..)  # mark.h
target_link_libraries(banner PRIVATE wheel mixbar_widgets mixbar_features mixbar_overlay mixbar_audio mixbar_media mixbar_ui mixbar_core
    d2d1 dwrite windowscodecs ole32 user32 shell32)
