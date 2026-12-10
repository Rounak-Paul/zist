#pragma once

#include <causality.h>

typedef struct Zist_FileWorkspace Zist_FileWorkspace;

/** Mount the file page and connect the graph and file tab strip. */
Zist_FileWorkspace *zist_file_workspace_mount(Ca_Instance *instance, Ca_Window *window, Ca_Div *graph, Ca_Div *tabs);

/** Open a project-relative file in the central workspace, reusing an existing tab. */
void zist_file_workspace_open(Zist_FileWorkspace *workspace, const char *root, const char *path);

/** Report whether the graph tab is active. */
bool zist_file_workspace_graph_active(const Zist_FileWorkspace *workspace);

/** Bring the pinned graph into view. */
void zist_file_workspace_show_graph(Zist_FileWorkspace *workspace);

/** Dispatch central file keyboard shortcuts. */
void zist_file_workspace_key(Zist_FileWorkspace *workspace, const Ca_Event *event);

/** Check the browser editor's startup and pending close request. */
void zist_file_workspace_tick(Zist_FileWorkspace *workspace);

/** Allow window close when all file changes have been saved or discarded. */
bool zist_file_workspace_can_close(Zist_FileWorkspace *workspace);

/** Release file tabs after the window has been destroyed. */
void zist_file_workspace_destroy(Zist_FileWorkspace *workspace);

extern const char zist_file_workspace_css[];
