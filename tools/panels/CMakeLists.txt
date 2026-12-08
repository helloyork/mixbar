# Draws the control panels into PNGs. The sound system behind them is the one the tests make up.
add_executable(panels main.cpp)
target_include_directories(panels PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_link_libraries(panels PRIVATE mixbar_features mixbar_audio mixbar_media mixbar_ui mixbar_core wheel ole32 user32 shell32)
