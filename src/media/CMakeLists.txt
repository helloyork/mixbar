# The programs that play media, through the Windows Runtime. Nothing in here draws.
add_library(mixbar_media STATIC app_name.cpp player.cpp players.cpp)
target_link_libraries(mixbar_media PUBLIC mixbar_core PRIVATE ole32 runtimeobject shell32 version)
