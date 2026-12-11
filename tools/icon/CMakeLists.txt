# Draws res/mixbar.ico, res/tray-white.ico and res/tray-black.ico. Run by hand after changing the mark
# (icon.exe <res folder>); the files are checked in, so builds do not depend on it.
add_executable(icon icon.cpp)
target_include_directories(icon PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)  # mark.h, the mark's geometry
target_link_libraries(icon PRIVATE d2d1 windowscodecs ole32)
