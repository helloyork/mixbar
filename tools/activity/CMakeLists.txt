# Shows which programs are heard and when, as Mixbar sees it, and what finding out costs.
add_executable(activity activity.cpp)
target_link_libraries(activity PRIVATE mixbar_audio mixbar_core ole32 user32)
