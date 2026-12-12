cmake_minimum_required(VERSION 3.20)
project(zist LANGUAGES C CXX)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/causality/vendors/glfw/CMakeLists.txt" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/libuv/CMakeLists.txt" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/yyjson/CMakeLists.txt" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/md4c/src/md4c.c" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/stb/stb_image.h")
    message(FATAL_ERROR "Initialize dependencies with git submodule update --init --recursive")
endif()

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
endif()
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
set(LIBUV_BUILD_SHARED OFF)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
add_subdirectory(vendors/causality EXCLUDE_FROM_ALL)
add_subdirectory(vendors/libuv EXCLUDE_FROM_ALL)
add_subdirectory(vendors/yyjson EXCLUDE_FROM_ALL)
add_library(zist_md4c STATIC vendors/md4c/src/md4c.c vendors/md4c/src/entity.c)
target_include_directories(zist_md4c PUBLIC vendors/md4c/src)
set(editor_page "${CMAKE_CURRENT_BINARY_DIR}/editor_page.h")
add_custom_command(
    OUTPUT "${editor_page}"
    COMMAND "${CMAKE_COMMAND}"
        "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/src/markdown_web/editor.html"
        "-DOUTPUT=${editor_page}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-editor.cmake"
    DEPENDS src/markdown_web/editor.html cmake/embed-editor.cmake
    VERBATIM
)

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

add_executable(zist
    src/main.c
    src/agent.c
    src/agent_claude.c
    src/agent_codex.c
    src/agent_discovery.c
    src/agent_panel.c
    src/attachment.c
    src/cli_process.c
    src/editor.c
    src/graph_inspector.c
    src/file_workspace.c
    src/markdown.c
    src/document_editor.c
    "${editor_page}"
    src/navigation.c
    src/project.c
    src/theme.c
    src/runner.c
    src/chat.c
    src/image_cache.c
    src/flow.c
    src/workflow.c
)
set_target_properties(zist PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin$<0:>"
)
target_include_directories(zist PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(zist SYSTEM PRIVATE vendors/stb)
target_link_libraries(zist PRIVATE causality uv_a yyjson zist_md4c)
if(WIN32)
    target_link_libraries(zist PRIVATE shell32)
endif()

if(MSVC)
    target_compile_options(zist PRIVATE /utf-8)
    set_target_properties(zist PROPERTIES
        PDB_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
endif()
