# Drawing, windows and controls shared by the overlay, the widgets and the notice card.
add_library(mixbar_ui STATIC
    # What is shown and how it answers the pointer; no window needed.
    theme.cpp text.cpp pixels.cpp view.cpp scene.cpp layout.cpp scroll.cpp controls.cpp picture.cpp grip.cpp panel_frame.cpp
    # Drawing and composition.
    device.cpp canvas.cpp window.cpp
    notice_card.cpp
    # For checking: PNGs and measurements.
    offscreen.cpp gallery.cpp notice_check.cpp)
target_link_libraries(mixbar_ui
    PUBLIC mixbar_core
    PRIVATE d3d11 dxgi d2d1 dwrite dcomp dwmapi shcore windowscodecs advapi32 user32 gdi32 shell32 ole32)
