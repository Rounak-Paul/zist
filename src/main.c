#include <stdlib.h>
#include <stdio.h>

#include <causality.h>

#include "editor.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

/** Veto the window close while any central file contains unsaved edits. */
static bool editor_close_request(Ca_Window *window, void *context)
{
    (void)window;
    Zist_Editor *const *editor = context;
    return zist_editor_can_close(*editor);
}

/** Open Zist for the selected directory and run its native event loop. */
static int run_editor(const char *directory)
{
    Ca_Instance *instance = ca_instance_create(&(Ca_InstanceDesc){
        .app_name = "Zist",
    });
    if (!instance) {
        fputs("zist: could not initialize Causality\n", stderr);
        return EXIT_FAILURE;
    }

    Zist_Editor *editor = NULL;
    Ca_Window *window = ca_window_create(instance, &(Ca_WindowDesc){
        .title = "Zist",
        .width = 1120,
        .height = 700,
        .native_frame = false,
        .resizable = true,
        .on_close_request = editor_close_request,
        .on_close_data = &editor,
    });
    if (!window) {
        fputs("zist: could not open the window\n", stderr);
        ca_instance_destroy(instance);
        return EXIT_FAILURE;
    }

    editor = zist_editor_open(instance, window, directory);
    if (!editor) {
        fputs("zist: could not open the project editor\n", stderr);
        ca_instance_destroy(instance);
        return EXIT_FAILURE;
    }

    do {
        zist_editor_tick(editor);
    } while (ca_instance_tick(instance));

    zist_editor_close(editor);
    ca_instance_destroy(instance);
    zist_editor_destroy(editor);
    return EXIT_SUCCESS;
}

/** Run Zist in the current directory or use the optional project directory argument. */
int main(int argc, char **argv)
{
    if (argc > 2) {
        fputs("Usage: zist [project-directory]\n", stderr);
        return EXIT_FAILURE;
    }
    if (argc == 1) return run_editor(NULL);
#ifdef _WIN32
    (void)argv;
    int count = 0;
    wchar_t **args = CommandLineToArgvW(GetCommandLineW(), &count);
    int length = args && count == 2 ? WideCharToMultiByte(CP_UTF8, 0, args[1], -1, NULL, 0, NULL, NULL) : 0;
    char *directory = length ? malloc((size_t)length) : NULL;
    bool converted = directory && WideCharToMultiByte(CP_UTF8, 0, args[1], -1, directory, length, NULL, NULL);
    if (args) LocalFree(args);
    if (!converted) fputs("zist: invalid project directory argument\n", stderr);
    int result = converted ? run_editor(directory) : EXIT_FAILURE;
    free(directory);
    return result;
#else
    return run_editor(argv[1]);
#endif
}
