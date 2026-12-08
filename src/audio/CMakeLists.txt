# Everything that talks to the Windows audio stack. Nothing in here draws.
add_library(mixbar_audio STATIC background.cpp devices.cpp master_volume.cpp policy_config.cpp)
target_link_libraries(mixbar_audio PUBLIC mixbar_core PRIVATE ole32)
