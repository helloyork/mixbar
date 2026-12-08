# The panels that listen and record, without the overlay: as pictures with made-up sounds, and live.
add_executable(listeners listeners.cpp)
target_include_directories(listeners PRIVATE ${PROJECT_SOURCE_DIR}/tests)  # the made-up audio system
target_link_libraries(listeners PRIVATE mixbar_core mixbar_audio mixbar_ui mixbar_features ole32 psapi user32)
