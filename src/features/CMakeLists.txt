# One or two files for each feature; features.cpp wires them up.
add_library(mixbar_features STATIC features.cpp media.cpp output.cpp)
target_link_libraries(mixbar_features PUBLIC mixbar_core mixbar_audio mixbar_media mixbar_ui wheel)
