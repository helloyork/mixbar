# One or two files for each feature; features.cpp wires them up.
add_library(mixbar_features STATIC features.cpp)
target_sources(mixbar_features PRIVATE mute.cpp solo.cpp solo_rules.cpp)
target_link_libraries(mixbar_features PUBLIC mixbar_core mixbar_audio mixbar_ui wheel)
