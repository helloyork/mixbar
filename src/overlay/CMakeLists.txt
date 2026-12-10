# The full-screen layer and the panels on it. The panels themselves are features; panel.h is what they know
# of this directory.
add_library(mixbar_overlay STATIC
    # What goes where; no window needed.
    geometry.cpp layouts.cpp dragger.cpp rail.cpp desk.cpp
    overlay.cpp blur.cpp
    # For checking: panels to try it with, PNGs and measurements.
    samples.cpp check.cpp)
target_link_libraries(mixbar_overlay PUBLIC mixbar_core mixbar_ui wheel PRIVATE dcomp dwmapi shell32 user32)
