# Draws the widgets into pictures, and measures what drawing them costs.
add_executable(widgets widgets.cpp)
target_link_libraries(widgets PRIVATE mixbar_widgets mixbar_ui mixbar_audio mixbar_core ole32 user32)
