# The radial menu: input model (chord, steering keys, mouse flick), the keyboard hook that feeds it,
# and the window that draws it. Nothing in here may depend on Mixbar, so another tool can take it
# as it is and open a wheel of its own.
add_library(wheel STATIC
    src/geometry.cpp
    src/chord.cpp
    src/hook.cpp
    src/paint.cpp
    src/wheel.cpp)
add_library(wheel::wheel ALIAS wheel)

target_include_directories(wheel PUBLIC include)
target_link_libraries(wheel
    PUBLIC user32
    PRIVATE d3d11 dxgi d2d1 dwrite dcomp windowscodecs shcore ole32 advapi32)
