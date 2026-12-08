# One or two files for each feature; features.cpp wires them up.
add_library(mixbar_features STATIC features.cpp media.cpp mute.cpp output.cpp solo.cpp solo_rules.cpp)
target_sources(mixbar_features PRIVATE
    panels/media_panel.cpp panels/output_panel.cpp panels/volume_panel.cpp panels/volume_rows.cpp)
target_link_libraries(mixbar_features PUBLIC mixbar_core mixbar_audio mixbar_media mixbar_ui wheel)
target_sources(mixbar_features PRIVATE replay.cpp)
