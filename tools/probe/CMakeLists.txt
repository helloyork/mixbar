# Runs Mixbar's device and media engines from the command line, without Mixbar.
add_executable(probe main.cpp)
target_link_libraries(probe PRIVATE mixbar_core mixbar_audio mixbar_media ole32 psapi)
