# Records with Mixbar's engine, without Mixbar, and measures what it recorded.
add_executable(record record.cpp)
target_link_libraries(record PRIVATE mixbar_core mixbar_audio mixbar_features ole32 psapi)
