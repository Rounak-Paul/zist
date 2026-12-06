cmake_minimum_required(VERSION 3.20)
project(zist LANGUAGES C CXX)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/causality/vendors/glfw/CMakeLists.txt")
    message(FATAL_ERROR "Initialize Causality with git submodule update --init --recursive")
endif()

set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
add_subdirectory(vendors/causality EXCLUDE_FROM_ALL)

if(WIN32)
    # Causality is linked directly into Zist, so its API uses ordinary symbols.
    target_compile_definitions(causality PUBLIC "CA_API=")
    target_precompile_headers(causality PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/causality_win32.h")
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    set_source_files_properties(vendors/causality/causality/src/ui/motion_lists.c
        TARGET_DIRECTORY causality PROPERTIES
        COMPILE_OPTIONS /experimental:c11atomics
        SKIP_PRECOMPILE_HEADERS ON
    )
endif()

add_executable(zist src/main.c)
set_target_properties(zist PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin$<0:>"
)
target_link_libraries(zist PRIVATE causality)

if(MSVC)
    set_target_properties(zist PROPERTIES
        MSVC_RUNTIME_LIBRARY MultiThreadedDLL
        PDB_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
endif()
