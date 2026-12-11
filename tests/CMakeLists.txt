# Every *_tests.cpp in this directory. Tests run on machines with no sound card and no desktop.
file(GLOB test_sources CONFIGURE_DEPENDS *_tests.cpp)
add_executable(mixbar_tests main.cpp ${test_sources})
# What the program says by itself, which is in no library.
target_sources(mixbar_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app/actions.cpp ${PROJECT_SOURCE_DIR}/src/app/hotkeys.cpp
    ${PROJECT_SOURCE_DIR}/src/app/words.cpp)
target_link_libraries(mixbar_tests PRIVATE wheel mixbar_core mixbar_audio mixbar_ui mixbar_overlay mixbar_features)
target_link_libraries(mixbar_tests PRIVATE mixbar_widgets mixbar_setup shell32 dwrite)
add_test(NAME mixbar_tests COMMAND mixbar_tests)
