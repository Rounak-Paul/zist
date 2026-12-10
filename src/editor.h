#pragma once

#include <causality.h>

typedef struct Zist_Editor Zist_Editor;

/** Mount the editor for directory, or the current folder when directory is null. */
Zist_Editor *zist_editor_open(Ca_Instance *instance, Ca_Window *window, const char *directory);

/** Drive the flow preview and check pending document editor operations. */
void zist_editor_tick(Zist_Editor *editor);

/** Release any open project chooser before the main instance is destroyed. */
void zist_editor_close(Zist_Editor *editor);

/** Return whether the window can close without losing changes in its file tabs. */
bool zist_editor_can_close(Zist_Editor *editor);

/** Free the editor after its Causality instance has been destroyed. */
void zist_editor_destroy(Zist_Editor *editor);
