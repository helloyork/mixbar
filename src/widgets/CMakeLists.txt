# What floats on top of everything and only shows something. widget.h is what a type of widget has to know.
add_library(mixbar_widgets STATIC
    # Which there are and where; no window needed.
    places.cpp kept.cpp
    # The waveform: from sound to heights to pixels, all of it without Windows.
    wave.cpp wave_picture.cpp wave_settings.cpp
    # The same on the screen, as a type of widget.
    wave_view.cpp waveform.cpp setting_lines.cpp
    # All of them on the screen: in windows of their own, and on the overlay to be moved and set up.
    outside.cpp frame.cpp card.cpp host.cpp panel.cpp)
target_link_libraries(mixbar_widgets PUBLIC mixbar_core mixbar_audio mixbar_ui mixbar_overlay PRIVATE mixbar_features)
