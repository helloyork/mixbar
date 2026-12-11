# Files, logging, JSON, getting back to the UI thread, what Start knows about a program, and the task that starts
# Mixbar at sign-in.
add_library(mixbar_core STATIC json.cpp log.cpp logon_task.cpp measure.cpp reach.cpp start.cpp store.cpp ui_thread.cpp)
# Everything the user reads, in English and Chinese, and which of the two it is said in.
target_sources(mixbar_core PRIVATE language.cpp tr.cpp strings.inc)
target_include_directories(mixbar_core PUBLIC ${PROJECT_SOURCE_DIR}/src ${PROJECT_BINARY_DIR}/include)
target_link_libraries(mixbar_core PUBLIC shell32 ole32 oleaut32 user32 advapi32 taskschd)
# What graphics hardware there is: DXGI's list of adapters.
target_sources(mixbar_core PRIVATE gpu.cpp)
target_link_libraries(mixbar_core PRIVATE dxgi)
