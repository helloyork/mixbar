# Draws the widgets into pictures, and measures what drawing them costs. The programs on the settings card are made up, as
# in the tests.
add_executable(widgets widgets.cpp screens.cpp)
target_include_directories(widgets PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_link_libraries(widgets PRIVATE mixbar_widgets mixbar_features mixbar_overlay mixbar_ui mixbar_audio mixbar_core ole32 user32)
