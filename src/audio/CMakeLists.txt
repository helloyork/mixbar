# Everything that talks to the Windows audio stack. Nothing in here draws.
add_library(mixbar_audio STATIC master_volume.cpp)
target_sources(mixbar_audio PRIVATE grouping.cpp programs.cpp sessions.cpp)
target_link_libraries(mixbar_audio PUBLIC mixbar_core PRIVATE ole32 version)
