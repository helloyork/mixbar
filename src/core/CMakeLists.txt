# Files, logging, JSON, getting back to the UI thread, and what Start knows about a program.
add_library(mixbar_core STATIC json.cpp log.cpp measure.cpp reach.cpp start.cpp store.cpp ui_thread.cpp)
target_include_directories(mixbar_core PUBLIC ${PROJECT_SOURCE_DIR}/src ${PROJECT_BINARY_DIR}/include)
target_link_libraries(mixbar_core PUBLIC shell32 ole32 user32)
