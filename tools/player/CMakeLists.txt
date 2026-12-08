# A media player that plays nothing, for checking src/media.
add_executable(player WIN32 main.cpp)
target_link_libraries(player PRIVATE mixbar_core runtimeobject shell32 user32)
