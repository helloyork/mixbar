add_executable(mixbar_tests main.cpp geometry_tests.cpp chord_tests.cpp)
target_link_libraries(mixbar_tests PRIVATE wheel)
add_test(NAME mixbar_tests COMMAND mixbar_tests)
