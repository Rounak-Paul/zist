cmake_minimum_required(VERSION 3.20)
project(zist LANGUAGES C CXX)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/causality/vendors/glfw/CMakeLists.txt" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/libuv/CMakeLists.txt" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/yyjson/CMakeLists.txt" OR
   NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/miniz/CMakeLists.txt" OR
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
include(cmake/causality-button-press.cmake)

# The pinned Causality GTK backend leaves its GtkPlug unmapped and allocated at
# 1x1 pixels. Build a patched copy so the embedded page paints on Linux.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    get_target_property(_causality_sources causality SOURCES)
    list(FIND _causality_sources "src/platform/webview_gtk.c" _gtk_index)
    if(NOT _gtk_index EQUAL -1)
        set(_gtk_original "${CMAKE_CURRENT_SOURCE_DIR}/vendors/causality/causality/src/platform/webview_gtk.c")
        set(_gtk_patched "${CMAKE_CURRENT_BINARY_DIR}/webview_gtk.c")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_gtk_original}")
        file(READ "${_gtk_original}" _gtk_code)
        foreach(_old IN ITEMS
            "    gtk_widget_show_all(n->plug);\n    gdk_display_sync(gdk_display_get_default());"
            "    gtk_window_resize(GTK_WINDOW(n->plug), width, height);")
            string(FIND "${_gtk_code}" "${_old}" _found)
            if(_found EQUAL -1)
                message(FATAL_ERROR "The pinned Causality GTK backend changed; review the Linux web view patch")
            endif()
        endforeach()
        string(REPLACE "    gtk_widget_show_all(n->plug);\n    gdk_display_sync(gdk_display_get_default());"
            "    gtk_widget_show_all(n->plug);\n    XMapWindow(display, plug_xid(n));\n    gdk_display_sync(gdk_display_get_default());"
            _gtk_code "${_gtk_code}")
        string(REPLACE "    gtk_window_resize(GTK_WINDOW(n->plug), width, height);"
            "    gtk_window_resize(GTK_WINDOW(n->plug), width, height);\n    GtkAllocation allocation = {0, 0, width, height};\n    gtk_widget_size_allocate(n->plug, &allocation);\n    XMoveResizeWindow(n->display, plug_xid(n), 0, 0, (unsigned)pw, (unsigned)ph);"
            _gtk_code "${_gtk_code}")
        file(WRITE "${_gtk_patched}" "${_gtk_code}")
        list(REMOVE_ITEM _causality_sources "src/platform/webview_gtk.c")
        set_property(TARGET causality PROPERTY SOURCES "${_causality_sources}")
        target_sources(causality PRIVATE "${_gtk_patched}")
        target_include_directories(causality PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/vendors/causality/causality/src/platform")
    endif()
endif()
add_subdirectory(vendors/libuv EXCLUDE_FROM_ALL)
add_subdirectory(vendors/yyjson EXCLUDE_FROM_ALL)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(INSTALL_PROJECT OFF CACHE BOOL "" FORCE)
add_subdirectory(vendors/miniz EXCLUDE_FROM_ALL)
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
    src/agent_cursor.c
    src/cursor_usage.c
    src/agent_discovery.c
    src/agent_panel.c
    src/attachment.c
    src/cli_process.c
    src/copy_button.c
    src/dialog.c
    src/settings.c
    src/settings_page.c
    src/editor.c
    src/graph_inspector.c
    src/file_workspace.c
    src/unsaved_revision.c
    src/git.c
    src/git_model.c
    src/git_process.c
    src/git_view.c
    src/markdown.c
    src/memory.c
    src/model_catalog.c
    src/document_editor.c
    "${editor_page}"
    src/navigation.c
    src/project.c
    src/theme.c
    src/runner.c
    src/runner_prompt.c
    src/runner_store.c
    src/sessions.c
    src/session_panel.c
    src/memory_page.c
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
target_link_libraries(zist PRIVATE causality uv_a yyjson miniz zist_md4c)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # C17 disables glibc's default extensions, including libuv's pthread types
    # and the file mode constants used by the project and attachment code.
    target_compile_definitions(zist PRIVATE _DEFAULT_SOURCE)
    # Causality's optional GTK backend calls Xlib directly from its static archive.
    find_package(X11 REQUIRED)
    target_link_libraries(zist PRIVATE X11::X11)
endif()
if(WIN32)
    target_link_libraries(zist PRIVATE shell32)
endif()

if(MSVC)
    target_compile_options(zist PRIVATE /utf-8)
    set_target_properties(zist PROPERTIES
        PDB_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
endif()

# Git model and controller tests. They run Git against temporary repositories on macOS and Linux;
# on Windows only the parsers are tested.
option(ZIST_BUILD_TESTS "Build Zist's tests" ON)
if(ZIST_BUILD_TESTS)
    enable_testing()
    add_executable(zist_git_tests tests/test_git.c src/git.c src/git_model.c src/git_process.c)
    set_target_properties(zist_git_tests PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    target_include_directories(zist_git_tests PRIVATE src)
    target_link_libraries(zist_git_tests PRIVATE uv_a)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_definitions(zist_git_tests PRIVATE _DEFAULT_SOURCE)
    endif()
    if(MSVC)
        target_compile_options(zist_git_tests PRIVATE /utf-8)
    endif()
    add_test(NAME zist_git_tests COMMAND zist_git_tests)

    add_executable(zist_unsaved_tests tests/test_unsaved_revision.c src/unsaved_revision.c)
    set_target_properties(zist_unsaved_tests PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    target_include_directories(zist_unsaved_tests PRIVATE src)
    add_test(NAME zist_unsaved_tests COMMAND zist_unsaved_tests)

    # Workflow, memory, and runner tests share the orchestration core; no agent CLI is started.
    set(ZIST_CORE_SOURCES src/workflow.c src/memory.c src/project.c src/agent.c src/agent_claude.c
        src/agent_codex.c src/agent_cursor.c src/cursor_usage.c src/agent_discovery.c src/cli_process.c src/attachment.c src/runner.c src/runner_prompt.c
        src/runner_store.c src/sessions.c)
    foreach(test_name workflow_memory runner_context)
        add_executable(zist_${test_name}_tests tests/test_${test_name}.c ${ZIST_CORE_SOURCES})
        set_target_properties(zist_${test_name}_tests PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        target_include_directories(zist_${test_name}_tests PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}")
        target_link_libraries(zist_${test_name}_tests PRIVATE causality uv_a yyjson)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_compile_definitions(zist_${test_name}_tests PRIVATE _DEFAULT_SOURCE)
        endif()
        if(MSVC)
            target_compile_options(zist_${test_name}_tests PRIVATE /utf-8)
        endif()
        add_test(NAME zist_${test_name}_tests COMMAND zist_${test_name}_tests)
    endforeach()
endif()
