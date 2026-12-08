# A quiet tone from a program of one's own, for checks to find, mute and record.
add_executable(tone tone.cpp)
target_link_libraries(tone PRIVATE ole32 user32)
