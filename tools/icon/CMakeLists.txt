# Draws res/mixbar.ico. Run by hand after changing the mark; the file is checked in, so builds do not depend on it.
add_executable(icon icon.cpp)
target_link_libraries(icon PRIVATE d2d1 dwrite windowscodecs ole32)
