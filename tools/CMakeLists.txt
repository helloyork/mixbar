# Programs for checking Mixbar on a real sound stack, one per directory. None of them ships.
file(GLOB tool_lists CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt)
foreach(list IN LISTS tool_lists)
    cmake_path(GET list PARENT_PATH dir)
    add_subdirectory(${dir})
endforeach()
