cmake_minimum_required(VERSION 3.25)

project(Mixbar VERSION 0.1.0 LANGUAGES CXX RC)

if(NOT MSVC)
    message(FATAL_ERROR "Mixbar builds with MSVC.")
endif()

set(MIXBAR_BUILD 0 CACHE STRING "Build number in the version resource")
set(MIXBAR_VERSION_SUFFIX "-dev" CACHE STRING "Pre-release suffix, for example -beta1")

set(MIXBAR_VERSION "${PROJECT_VERSION}${MIXBAR_VERSION_SUFFIX}")
set(MIXBAR_DISPLAY_NAME "Mixbar")
set(MIXBAR_COMPANY "Nomen (helloyork)")
set(MIXBAR_COPYRIGHT "© 2026 Nomen (helloyork)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT: one exe that runs on a machine with nothing installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# PDBs for release builds too, so crash offsets can be symbolized.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT ProgramDatabase)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/Zc:__cplusplus>")
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN WINVER=0x0A00 _WIN32_WINNT=0x0A00)
# The execution level comes from res/mixbar.manifest, so the linker must not add its own.
add_link_options(/MANIFESTUAC:NO "$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")

configure_file(res/version.h.in ${PROJECT_BINARY_DIR}/include/mixbar/version.h @ONLY)

# The radial menu is shared desktop-tool infrastructure: it knows nothing about audio, and
# Mixbar is only its first user.
add_subdirectory(libs/wheel)
add_subdirectory(src)
add_subdirectory(tools)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
