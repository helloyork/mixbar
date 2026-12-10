# MixbarSetup.exe: the installer, which carries mixbar.exe inside it and stays as the uninstaller.

# What installs and what it shows; the tests take this too.
add_library(mixbar_setup STATIC install.cpp machine.cpp setup_view.cpp)
target_link_libraries(mixbar_setup PUBLIC mixbar_ui mixbar_core PRIVATE advapi32 ole32 shell32)

# The mixbar.exe of the same build goes in as a resource. The resource compiler is given its path in a file of its own
# for each configuration.
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/carried/$<CONFIG>/carried.rc
     CONTENT "101 RCDATA \"$<TARGET_FILE:mixbar>\"\n")

add_executable(MixbarSetup WIN32
    main.cpp
    ${PROJECT_SOURCE_DIR}/res/setup.rc
    ${PROJECT_SOURCE_DIR}/res/mixbar.manifest)
target_include_directories(MixbarSetup PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/carried/$<CONFIG> ${PROJECT_SOURCE_DIR}/res)
target_link_libraries(MixbarSetup PRIVATE mixbar_setup mixbar_ui mixbar_core shell32 ole32 user32)
add_dependencies(MixbarSetup mixbar)
# The DLLs it imports come from System32 only, never from the folder it was downloaded to, where it also runs
# elevated (LOAD_LIBRARY_SEARCH_SYSTEM32).
target_link_options(MixbarSetup PRIVATE /DEPENDENTLOADFLAG:0x800)
