# Shows the sessions of every program, and measures what Mixbar does with them.
add_executable(sessions sessions.cpp)
target_link_libraries(sessions PRIVATE mixbar_audio mixbar_features mixbar_core wheel ole32 user32)
